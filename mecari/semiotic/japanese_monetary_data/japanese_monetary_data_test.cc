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

#include "mecari/semiotic/japanese_monetary_data/japanese_monetary_data.h"

#include <algorithm>
#include <cstdint>
#include <sstream>
#include <string>
#include <vector>

#include "absl/log/check.h"
#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "flatbuffers/buffer.h"
#include "flatbuffers/flatbuffer_builder.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "mecari/filesystem.h"
#include "mecari/semiotic/japanese_monetary_data/japanese_monetary_data.lite.fbs.h"
#include "mecari/testing/get_runfiles_dir.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"

namespace mecari {
namespace {

static const JapaneseMonetaryDataBuffer& GetDataBuffer() {
  static std::string* const kData = []() {
    auto* data = new std::string();
    CHECK_OK(filesystem::GetContents(
        ::mecari::testing::GetDataDependencyFilepath(
            "mecari/mecari/semiotic/japanese_monetary_data/"
            "japanese_monetary_data.bin"),
        data, /*is_binary=*/true));
    return data;
  }();
  return *flatbuffers::GetRoot<JapaneseMonetaryDataBuffer>(kData->data());
}

static const JapaneseMonetaryData& GetData() {
  static const auto* const kData = new JapaneseMonetaryData(&GetDataBuffer());
  return *kData;
}

std::string to_string(const CurrencyInfo& info) {
  std::ostringstream os;
  os << info;
  return os.str();
}

TEST(JapaneseMonetaryDataTest, SymbolCaseVariants) {
  EXPECT_TRUE(GetData().FindBySymbol("CUC$").has_value());
  EXPECT_TRUE(GetData().FindBySymbol("Cuc$").has_value());
  EXPECT_TRUE(GetData().FindBySymbol("$AU").has_value());
  EXPECT_TRUE(GetData().FindBySymbol("$Au").has_value());
  EXPECT_TRUE(GetData().FindBySymbol("$au").has_value());
  EXPECT_TRUE(GetData().FindBySymbol("KČ").has_value());
  EXPECT_TRUE(GetData().FindBySymbol("Zł").has_value());
  EXPECT_TRUE(GetData().FindBySymbol("S/.").has_value());
  EXPECT_TRUE(GetData().FindBySymbol("TK.").has_value());
  EXPECT_TRUE(GetData().FindBySymbol("Tk.").has_value());
  EXPECT_TRUE(GetData().FindBySymbol("USD").has_value());
  EXPECT_TRUE(GetData().FindBySymbol("Usd").has_value());
  EXPECT_TRUE(GetData().FindBySymbol("usd").has_value());
  EXPECT_TRUE(GetData().FindBySymbol("£E").has_value());
}

TEST(JapaneseMonetaryDataTest, FindBySymbol) {
  EXPECT_TRUE(GetData().FindBySymbol("USD").has_value());
  EXPECT_TRUE(GetData().FindBySymbol("€").has_value());
  EXPECT_TRUE(GetData().FindBySymbol("usd").has_value());
  EXPECT_FALSE(GetData().FindBySymbol("not a known symbol").has_value());
}

TEST(JapaneseMonetaryDataTest, FindByIsoCode) {
  EXPECT_NE(GetData().FindByIso4217Code("USD"), nullptr);

  EXPECT_EQ(GetData().FindByIso4217Code("€"), nullptr);
  EXPECT_EQ(GetData().FindByIso4217Code("usd"), nullptr);
}

TEST(JapaneseMonetaryDataTest, CurrencyInfo_GBP_EI) {
  const auto info = GetData().FindBySymbol("GBP_EI");
  ASSERT_TRUE(info.has_value());
  EXPECT_EQ(to_string(info->currency_info),
            "iso4217_code=GBP_EI subunit_type=HUNDRED "
            "unit_pron_with_country=えー_1 ぽんど_1 "
            "unit_pron_without_country=ぽんど_1 "
            "subunit_pron_with_country= subunit_pron_without_country=ぺんす_1");
}

TEST(JapaneseMonetaryDataTest, CurrencyInfo_USD) {
  const auto info = GetData().FindBySymbol("USD");
  ASSERT_TRUE(info.has_value());
  EXPECT_EQ(
      to_string(info->currency_info),
      "iso4217_code=USD subunit_type=HUNDRED "
      "unit_pron_with_country=あめりかどる_5 unit_pron_without_country=どる_1 "
      "subunit_pron_with_country= subunit_pron_without_country=せんと_0");
}

TEST(JapaneseMonetaryDataTest, CurrencyInfo_BHD) {
  const auto info = GetData().FindBySymbol("BHD");
  ASSERT_TRUE(info.has_value());
  EXPECT_EQ(to_string(info->currency_info),
            "iso4217_code=BHD subunit_type=THOUSAND "
            "unit_pron_with_country= unit_pron_without_country=でぃなーる "
            "subunit_pron_with_country= subunit_pron_without_country=ふぃるす");
}

TEST(JapaneseMonetaryDataTest, CurrencyInfo_MRU) {
  const auto info = GetData().FindBySymbol("MRU");
  ASSERT_TRUE(info.has_value());
  EXPECT_EQ(to_string(info->currency_info),
            "iso4217_code=MRU subunit_type=FIVE unit_pron_with_country= "
            "unit_pron_without_country=うぎあ subunit_pron_with_country= "
            "subunit_pron_without_country=こうむ");
}

TEST(JapaneseMonetaryDataTest, CurrencyInfo_XAU) {
  const auto info = GetData().FindBySymbol("XAU");
  ASSERT_TRUE(info.has_value());
  EXPECT_EQ(to_string(info->currency_info),
            "iso4217_code=XAU subunit_type=NONE unit_pron_with_country= "
            "unit_pron_without_country=ぎん subunit_pron_with_country= "
            "subunit_pron_without_country=ひゃくぶんのいちぐらむ");
}

TEST(JapaneseMonetaryDataTest, LongestSymbolPrefix) {
  const auto info = GetData().LongestSymbolPrefix("US$300");
  ASSERT_TRUE(info.has_value());
  EXPECT_EQ(info->symbol, "US$");
  EXPECT_EQ(info->currency_info.iso4217_code()->str(), "USD");
}

TEST(JapaneseMonetaryDataTest, LongestSymbolSuffix) {
  const auto info = GetData().LongestSymbolSuffix("This is 300 US$");
  ASSERT_TRUE(info.has_value());
  EXPECT_EQ(info->symbol, "US$");
  EXPECT_EQ(info->currency_info.iso4217_code()->str(), "USD");
}

TEST(JapaneseMonetaryDataTest, FromValidatesNullAndAlignment) {
  EXPECT_THAT(JapaneseMonetaryData::From(nullptr),
              absl_testing::StatusIs(absl::StatusCode::kInvalidArgument));
  {
    flatbuffers::FlatBufferBuilder empty_fbb;
    empty_fbb.Finish(CreateJapaneseMonetaryDataBuffer(empty_fbb));
    const auto* empty_root = flatbuffers::GetRoot<JapaneseMonetaryDataBuffer>(
        empty_fbb.GetBufferPointer());
    EXPECT_THAT(JapaneseMonetaryData::From(empty_root),
                absl_testing::StatusIs(absl::StatusCode::kInvalidArgument));
  }
  ABSL_ASSERT_OK_AND_ASSIGN(const JapaneseMonetaryData valid,
                            JapaneseMonetaryData::From(&GetDataBuffer()));
  EXPECT_TRUE(valid.FindBySymbol("USD").has_value());

  std::string raw;
  ABSL_ASSERT_OK(filesystem::GetContents(
      ::mecari::testing::GetDataDependencyFilepath(
          "mecari/mecari/semiotic/japanese_monetary_data/"
          "japanese_monetary_data.bin"),
      &raw, /*is_binary=*/true));
#ifndef __ANDROID__
  std::vector<uint64_t> storage((raw.size() + 4 + 7) / 8, 0);
  char* unaligned_base = reinterpret_cast<char*>(storage.data()) + 4;
  std::copy(raw.begin(), raw.end(), unaligned_base);
  const auto* misaligned =
      flatbuffers::GetRoot<JapaneseMonetaryDataBuffer>(unaligned_base);
  EXPECT_THAT(JapaneseMonetaryData::From(misaligned),
              absl_testing::StatusIs(absl::StatusCode::kInvalidArgument));
#endif
}

}  // namespace
}  // namespace mecari
