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

#include "mecari/semiotic/japanese_populate_money.h"

#include <string>

#include "absl/log/check.h"
#include "absl/status/status_matchers.h"
#include "flatbuffers/buffer.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "mecari/base_japanese_lattice.h"
#include "mecari/base_japanese_node.h"
#include "mecari/filesystem.h"
#include "mecari/pron_type.h"
#include "mecari/semiotic/japanese_monetary_data/japanese_monetary_data.h"
#include "mecari/semiotic/japanese_monetary_data/japanese_monetary_data.lite.fbs.h"
#include "mecari/semiotic/japanese_numeric_spans.h"
#include "mecari/semiotic/japanese_semiotic_populator.h"
#include "mecari/testing/get_runfiles_dir.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"

namespace mecari {
namespace {

using Node = BaseJapaneseNode<BaseJapaneseSubNode>;
using Allocator = BaseJapaneseLatticeAllocator<Node>;
class Lattice : public BaseJapaneseLattice<Lattice, Node, Allocator> {};

const JapaneseMonetaryDataBuffer& GetDataBuffer() {
  static const std::string* const kData = []() {
    auto* data = new std::string();
    CHECK_OK(filesystem::GetContents(
        ::mecari::testing::GetDataDependencyFilepath(
            "mecari/mecari/semiotic/japanese_monetary_data/"
            "japanese_monetary_data.bin"),
        data,
        /*is_binary=*/true));
    return data;
  }();
  return *flatbuffers::GetRoot<JapaneseMonetaryDataBuffer>(kData->data());
}

const JapaneseMonetaryData& GetData() {
  static const auto* const kData = new JapaneseMonetaryData(&GetDataBuffer());
  return *kData;
}

void PopulateMoney(Lattice* lattice, PronType pron_type = PronType::kProns) {
  SemioticLatticePopulator<Lattice> semiotic_populator(lattice, pron_type);
  PopulateMoney(GetData(), FindNumericSpans(lattice->text()),
                &semiotic_populator);
  // We do not call `semiotic_populator.Finish();` in these tests
  // as we're interested in the unreachable nodes as well.
}

TEST(JapanesePopulateMoneyTest, Cardinal_IsoCode) {
  Lattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("300JPY"));
  PopulateMoney(&lattice);
  EXPECT_EQ(lattice.DebugString(),
            "300JPY さんびゃく_1 えん_1 0 6 UNK MONEY\n"
            "300JPY さんびゃく_1 にほんえん_2 0 6 UNK MONEY_WITH_COUNTRY\n");
}

TEST(JapanesePopulateMoneyTest, Cardinal_Space_IsoCode) {
  Lattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("300 JPY"));
  PopulateMoney(&lattice);
  EXPECT_EQ(lattice.DebugString(),
            "300 JPY さんびゃく_1 えん_1 0 7 UNK MONEY\n"
            "300 JPY さんびゃく_1 にほんえん_2 0 7 UNK MONEY_WITH_COUNTRY\n");
}

TEST(JapanesePopulateMoneyTest, IsoCode_Cardinal) {
  Lattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("JPY300"));
  PopulateMoney(&lattice);
  EXPECT_EQ(lattice.DebugString(),
            "JPY300 さんびゃく_1 えん_1 0 6 UNK MONEY\n"
            "JPY300 さんびゃく_1 にほんえん_2 0 6 UNK MONEY_WITH_COUNTRY\n");
}

TEST(JapanesePopulateMoneyTest, IsoCode_Space_Cardinal) {
  Lattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("JPY 300"));
  PopulateMoney(&lattice);
  EXPECT_EQ(lattice.DebugString(),
            "JPY 300 さんびゃく_1 えん_1 0 7 UNK MONEY\n"
            "JPY 300 さんびゃく_1 にほんえん_2 0 7 UNK MONEY_WITH_COUNTRY\n");
}

TEST(JapanesePopulateMoneyTest, Cardinal_SymbolAny) {
  Lattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("300円"));
  PopulateMoney(&lattice);
  EXPECT_EQ(lattice.DebugString(), "300円 さんびゃく_1 えん_1 0 4 UNK MONEY\n");
}

TEST(JapanesePopulateMoneyTest, Cardinal_SymbolWithOrWithoutCountry) {
  Lattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("300DM"));
  PopulateMoney(&lattice);
  EXPECT_EQ(lattice.DebugString(),
            "300DM さんびゃく_1 まるく_1 0 5 UNK MONEY\n"
            "300DM さんびゃく_1 どいつまるく_4 0 5 UNK MONEY_WITH_COUNTRY\n");
}

TEST(JapanesePopulateMoneyTest, Cardinal_SymbolWithoutCountry) {
  Lattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("300円"));
  PopulateMoney(&lattice);
  EXPECT_EQ(lattice.DebugString(), "300円 さんびゃく_1 えん_1 0 4 UNK MONEY\n");
}

TEST(JapanesePopulateMoneyTest, Cardinal_SymbolWithCountry) {
  Lattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("300日本円"));
  PopulateMoney(&lattice);
  EXPECT_EQ(lattice.DebugString(),
            "300日本円 さんびゃく_1 にほんえん_2 0 6 UNK MONEY_WITH_COUNTRY\n");
}

TEST(JapanesePopulateMoneyTest, CardinalMan_SymbolWithoutCountry) {
  Lattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("$3万"));
  PopulateMoney(&lattice);
  EXPECT_EQ(lattice.DebugString(), "$3万 さん_0 まん_1 どる_1 0 3 UNK MONEY\n");
}

TEST(JapanesePopulateMoneyTest, CardinalMillion_SymbolWithoutCountry) {
  Lattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("$3M"));
  PopulateMoney(&lattice);
  EXPECT_EQ(lattice.DebugString(),
            "$3M さんびゃく_1 まん_1 どる_1 0 3 UNK MONEY\n");
}

TEST(JapanesePopulateMoneyTest, DecimalMan_SymbolWithoutCountry) {
  Lattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("$3.2万"));
  PopulateMoney(&lattice);
  EXPECT_EQ(
      lattice.DebugString(),
      "$3.2万 さん_0 てん_0 に_1 まん_1 どる_1 0 5 UNK MONEY_AS_DECIMAL\n");
}

TEST(JapanesePopulateMoneyTest, DecimalMillion_SymbolWithoutCountry) {
  Lattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("$3.2M"));
  PopulateMoney(&lattice);
  EXPECT_EQ(lattice.DebugString(),
            "$3.2M さんびゃく_1 に_1 じゅー_1 まん_1 どる_1 0 5 UNK"
            " MONEY_AS_DECIMAL\n");
}

TEST(JapanesePopulateMoneyTest, DecimalSubunit_SymbolWithoutCountry) {
  Lattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("$3.2"));
  PopulateMoney(&lattice);
  EXPECT_EQ(lattice.DebugString(),
            "$3.2 さん_0 どる_1 に_1 じゅっ_1 せんと_0 0 4 UNK MONEY\n"
            "$3.2 さん_0 てん_0 に_1 どる_1 0 4 UNK MONEY_AS_DECIMAL\n");
}

TEST(JapanesePopulateMoneyTest, Symbol_CardinalRange) {
  Lattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("$300-400"));
  PopulateMoney(&lattice);
  EXPECT_EQ(lattice.DebugString(),
            "$300 さんびゃく_1 どる_1 0 4 UNK MONEY\n"
            "$300-400 さんびゃく_1 から_0 よんひゃく_1 どる_1 0 8 UNK MONEY\n");
}

TEST(JapanesePopulateMoneyTest, Symbol_CardinalDashNonRange) {
  Lattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("¥500-"));
  PopulateMoney(&lattice);
  EXPECT_EQ(lattice.DebugString(), "¥500 ごひゃく_3 えん_1 0 4 UNK MONEY\n");
}

TEST(JapanesePopulateMoneyTest, Symbol_DecimalRangeWithQuantity) {
  Lattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("$3.2~4.5M"));
  PopulateMoney(&lattice);
  EXPECT_EQ(
      lattice.DebugString(),
      "$3.2 さん_0 どる_1 に_1 じゅっ_1 せんと_0 0 4 UNK MONEY\n"
      "$3.2 さん_0 てん_0 に_1 どる_1 0 4 UNK MONEY_AS_DECIMAL\n"
      "$3.2~4.5M さんびゃく_1 に_1 じゅー_1 まん_1"
      " から_0"
      " よんひゃく_1 ご_1 じゅー_1 まん_1 どる_1 0 9 UNK MONEY_AS_DECIMAL\n");
}

TEST(JapanesePopulateMoneyTest, TwoAmountsPrefixed) {
  Lattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("$100 $200"));
  PopulateMoney(&lattice);
  EXPECT_EQ(lattice.DebugString(),
            "$100 ひゃく_2 どる_1 0 4 UNK MONEY\n"
            "100 $ ひゃく_2 どる_1 1 6 UNK MONEY\n"
            "$200 にひゃく_3 どる_1 4 9 UNK MONEY\n");
}

TEST(JapanesePopulateMoneyTest, TwoAmountsSuffixed) {
  Lattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("100$ 200$"));
  PopulateMoney(&lattice);
  EXPECT_EQ(lattice.DebugString(),
            "100$ ひゃく_2 どる_1 0 4 UNK MONEY\n"
            "$ 200 にひゃく_3 どる_1 3 8 UNK MONEY\n"
            "200$ にひゃく_3 どる_1 4 9 UNK MONEY\n");
}

TEST(JapanesePopulateMoneyTest, LeftContextPunctuation) {
  Lattice lattice;
  ABSL_ASSERT_OK(lattice.SetText(":USD 201,142.84"));
  PopulateMoney(&lattice);
  EXPECT_EQ(
      lattice.DebugString(),
      "USD 201,142.84 に_1 じゅー_1 まん_1 せん_1 ひゃく_2 よん_1 じゅー_1"
      " に_1 どる_1 はち_2 じゅー_1 よん_1 せんと_0 1 15 UNK MONEY\n"
      "USD 201,142.84 に_1 じゅー_1 まん_1 せん_1 ひゃく_2 よん_1 じゅー_1"
      " にー_1 てん_0 はち_2 よん_1 どる_1 1 15 UNK MONEY_AS_DECIMAL\n"
      "USD 201,142.84 に_1 じゅー_1 まん_1 せん_1 ひゃく_2 よん_1 じゅー_1"
      " に_1 あめりかどる_5 はち_2 じゅー_1 よん_1 せんと_0 1 15 UNK"
      " MONEY_WITH_COUNTRY\n"
      "USD 201,142.84 に_1 じゅー_1 まん_1 せん_1 ひゃく_2 よん_1 じゅー_1"
      " にー_1 てん_0 はち_2 よん_1 あめりかどる_5 1 15 UNK"
      " MONEY_WITH_COUNTRY_AS_DECIMAL\n");
}

TEST(JapanesePopulateMoneyTest, EurozoneLegacy_IsoPrefix) {
  Lattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("ESP32"));
  PopulateMoney(&lattice);
  EXPECT_EQ(lattice.DebugString(), "");
}

TEST(JapanesePopulateMoneyTest, ZeroZero) {
  Lattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("00JPY"));
  PopulateMoney(&lattice);
  EXPECT_EQ(lattice.DebugString(),
            "00JPY ぜろ_1 えん_1 0 5 UNK MONEY\n"
            "00JPY ぜろ_1 にほんえん_2 0 5 UNK MONEY_WITH_COUNTRY\n");
}

TEST(JapanesePopulateMoneyTest,
     DecimalWithQuantityAndLeadingZeroFractionalPart) {
  Lattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("1.05億米ドル"));
  PopulateMoney(&lattice);
  EXPECT_EQ(lattice.DebugString(),
            "1.05億米ドル いっ_2 てん_0 ぜろ_1 ご_1 おく_0 べーどる_1 0 8 UNK"
            " MONEY_WITH_COUNTRY_AS_DECIMAL\n");
}

TEST(JapanesePopulateMoneyTest,
     LargeDecimalWithQuantityAndLeadingZeroFractionalPart) {
  Lattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("1兆1,892.05億米ドル"));
  PopulateMoney(&lattice);
  EXPECT_EQ(lattice.DebugString(),
            "1兆1,892.05億米ドル いっちょー_0 せん_1 はっぴゃく_4 きゅー_1 "
            "じゅー_1 にー_1 てん_0 ぜろ_1 ご_1 おく_0 べーどる_1 0 14 UNK"
            " MONEY_WITH_COUNTRY_AS_DECIMAL\n");
}

TEST(JapanesePopulateMoneyTest, ReadingsSandhi) {
  {
    Lattice lattice;
    ABSL_ASSERT_OK(lattice.SetText("$3.2"));
    PopulateMoney(&lattice, PronType::kReadings);
    EXPECT_EQ(lattice.DebugString(),
              "$3.2 さん_0 どる_1 に_1 じゅっ_1 せんと_0 0 4 UNK MONEY\n"
              "$3.2 さん_0 てん_0 に_1 どる_1 0 4 UNK MONEY_AS_DECIMAL\n");
  }
  {
    Lattice lattice;
    ABSL_ASSERT_OK(lattice.SetText("£10"));
    PopulateMoney(&lattice, PronType::kReadings);
    EXPECT_EQ(lattice.DebugString(), "£10 じゅっ_1 ぽんど_1 0 3 UNK MONEY\n");
  }
}

}  // namespace
}  // namespace mecari
