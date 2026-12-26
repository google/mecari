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

#include "mecari/semiotic/japanese_populate_numbers.h"

#include "absl/status/status_matchers.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "mecari/base_japanese_lattice.h"
#include "mecari/base_japanese_node.h"
#include "mecari/pron_type.h"
#include "mecari/semiotic/japanese_numeric_spans.h"
#include "mecari/semiotic/japanese_semiotic_populator.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"

namespace mecari {
namespace {

using Node = BaseJapaneseNode<BaseJapaneseSubNode>;
using Allocator = BaseJapaneseLatticeAllocator<Node>;
class Lattice : public BaseJapaneseLattice<Lattice, Node, Allocator> {};

void PopulateNumbers(
    Lattice* lattice, PronType pron_type = PronType::kProns,
    KanjiNumbersMode kanji_numbers_mode = KanjiNumbersMode::kAll) {
  SemioticLatticePopulator<Lattice> semiotic_populator(lattice, pron_type);
  PopulateNumbers(FindNumericSpans(lattice->text(), kanji_numbers_mode),
                  &semiotic_populator);
  semiotic_populator.Finish();
}

TEST(JapanesePopulateNumbersTest, TwoFiveSingleDigit) {
  Lattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("2 5"));
  PopulateNumbers(&lattice);
  EXPECT_EQ(lattice.DebugString(),
            "2 に_1 0 1 UNK INTEGER\n"
            "2 にー_1 0 1 UNK DIGITS\n"
            "2 つー_1 0 1 UNK DIGITS_EN\n"
            "5 ご_1 1 3 UNK INTEGER\n"
            "5 ごー_1 1 3 UNK DIGITS\n"
            "5 ふぁいぶ_1 1 3 UNK DIGITS_EN\n");
}

TEST(JapanesePopulateNumbersTest, TwoFiveElongation) {
  Lattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("502"));
  PopulateNumbers(&lattice);
  EXPECT_EQ(lattice.DebugString(),
            "502 ごひゃく_3 に_1 0 3 UNK INTEGER\n"
            "502 ごー_1 ぜろ_1 にー_1 0 3 UNK DIGITS\n"
            "502 ごー_1 ぜろ_1 に_1 0 3 UNK DIGITS_S\n"
            "502 ごー_1 れー_1 にー_1 0 3 UNK DIGITS_ZERO_REI\n"
            "502 ごー_1 れー_1 に_1 0 3 UNK DIGITS_ZERO_REI_S\n"
            "502 ごー_1 まる_0 にー_1 0 3 UNK DIGITS_ZERO_MARU\n"
            "502 ごー_1 まる_0 に_1 0 3 UNK DIGITS_ZERO_MARU_S\n"
            "502 ふぁいぶ_1 ぜろ_1 つー_1 0 3 UNK DIGITS_EN\n");
}

TEST(JapanesePopulateNumbersTest, RemovesRedundantDecimalDotNode) {
  Lattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("0.5"));
  lattice.Insert(0, 1)->set_pron("まる");
  lattice.Insert(1, 2)->set_pron("てん");
  lattice.Insert(2, 3)->set_pron("ふぁいぶ");
  PopulateNumbers(&lattice);
  EXPECT_EQ("0.5 れー_1 てん_0 ご_1 0 3 UNK DECIMAL\n", lattice.DebugString());
}

TEST(JapanesePopulateNumbersTest, SpaceSeparatedDigitGroups) {
  Lattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("1 300"));
  PopulateNumbers(&lattice);
  EXPECT_EQ(lattice.DebugString(),
            "1 いち_2 0 1 UNK INTEGER\n"
            "1 わん_1 0 1 UNK DIGITS_EN\n"
            "1 300 せん_1 さんびゃく_1 0 5 UNK INTEGER\n"
            "300 さんびゃく_1 1 5 UNK INTEGER\n"
            "300 さん_0 ぜろ_1 ぜろ_1 1 5 UNK DIGITS\n"
            "300 さん_0 れー_1 れー_1 1 5 UNK DIGITS_ZERO_REI\n"
            "300 さん_0 まる_0 まる_0 1 5 UNK DIGITS_ZERO_MARU\n"
            "300 すりー_2 ぜろ_1 ぜろ_1 1 5 UNK DIGITS_EN\n");
}

TEST(JapanesePopulateNumbersTest, TwoDigitsLeadingZero) {
  Lattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("02"));
  PopulateNumbers(&lattice);
  EXPECT_EQ(lattice.DebugString(),
            "02 に_1 0 2 UNK INTEGER\n"
            "02 ぜろ_1 にー_1 0 2 UNK DIGITS\n"
            "02 ぜろ_1 に_1 0 2 UNK DIGITS_S\n"
            "02 れー_1 にー_1 0 2 UNK DIGITS_ZERO_REI\n"
            "02 れー_1 に_1 0 2 UNK DIGITS_ZERO_REI_S\n"
            "02 まる_0 にー_1 0 2 UNK DIGITS_ZERO_MARU\n"
            "02 まる_0 に_1 0 2 UNK DIGITS_ZERO_MARU_S\n"
            "02 ぜろ_1 つー_1 0 2 UNK DIGITS_EN\n");
}

TEST(JapanesePopulateNumbersTest, ThreeDigitsTrailingZero) {
  Lattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("780"));
  PopulateNumbers(&lattice);
  EXPECT_EQ(lattice.DebugString(),
            "780 ななひゃく_2 はち_2 じゅー_1 0 3 UNK INTEGER\n"
            "780 なな_1 はち_2 ぜろ_1 0 3 UNK DIGITS\n"
            "780 なな_1 はち_2 れー_1 0 3 UNK DIGITS_ZERO_REI\n"
            "780 なな_1 はち_2 まる_0 0 3 UNK DIGITS_ZERO_MARU\n"
            "780 せぶん_1 えいと_1 ぜろ_1 0 3 UNK DIGITS_EN\n");
}

TEST(JapanesePopulateNumbersTest, ThreeDigitsTrailingZeroReadings) {
  Lattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("780"));
  PopulateNumbers(&lattice, PronType::kReadings);
  EXPECT_EQ(lattice.DebugString(),
            "780 ななひゃく_2 はち_2 じゅう_1 0 3 UNK INTEGER\n"
            "780 なな_1 はち_2 ぜろ_1 0 3 UNK DIGITS\n"
            "780 なな_1 はち_2 れい_1 0 3 UNK DIGITS_ZERO_REI\n"
            "780 なな_1 はち_2 まる_0 0 3 UNK DIGITS_ZERO_MARU\n"
            "780 せぶん_1 えいと_1 ぜろ_1 0 3 UNK DIGITS_EN\n");
}

TEST(JapanesePopulateNumbersTest, TestNodeDoesNotStartAtDecimalFraction_1) {
  Lattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("1 99.8 104.3"));
  PopulateNumbers(&lattice, PronType::kReadings);

  // [8 104] should not be a node here.
  EXPECT_EQ(lattice.DebugString(),
            "1 いち_2 0 1 UNK INTEGER\n"
            "1 わん_1 0 1 UNK DIGITS_EN\n"
            "99.8 きゅう_1 じゅう_1 きゅう_1 てん_0 はち_2 1 6 UNK DECIMAL\n"
            "104.3 ひゃく_2 よん_1 てん_0 さん_0 6 12 UNK DECIMAL\n");
}

TEST(JapanesePopulateNumbersTest, TestNodeDoesNotStartAtDecimalFraction_2) {
  Lattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("1 99.8 100"));
  PopulateNumbers(&lattice, PronType::kReadings);

  // [8 100] should not be a node here.
  EXPECT_EQ(lattice.DebugString(),
            "1 いち_2 0 1 UNK INTEGER\n"
            "1 わん_1 0 1 UNK DIGITS_EN\n"
            "99.8 きゅう_1 じゅう_1 きゅう_1 てん_0 はち_2 1 6 UNK DECIMAL\n"
            "100 ひゃく_2 6 10 UNK INTEGER\n"
            "100 いち_2 ぜろ_1 ぜろ_1 6 10 UNK DIGITS\n"
            "100 いち_2 れい_1 れい_1 6 10 UNK DIGITS_ZERO_REI\n"
            "100 いち_2 まる_0 まる_0 6 10 UNK DIGITS_ZERO_MARU\n"
            "100 わん_1 ぜろ_1 ぜろ_1 6 10 UNK DIGITS_EN\n");
}

TEST(JapanesePopulateNumbersTest, TestMixedArabicKanjiDecimal) {
  Lattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("700万 160 620.00000"));
  PopulateNumbers(&lattice, PronType::kReadings);
  EXPECT_EQ(lattice.DebugString(),
            "700万 ななひゃく_2 まん_1 0 4 UNK INTEGER\n"
            "160 ひゃく_2 ろく_2 じゅう_1 4 8 UNK INTEGER\n"
            "160 いち_2 ろく_2 ぜろ_1 4 8 UNK DIGITS\n"
            "160 いち_2 ろく_2 れい_1 4 8 UNK DIGITS_ZERO_REI\n"
            "160 いち_2 ろく_2 まる_0 4 8 UNK DIGITS_ZERO_MARU\n"
            "160 わん_1 しっくす_1 ぜろ_1 4 8 UNK DIGITS_EN\n"
            "620.00000 ろっぴゃく_4 に_1 じゅっ_1 てん_0 ぜろ_1 ぜろ_1 ぜろ_1 "
            "ぜろ_1 ぜろ_1 8 18 UNK DECIMAL\n");
}

TEST(JapanesePopulateNumbersTest, TenjiSkipsEnglishDigits) {
  Lattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("1/2"));
  PopulateNumbers(&lattice, PronType::kTenji,
                  KanjiNumbersMode::kPureSubMyriadOnly);
  EXPECT_EQ(lattice.DebugString(),
            "1 いち_2 0 1 UNK INTEGER\n"
            "2 に_1 2 3 UNK INTEGER\n"
            "2 にー_1 2 3 UNK DIGITS\n");
}

TEST(JapanesePopulateNumbersTest, TenjiPureSubMyriadKanjiNumbers) {
  {
    Lattice lattice;
    ABSL_ASSERT_OK(lattice.SetText("十九 二〇二六"));
    PopulateNumbers(&lattice, PronType::kTenji,
                    KanjiNumbersMode::kPureSubMyriadOnly);
    EXPECT_EQ(
        lattice.DebugString(),
        "十九 じゅー_1 きゅー_1 0 2 UNK INTEGER\n"
        "二〇二六 にせん_2 に_1 じゅー_1 ろく_2 2 7 UNK INTEGER\n"
        "二〇二六 にー_1 ぜろ_1 にー_1 ろく_2 2 7 UNK DIGITS\n"
        "二〇二六 にー_1 れい_1 にー_1 ろく_2 2 7 UNK DIGITS_ZERO_REI\n"
        "二〇二六 にー_1 まる_0 にー_1 ろく_2 2 7 UNK DIGITS_ZERO_MARU\n");
  }
  {
    // Leading-zero two-digit Kanji spans populate DIGITS* only, not INTEGER.
    Lattice lattice;
    ABSL_ASSERT_OK(lattice.SetText("〇〇 〇二 〇三"));
    PopulateNumbers(&lattice, PronType::kTenji,
                    KanjiNumbersMode::kPureSubMyriadOnly);
    EXPECT_EQ(lattice.DebugString(),
              "〇〇 ぜろ_1 ぜろ_1 0 2 UNK DIGITS\n"
              "〇〇 れい_1 れい_1 0 2 UNK DIGITS_ZERO_REI\n"
              "〇〇 まる_0 まる_0 0 2 UNK DIGITS_ZERO_MARU\n"
              "〇二 ぜろ_1 にー_1 2 5 UNK DIGITS\n"
              "〇二 ぜろ_1 に_1 2 5 UNK DIGITS_S\n"
              "〇二 れい_1 にー_1 2 5 UNK DIGITS_ZERO_REI\n"
              "〇二 れい_1 に_1 2 5 UNK DIGITS_ZERO_REI_S\n"
              "〇二 まる_0 にー_1 2 5 UNK DIGITS_ZERO_MARU\n"
              "〇二 まる_0 に_1 2 5 UNK DIGITS_ZERO_MARU_S\n"
              "〇三 ぜろ_1 さん_0 5 8 UNK DIGITS\n"
              "〇三 れい_1 さん_0 5 8 UNK DIGITS_ZERO_REI\n"
              "〇三 まる_0 さん_0 5 8 UNK DIGITS_ZERO_MARU\n");
  }
}

TEST(JapanesePopulateNumbersTest, TenjiIssenAdjacentToMyriadPower) {
  auto populate = [](const char* text) {
    Lattice lattice;
    ABSL_EXPECT_OK(lattice.SetText(text));
    PopulateNumbers(&lattice, PronType::kTenji,
                    KanjiNumbersMode::kPureSubMyriadOnly);
    return lattice.DebugString();
  };

  EXPECT_EQ(populate("1000万"),
            "1000 せん_1 0 4 UNK INTEGER\n"
            "1000 いっせん_3 0 4 UNK INTEGER\n"
            "1000 いち_2 ぜろ_1 ぜろ_1 ぜろ_1 0 4 UNK DIGITS\n"
            "1000 いち_2 れい_1 れい_1 れい_1 0 4 UNK DIGITS_ZERO_REI\n"
            "1000 いち_2 まる_0 まる_0 まる_0 0 4 UNK DIGITS_ZERO_MARU\n");
  EXPECT_EQ(populate("1000萬"),
            "1000 せん_1 0 4 UNK INTEGER\n"
            "1000 いっせん_3 0 4 UNK INTEGER\n"
            "1000 いち_2 ぜろ_1 ぜろ_1 ぜろ_1 0 4 UNK DIGITS\n"
            "1000 いち_2 れい_1 れい_1 れい_1 0 4 UNK DIGITS_ZERO_REI\n"
            "1000 いち_2 まる_0 まる_0 まる_0 0 4 UNK DIGITS_ZERO_MARU\n");
  EXPECT_EQ(populate("1,000億"),
            "1,000 せん_1 0 5 UNK INTEGER\n"
            "1,000 いっせん_3 0 5 UNK INTEGER\n"
            "1,000 いち_2 ぜろ_1 ぜろ_1 ぜろ_1 0 5 UNK DIGITS\n"
            "1,000 いち_2 れい_1 れい_1 れい_1 0 5 UNK DIGITS_ZERO_REI\n"
            "1,000 いち_2 まる_0 まる_0 まる_0 0 5 UNK DIGITS_ZERO_MARU\n");
  EXPECT_EQ(populate("2万1000"),
            "2 に_1 0 1 UNK INTEGER\n"
            "2 にー_1 0 1 UNK DIGITS\n"
            "1000 せん_1 2 6 UNK INTEGER\n"
            "1000 いっせん_3 2 6 UNK INTEGER\n"
            "1000 いち_2 ぜろ_1 ぜろ_1 ぜろ_1 2 6 UNK DIGITS\n"
            "1000 いち_2 れい_1 れい_1 れい_1 2 6 UNK DIGITS_ZERO_REI\n"
            "1000 いち_2 まる_0 まる_0 まる_0 2 6 UNK DIGITS_ZERO_MARU\n");
  EXPECT_EQ(populate("十万1000"),
            "十 じゅー_1 0 1 UNK INTEGER\n"
            "1000 せん_1 2 6 UNK INTEGER\n"
            "1000 いっせん_3 2 6 UNK INTEGER\n"
            "1000 いち_2 ぜろ_1 ぜろ_1 ぜろ_1 2 6 UNK DIGITS\n"
            "1000 いち_2 れい_1 れい_1 れい_1 2 6 UNK DIGITS_ZERO_REI\n"
            "1000 いち_2 まる_0 まる_0 まる_0 2 6 UNK DIGITS_ZERO_MARU\n");
  EXPECT_EQ(populate("1000兆"),
            "1000 せん_1 0 4 UNK INTEGER\n"
            "1000 いっせん_3 0 4 UNK INTEGER\n"
            "1000 いち_2 ぜろ_1 ぜろ_1 ぜろ_1 0 4 UNK DIGITS\n"
            "1000 いち_2 れい_1 れい_1 れい_1 0 4 UNK DIGITS_ZERO_REI\n"
            "1000 いち_2 まる_0 まる_0 まる_0 0 4 UNK DIGITS_ZERO_MARU\n");
  EXPECT_EQ(populate("1000京"),
            "1000 せん_1 0 4 UNK INTEGER\n"
            "1000 いっせん_3 0 4 UNK INTEGER\n"
            "1000 いち_2 ぜろ_1 ぜろ_1 ぜろ_1 0 4 UNK DIGITS\n"
            "1000 いち_2 れい_1 れい_1 れい_1 0 4 UNK DIGITS_ZERO_REI\n"
            "1000 いち_2 まる_0 まる_0 まる_0 0 4 UNK DIGITS_ZERO_MARU\n");
  // Words starting with 京 (e.g. 1000京都) keep せん alongside いっせん.
  EXPECT_EQ(populate("1000京都"),
            "1000 せん_1 0 4 UNK INTEGER\n"
            "1000 いっせん_3 0 4 UNK INTEGER\n"
            "1000 いち_2 ぜろ_1 ぜろ_1 ぜろ_1 0 4 UNK DIGITS\n"
            "1000 いち_2 れい_1 れい_1 れい_1 0 4 UNK DIGITS_ZERO_REI\n"
            "1000 いち_2 まる_0 まる_0 まる_0 0 4 UNK DIGITS_ZERO_MARU\n");
  // Non-numeric words ending with 京/兆 and standalone 1000 emit only せん.
  EXPECT_EQ(populate("東京1000円"),
            "1000 せん_1 2 6 UNK INTEGER\n"
            "1000 いち_2 ぜろ_1 ぜろ_1 ぜろ_1 2 6 UNK DIGITS\n"
            "1000 いち_2 れい_1 れい_1 れい_1 2 6 UNK DIGITS_ZERO_REI\n"
            "1000 いち_2 まる_0 まる_0 まる_0 2 6 UNK DIGITS_ZERO_MARU\n");
  EXPECT_EQ(populate("前兆1000"),
            "1000 せん_1 2 6 UNK INTEGER\n"
            "1000 いち_2 ぜろ_1 ぜろ_1 ぜろ_1 2 6 UNK DIGITS\n"
            "1000 いち_2 れい_1 れい_1 れい_1 2 6 UNK DIGITS_ZERO_REI\n"
            "1000 いち_2 まる_0 まる_0 まる_0 2 6 UNK DIGITS_ZERO_MARU\n");
  EXPECT_EQ(populate("1000円"),
            "1000 せん_1 0 4 UNK INTEGER\n"
            "1000 いち_2 ぜろ_1 ぜろ_1 ぜろ_1 0 4 UNK DIGITS\n"
            "1000 いち_2 れい_1 れい_1 れい_1 0 4 UNK DIGITS_ZERO_REI\n"
            "1000 いち_2 まる_0 まる_0 まる_0 0 4 UNK DIGITS_ZERO_MARU\n");
}

TEST(JapanesePopulateNumbersTest, TenjiKanjiMiddleDotDecimals) {
  {
    // Both the DECIMAL node and the separate [二][・][二六] path remain in the
    // lattice so event names like 二・二六事件 can stay split.
    Lattice lattice;
    ABSL_ASSERT_OK(lattice.SetText("二・二六事件"));
    lattice.Insert(1, 2)->set_pron("sil-s");
    lattice.Insert(4, 6)->set_pron("じけん");
    PopulateNumbers(&lattice, PronType::kTenji,
                    KanjiNumbersMode::kPureSubMyriadOnly);
    EXPECT_EQ(lattice.DebugString(),
              "二・二六 にー_1 てん_0 にー_1 ろく_2 0 4 UNK DECIMAL\n"
              "二 に_1 0 1 UNK INTEGER\n"
              "二 にー_1 0 1 UNK DIGITS\n"
              "・ sil-s 1 2\n"
              "二六 に_1 じゅー_1 ろく_2 2 4 UNK INTEGER\n"
              "二六 にー_1 ろく_2 2 4 UNK DIGITS\n"
              "事件 じけん 4 6\n");
  }
  {
    Lattice lattice;
    ABSL_ASSERT_OK(lattice.SetText("六十六・五"));
    lattice.Insert(3, 4)->set_pron("sil-s");
    PopulateNumbers(&lattice, PronType::kTenji,
                    KanjiNumbersMode::kPureSubMyriadOnly);
    EXPECT_EQ(lattice.DebugString(),
              "六十六・五 ろく_2 じゅー_1 ろく_2 てん_0 ご_1 0 5 UNK DECIMAL\n"
              "六十六 ろく_2 じゅー_1 ろく_2 0 3 UNK INTEGER\n"
              "・ sil-s 3 4\n"
              "五 ご_1 4 5 UNK INTEGER\n"
              "五 ごー_1 4 5 UNK DIGITS\n");
  }
  {
    Lattice lattice;
    ABSL_ASSERT_OK(lattice.SetText("〇・〇五"));
    lattice.Insert(1, 2)->set_pron("sil-s");
    PopulateNumbers(&lattice, PronType::kTenji,
                    KanjiNumbersMode::kPureSubMyriadOnly);
    EXPECT_EQ(lattice.DebugString(),
              "〇・〇五 れい_1 てん_0 れい_1 ごー_1 0 4 UNK DECIMAL\n"
              "〇・〇五 れい_1 てん_0 れい_1 ご_1 0 4 UNK DECIMAL_S\n"
              "〇 ぜろ_1 0 1 UNK INTEGER\n"
              "〇 れい_1 0 1 UNK DIGITS_ZERO_REI\n"
              "〇 まる_0 0 1 UNK DIGITS_ZERO_MARU\n"
              "・ sil-s 1 2\n"
              "〇五 ぜろ_1 ごー_1 2 4 UNK DIGITS\n"
              "〇五 ぜろ_1 ご_1 2 4 UNK DIGITS_S\n"
              "〇五 れい_1 ごー_1 2 4 UNK DIGITS_ZERO_REI\n"
              "〇五 れい_1 ご_1 2 4 UNK DIGITS_ZERO_REI_S\n"
              "〇五 まる_0 ごー_1 2 4 UNK DIGITS_ZERO_MARU\n"
              "〇五 まる_0 ご_1 2 4 UNK DIGITS_ZERO_MARU_S\n");
  }
}

TEST(JapanesePopulateNumbersTest, NonTenjiModesSkipTenjiSpecificCandidates) {
  for (const PronType pron_type : {PronType::kProns, PronType::kReadings}) {
    // 1000 adjacent to a myriad power does not emit いっせん in non-Tenji
    // modes.
    {
      Lattice lattice;
      ABSL_ASSERT_OK(lattice.SetText("1000万"));
      PopulateNumbers(&lattice, pron_type,
                      KanjiNumbersMode::kPureSubMyriadOnly);
      EXPECT_EQ(
          lattice.DebugString(),
          pron_type == PronType::kProns
              ? "1000 せん_1 0 4 UNK INTEGER\n"
                "1000 いち_2 ぜろ_1 ぜろ_1 ぜろ_1 0 4 UNK DIGITS\n"
                "1000 いち_2 れー_1 れー_1 れー_1 0 4 UNK DIGITS_ZERO_REI\n"
                "1000 いち_2 まる_0 まる_0 まる_0 0 4 UNK DIGITS_ZERO_MARU\n"
                "1000 わん_1 ぜろ_1 ぜろ_1 ぜろ_1 0 4 UNK DIGITS_EN\n"
              : "1000 せん_1 0 4 UNK INTEGER\n"
                "1000 いち_2 ぜろ_1 ぜろ_1 ぜろ_1 0 4 UNK DIGITS\n"
                "1000 いち_2 れい_1 れい_1 れい_1 0 4 UNK DIGITS_ZERO_REI\n"
                "1000 いち_2 まる_0 まる_0 まる_0 0 4 UNK DIGITS_ZERO_MARU\n"
                "1000 わん_1 ぜろ_1 ぜろ_1 ぜろ_1 0 4 UNK DIGITS_EN\n");
    }
    {
      Lattice lattice;
      ABSL_ASSERT_OK(lattice.SetText("2万1000"));
      PopulateNumbers(&lattice, pron_type,
                      KanjiNumbersMode::kPureSubMyriadOnly);
      EXPECT_EQ(
          lattice.DebugString(),
          pron_type == PronType::kProns
              ? "2 に_1 0 1 UNK INTEGER\n"
                "2 にー_1 0 1 UNK DIGITS\n"
                "2 つー_1 0 1 UNK DIGITS_EN\n"
                "1000 せん_1 2 6 UNK INTEGER\n"
                "1000 いち_2 ぜろ_1 ぜろ_1 ぜろ_1 2 6 UNK DIGITS\n"
                "1000 いち_2 れー_1 れー_1 れー_1 2 6 UNK DIGITS_ZERO_REI\n"
                "1000 いち_2 まる_0 まる_0 まる_0 2 6 UNK DIGITS_ZERO_MARU\n"
                "1000 わん_1 ぜろ_1 ぜろ_1 ぜろ_1 2 6 UNK DIGITS_EN\n"
              : "2 に_1 0 1 UNK INTEGER\n"
                "2 にー_1 0 1 UNK DIGITS\n"
                "2 つー_1 0 1 UNK DIGITS_EN\n"
                "1000 せん_1 2 6 UNK INTEGER\n"
                "1000 いち_2 ぜろ_1 ぜろ_1 ぜろ_1 2 6 UNK DIGITS\n"
                "1000 いち_2 れい_1 れい_1 れい_1 2 6 UNK DIGITS_ZERO_REI\n"
                "1000 いち_2 まる_0 まる_0 まる_0 2 6 UNK DIGITS_ZERO_MARU\n"
                "1000 わん_1 ぜろ_1 ぜろ_1 ぜろ_1 2 6 UNK DIGITS_EN\n");
    }
    // Kanji middle-dot decimals do not dual-populate individual INTEGER/DIGITS
    // nodes in non-Tenji modes.
    {
      Lattice lattice;
      ABSL_ASSERT_OK(lattice.SetText("二・二六事件"));
      lattice.Insert(0, 1)->set_pron("に");
      lattice.Insert(1, 2)->set_pron("sil-s");
      lattice.Insert(2, 4)->set_pron("にろく");
      lattice.Insert(4, 6)->set_pron("じけん");
      PopulateNumbers(&lattice, pron_type,
                      KanjiNumbersMode::kPureSubMyriadOnly);
      EXPECT_EQ(lattice.DebugString(),
                "二 に 0 1\n"
                "二・二六 にー_1 てん_0 にー_1 ろく_2 0 4 UNK DECIMAL\n"
                "・ sil-s 1 2\n"
                "二六 にろく 2 4\n"
                "事件 じけん 4 6\n");
    }
  }
}

}  // namespace
}  // namespace mecari
