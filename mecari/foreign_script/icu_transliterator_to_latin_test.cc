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

#include "mecari/foreign_script/icu_transliterator_to_latin.h"

#include <memory>
#include <string>
#include <vector>

#include "absl/log/check.h"
#include "absl/status/status_macros.h"
#include "absl/status/status_matchers.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"

namespace mecari {
namespace {

using ::absl_testing::IsOkAndHolds;
using ::testing::ElementsAre;
using ::testing::IsEmpty;

IcuTransliteratorToLatin* BuildTransliterator(
    absl::string_view supported_latin_set) {
  auto result = IcuTransliteratorToLatin::Build(supported_latin_set);
  CHECK_OK(result.status());
  return result.value().release();
}

const IcuTransliteratorToLatin& GetToEnTransliterator() {
  static const auto* const kTransliterator = BuildTransliterator("[a-zA-Z]");
  return *kTransliterator;
}

const IcuTransliteratorToLatin& GetToEsTransliterator() {
  static const auto* const kTransliterator =
      BuildTransliterator("[a-zA-ZàáäçèéíñòóöúüÀÁÄÇÈÉÍÑÒÓÖÚÜ]");
  return *kTransliterator;
}

const IcuTransliteratorToLatin& GetToRomajiTransliterator() {
  static const auto* const kTransliterator =
      BuildTransliterator("[a-zA-ZāēīōūĀĒĪŌŪ']");
  return *kTransliterator;
}

absl::StatusOr<std::vector<std::string>> Transliterate(
    const IcuTransliteratorToLatin& transliterator, absl::string_view input) {
  std::vector<std::string> result;
  ABSL_RETURN_IF_ERROR(transliterator.Transliterate(input, &result));
  return result;
}

absl::StatusOr<std::vector<std::string>> ToEn(absl::string_view input) {
  return Transliterate(GetToEnTransliterator(), input);
}

absl::StatusOr<std::vector<std::string>> ToEs(absl::string_view input) {
  return Transliterate(GetToEsTransliterator(), input);
}

absl::StatusOr<std::vector<std::string>> ToRomaji(absl::string_view input) {
  return Transliterate(GetToRomajiTransliterator(), input);
}

TEST(IcuTransliteratorToLatinTest, FromHanToEn) {
  EXPECT_THAT(ToEn("键盘"), IsOkAndHolds(ElementsAre("jian", "pan")));
  EXPECT_THAT(ToEn("你好"), IsOkAndHolds(ElementsAre("ni", "hao")));
  EXPECT_THAT(ToEn("们书龘"), IsOkAndHolds(ElementsAre("men", "shu", "da")));
}

TEST(IcuTransliteratorToLatinTest, FromGreekToEn) {
  EXPECT_THAT(ToEn("Θεσσαλονίκη"), IsOkAndHolds(ElementsAre("thessalonike")));
}

TEST(IcuTransliteratorToLatinTest, FromGreekToEs) {
  EXPECT_THAT(ToEs("Θεσσαλονίκη"), IsOkAndHolds(ElementsAre("thessaloníke")));
}

TEST(IcuTransliteratorToLatinTest, AsciiPassThrough) {
  EXPECT_THAT(ToEn("hello world"), IsOkAndHolds(ElementsAre("hello", "world")));
}

TEST(IcuTransliteratorToLatinTest, RomajiWithMacrons) {
  // Characters already in the output set are preserved as-is.
  EXPECT_THAT(ToRomaji("Tōkyō"), IsOkAndHolds(ElementsAre("Tōkyō")));
  // Characters outside the output set are transliterated to ASCII lowercase.
  EXPECT_THAT(ToEn("Tōkyō"), IsOkAndHolds(ElementsAre("tokyo")));
}

TEST(IcuTransliteratorToLatinTest, EmptyInput) {
  EXPECT_THAT(ToEn(""), IsOkAndHolds(IsEmpty()));
}

TEST(IcuTransliteratorToLatinTest, InvalidPatternReturnsError) {
  EXPECT_FALSE(IcuTransliteratorToLatin::Build("[unclosed").ok());
}

}  // namespace
}  // namespace mecari
