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

#include "mecari/semiotic/japanese_monetary_verbalization.h"

#include <string>

#include "absl/log/check.h"
#include "absl/status/status_matchers.h"
#include "flatbuffers/buffer.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "mecari/filesystem.h"
#include "mecari/pron_type.h"
#include "mecari/semiotic/japanese_monetary_data/japanese_monetary_data.h"
#include "mecari/semiotic/japanese_monetary_data/japanese_monetary_data.lite.fbs.h"
#include "mecari/semiotic/testing/readings_matcher.h"
#include "mecari/testing/get_runfiles_dir.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"

namespace mecari {
namespace {

using ::absl_testing::IsOkAndHolds;
using ::mecari::testing::ReadingsAre;

const JapaneseMonetaryDataBuffer& GetDataBuffer() {
  static const std::string* const kData = []() {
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

const JapaneseMonetaryData& GetData() {
  static const auto* const kData = new JapaneseMonetaryData(&GetDataBuffer());
  return *kData;
}

TEST(VerbalizeMonetaryFromIso4217CodeTest, Basic) {
  EXPECT_THAT(VerbalizeMonetaryFromIso4217Code(
                  GetData(), CurrencyUnitCountryVerbalizationType::ANY, "USD",
                  "3", "", ""),
              IsOkAndHolds(ReadingsAre({"さん", "どる"})));

  // 20 cents
  EXPECT_THAT(VerbalizeMonetaryFromIso4217Code(
                  GetData(), CurrencyUnitCountryVerbalizationType::ANY, "USD",
                  "0", "20", ""),
              IsOkAndHolds(ReadingsAre({"に", "じゅっ", "せんと"})));
  EXPECT_THAT(VerbalizeMonetaryFromIso4217Code(
                  GetData(), CurrencyUnitCountryVerbalizationType::ANY, "USD",
                  "0", "2", ""),
              IsOkAndHolds(ReadingsAre({"に", "じゅっ", "せんと"})));

  EXPECT_THAT(VerbalizeMonetaryFromIso4217Code(
                  GetData(), CurrencyUnitCountryVerbalizationType::ANY, "USD",
                  "0", "20", "", /*allow_subunits=*/false),
              IsOkAndHolds(ReadingsAre({"れー", "てん", "に", "どる"})));

  // We don't have country-specific USD subunits verbalization (e.g. US cents).
  EXPECT_THAT(
      VerbalizeMonetaryFromIso4217Code(
          GetData(), CurrencyUnitCountryVerbalizationType::WITH_COUNTRY, "USD",
          "0", "20", "", /*allow_subunits=*/true,
          /*allow_non_country_standalone_subunits=*/false),
      IsOkAndHolds(ReadingsAre({"れー", "てん", "に", "あめりかどる"})));
}

TEST(VerbalizeMonetaryFromIso4217CodeTest, Sandhi) {
  EXPECT_THAT(
      VerbalizeMonetaryFromIso4217Code(
          GetData(), CurrencyUnitCountryVerbalizationType::WITHOUT_COUNTRY,
          "JPY", "4", "", ""),
      IsOkAndHolds(ReadingsAre({"よ", "えん"})));
  EXPECT_THAT(
      VerbalizeMonetaryFromIso4217Code(
          GetData(), CurrencyUnitCountryVerbalizationType::WITHOUT_COUNTRY,
          "GBP", "10", "", ""),
      IsOkAndHolds(ReadingsAre({"じゅっ", "ぽんど"})));
}

TEST(VerbalizeMonetaryFromIso4217CodeTest, SandhiReadings) {
  EXPECT_THAT(
      VerbalizeMonetaryFromIso4217Code(
          GetData(), CurrencyUnitCountryVerbalizationType::WITHOUT_COUNTRY,
          "GBP", "10", "", "", /*allow_subunits=*/true,
          /*allow_non_country_standalone_subunits=*/true, PronType::kReadings),
      IsOkAndHolds(ReadingsAre({"じゅっ", "ぽんど"})));
  EXPECT_THAT(
      VerbalizeMonetaryFromIso4217Code(
          GetData(), CurrencyUnitCountryVerbalizationType::ANY, "USD", "0",
          "20", "", /*allow_subunits=*/true,
          /*allow_non_country_standalone_subunits=*/true, PronType::kReadings),
      IsOkAndHolds(ReadingsAre({"に", "じゅっ", "せんと"})));
  EXPECT_THAT(
      VerbalizeMonetaryFromIso4217Code(
          GetData(), CurrencyUnitCountryVerbalizationType::WITHOUT_COUNTRY,
          "JPY", "0", "10", "", /*allow_subunits=*/true,
          /*allow_non_country_standalone_subunits=*/true, PronType::kReadings),
      IsOkAndHolds(ReadingsAre({"じゅっ", "せん"})));
}

TEST(VerbalizeMonetaryFromIso4217CodeTest, Penny) {
  EXPECT_THAT(VerbalizeMonetaryFromIso4217Code(
                  GetData(), CurrencyUnitCountryVerbalizationType::ANY, "GBP",
                  "0", "01", ""),
              IsOkAndHolds(ReadingsAre({"いち", "ぺにー"})));
  EXPECT_THAT(VerbalizeMonetaryFromIso4217Code(
                  GetData(), CurrencyUnitCountryVerbalizationType::ANY, "GBP",
                  "0", "1", ""),
              IsOkAndHolds(ReadingsAre({"じゅー", "ぺんす"})));
}

TEST(VerbalizeMonetaryFromIso4217CodeTest, Quantity) {
  EXPECT_THAT(VerbalizeMonetaryFromIso4217Code(
                  GetData(), CurrencyUnitCountryVerbalizationType::ANY, "GBP",
                  "1", "", "十億"),
              IsOkAndHolds(ReadingsAre({"じゅー", "おく", "ぽんど"})));
  EXPECT_THAT(VerbalizeMonetaryFromIso4217Code(
                  GetData(), CurrencyUnitCountryVerbalizationType::ANY, "GBP",
                  "1", "", "百"),
              IsOkAndHolds(ReadingsAre({"ひゃく", "ぽんど"})));
  EXPECT_THAT(VerbalizeMonetaryFromIso4217Code(
                  GetData(), CurrencyUnitCountryVerbalizationType::ANY, "GBP",
                  "1", "", "千"),
              IsOkAndHolds(ReadingsAre({"せん", "ぽんど"})));
  EXPECT_THAT(VerbalizeMonetaryFromIso4217Code(
                  GetData(), CurrencyUnitCountryVerbalizationType::ANY, "GBP",
                  "1", "", "百万"),
              IsOkAndHolds(ReadingsAre({"ひゃく", "まん", "ぽんど"})));
  EXPECT_THAT(VerbalizeMonetaryFromIso4217Code(
                  GetData(), CurrencyUnitCountryVerbalizationType::ANY, "GBP",
                  "1", "", "十億"),
              IsOkAndHolds(ReadingsAre({"じゅー", "おく", "ぽんど"})));
  EXPECT_THAT(VerbalizeMonetaryFromIso4217Code(
                  GetData(), CurrencyUnitCountryVerbalizationType::ANY, "GBP",
                  "1", "", "兆"),
              IsOkAndHolds(ReadingsAre({"いっちょー", "ぽんど"})));
  // billion trillion
}

TEST(VerbalizeMonetaryFromIso4217CodeTest,
     AllowSubunitWhenSubunitPronIsMissing) {
  // We're missing the subunit pronunciation information for "SVC".
  // The output should be a decimal pronunciation with the unit only (as if
  // `allow_subunits` were false).
  EXPECT_THAT(
      VerbalizeMonetaryFromIso4217Code(
          GetData(), CurrencyUnitCountryVerbalizationType::WITHOUT_COUNTRY,
          /*iso4217_code=*/"SVC",
          /*int_part=*/"0",
          /*frac_part=*/"10",
          /*quantity=*/"",
          /*allow_subunits=*/true,
          /*allow_non_country_standalone_subunits=*/true,
          /*pron_type=*/PronType::kReadings),
      IsOkAndHolds(ReadingsAre({"れい", "てん", "いち", "ころん"})));
}

}  // namespace
}  // namespace mecari
