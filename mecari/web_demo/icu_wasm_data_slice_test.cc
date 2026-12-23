// Copyright 2026 Google LLC.
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "absl/status/status_matchers.h"
#include "absl/strings/string_view.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"
#include "unicode/edits.h"
#ifdef MECARI_EMBED_WASM_ICU_DATA
#include <cstdlib>
#include <fstream>

#include "unicode/putil.h"
#include "unicode/udata.h"
#include "unicode/utypes.h"
#endif
#include "mecari/foreign_script/japanese_transliterator.h"
#include "mecari/input_normalization.h"
#include "mecari/web_demo/mecari_web_demo_core.h"
#include "mecari/web_demo/wasm_icu_init.h"

namespace mecari::web_demo {
namespace {

using ::testing::ElementsAre;
using ::testing::Key;

class IcuWasmDataEnvironment : public ::testing::Environment {
 public:
  void SetUp() override {
#ifdef MECARI_EMBED_WASM_ICU_DATA
    // Point ICU_DATA at the full 31.6 MiB icudt*.dat before initializing so
    // DisablesFilesystemFallbackOutsideEmbeddedSlice verifies that
    // EnsureIcuDataInitialized() suppresses disk fallback even when full ICU
    // data is available via ICU_DATA.
    if (const char* full_dat_env = std::getenv("FULL_ICU_DAT");
        full_dat_env != nullptr) {
      const std::string full_dat_path(full_dat_env);
      const std::size_t slash = full_dat_path.find_last_of('/');
      if (slash != std::string::npos) {
        setenv("ICU_DATA", full_dat_path.substr(0, slash).c_str(),
               /*overwrite=*/1);
      }
    }
#endif
    ABSL_ASSERT_OK(EnsureIcuDataInitialized());
  }
};

const ::testing::Environment* const kIcuEnv =
    ::testing::AddGlobalTestEnvironment(new IcuWasmDataEnvironment());

#ifdef MECARI_EMBED_WASM_ICU_DATA
TEST(IcuWasmDataSliceTest, DisablesFilesystemFallbackOutsideEmbeddedSlice) {
  (void)kIcuEnv;
  ABSL_ASSERT_OK(EnsureIcuDataInitialized());
  EXPECT_STREQ(u_getDataDirectory(), "");

  UErrorCode kept_err = U_ZERO_ERROR;
  icu::LocalUDataMemoryPointer kept_nfkc(
      udata_open(/*path=*/nullptr, "nrm", "nfkc", &kept_err));
  EXPECT_TRUE(U_SUCCESS(kept_err)) << u_errorName(kept_err);
  EXPECT_NE(kept_nfkc.getAlias(), nullptr);

  // `unames.icu` is present in full `icudt*.dat` pointed to by `ICU_DATA`, but
  // stripped from `mecari_icu_wasm_data`. With `u_setDataDirectory("")` and
  // `UDATA_NO_FILES`, default ICU lookup (`path == nullptr`) must fail rather
  // than falling back to disk.
  UErrorCode stripped_err = U_ZERO_ERROR;
  icu::LocalUDataMemoryPointer stripped_unames(
      udata_open(/*path=*/nullptr, "icu", "unames", &stripped_err));
  EXPECT_TRUE(U_FAILURE(stripped_err));
  EXPECT_EQ(stripped_unames.getAlias(), nullptr);

  // Sanity-check that `FULL_ICU_DAT` on disk really does contain `unames.icu`,
  // so the failure above genuinely proves disk fallback is disabled.
  const char* full_dat_env = std::getenv("FULL_ICU_DAT");
  ASSERT_NE(full_dat_env, nullptr);
  const std::string full_dat_path(full_dat_env);
  ASSERT_TRUE(std::ifstream(full_dat_path, std::ios::binary).good())
      << full_dat_path;
  ASSERT_TRUE(full_dat_path.ends_with(".dat"));
  const std::string full_pkg_path =
      full_dat_path.substr(0, full_dat_path.size() - 4);
  UErrorCode explicit_err = U_ZERO_ERROR;
  icu::LocalUDataMemoryPointer explicit_unames(
      udata_open(full_pkg_path.c_str(), "icu", "unames", &explicit_err));
  EXPECT_TRUE(U_SUCCESS(explicit_err)) << u_errorName(explicit_err);
  EXPECT_NE(explicit_unames.getAlias(), nullptr);
}
#endif

TEST(IcuWasmDataSliceTest, SupportsStandardAndBrailleInputNormalization) {
  (void)kIcuEnv;
  ABSL_ASSERT_OK(EnsureIcuDataInitialized());

  icu::Edits standard_edits;
  ABSL_ASSERT_OK_AND_ASSIGN(
      const std::string norm_standard,
      NormalizeAndRewrite(NormalizeTextOptions{.for_braille = false},
                          "  ３月１日 ㍿ ① ⅔ ㎡ １ー２ ジャン=マルク  ",
                          &standard_edits));
  EXPECT_EQ(norm_standard, "3月1日 株式会社 1 ⅔ m² 1-2 ジャン・マルク");
  EXPECT_TRUE(static_cast<bool>(standard_edits.hasChanges()));

  icu::Edits braille_edits;
  ABSL_ASSERT_OK_AND_ASSIGN(
      const std::string norm_braille,
      NormalizeAndRewrite(NormalizeTextOptions{.for_braille = true}, "  ①と⅔  ",
                          &braille_edits));
  EXPECT_EQ(norm_braille, "  ①と2⁄3  ");
  EXPECT_TRUE(static_cast<bool>(braille_edits.hasChanges()));
}

TEST(IcuWasmDataSliceTest, SupportsForeignScriptIcuTransliterationRules) {
  (void)kIcuEnv;
  ABSL_ASSERT_OK(EnsureIcuDataInitialized());

  ABSL_ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<JapaneseTransliterator> transliterator,
      JapaneseTransliterator::BuildWithoutData());

  ABSL_ASSERT_OK_AND_ASSIGN(
      (const std::vector<std::pair<std::string, uint8_t>> cyrillic),
      transliterator->Transliterate("Момо", /*diagnostics=*/nullptr));
  EXPECT_THAT(cyrillic, ElementsAre(Key("もも")));

  ABSL_ASSERT_OK_AND_ASSIGN(
      (const std::vector<std::pair<std::string, uint8_t>> greek),
      transliterator->Transliterate("Γάμα", /*diagnostics=*/nullptr));
  EXPECT_THAT(greek, ElementsAre(Key("がま")));

  ABSL_ASSERT_OK_AND_ASSIGN(
      (const std::vector<std::pair<std::string, uint8_t>> accented_latin),
      transliterator->Transliterate("Ōnishi kafé", /*diagnostics=*/nullptr));
  EXPECT_THAT(accented_latin, ElementsAre(Key("おーにし"), Key("かふぇ")));

  // Simplified and rare OOV Chinese hanzi rely on ICU Han-Latin in
  // `translit/root.res`.
  ABSL_ASSERT_OK_AND_ASSIGN(
      (const std::vector<std::pair<std::string, uint8_t>> hanzi),
      transliterator->Transliterate("你好 们 书 龘", /*diagnostics=*/nullptr));
  EXPECT_THAT(hanzi, ElementsAre(Key("に"), Key("はお"), Key("めん"),
                                 Key("しゅー"), Key("だ")));
}

TEST(IcuWasmDataSliceTest, SupportsUnicodeScriptPropertiesForForeignDetection) {
  (void)kIcuEnv;
  ABSL_ASSERT_OK(EnsureIcuDataInitialized());

  EXPECT_TRUE(MecariWebDemoEngine::IsForeignScript("Google"));
  EXPECT_TRUE(MecariWebDemoEngine::IsForeignScript("Москва"));
  EXPECT_TRUE(MecariWebDemoEngine::IsForeignScript("α"));
  EXPECT_TRUE(MecariWebDemoEngine::IsForeignScript("서울"));
  EXPECT_FALSE(MecariWebDemoEngine::IsForeignScript("東京"));
  EXPECT_FALSE(MecariWebDemoEngine::IsForeignScript("ｱｲｳ"));
  EXPECT_FALSE(MecariWebDemoEngine::IsForeignScript("㍻"));
}

}  // namespace
}  // namespace mecari::web_demo
