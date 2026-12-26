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

#include "mecari/japanese_util.h"

#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/strings/string_view.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"

namespace mecari::japanese_util {

using ::absl_testing::StatusIs;
using ::testing::Eq;

TEST(JapaneseUtilTest, IsKana) {
  EXPECT_TRUE(IsKana("あいう"));
  EXPECT_TRUE(IsKana("アイウ"));
  EXPECT_FALSE(IsKana("京都"));
  EXPECT_FALSE(IsKana("あ京都"));
  EXPECT_FALSE(IsKana("ア京都"));
  EXPECT_FALSE(IsKana(""));
}

TEST(JapaneseUtilTest, ContainsNonKanaOrKanjiLetter) {
  EXPECT_FALSE(ContainsNonKanaOrKanjiLetter(""));
  EXPECT_FALSE(ContainsNonKanaOrKanjiLetter("あいうえお"));
  EXPECT_FALSE(ContainsNonKanaOrKanjiLetter("アイウエオ"));
  EXPECT_FALSE(ContainsNonKanaOrKanjiLetter("東京"));
  EXPECT_FALSE(ContainsNonKanaOrKanjiLetter("グーグル"));
  EXPECT_FALSE(ContainsNonKanaOrKanjiLetter("日々"));
  EXPECT_FALSE(ContainsNonKanaOrKanjiLetter("〻"));
  EXPECT_FALSE(ContainsNonKanaOrKanjiLetter("〆切"));
  EXPECT_FALSE(ContainsNonKanaOrKanjiLetter("帯〆"));
  EXPECT_FALSE(ContainsNonKanaOrKanjiLetter("〼"));
  EXPECT_FALSE(ContainsNonKanaOrKanjiLetter("〱"));
  EXPECT_FALSE(ContainsNonKanaOrKanjiLetter("ｰ"));
  EXPECT_FALSE(ContainsNonKanaOrKanjiLetter("ﾞ"));
  EXPECT_FALSE(ContainsNonKanaOrKanjiLetter("ﾟ"));
  EXPECT_FALSE(ContainsNonKanaOrKanjiLetter("12345"));
  EXPECT_FALSE(ContainsNonKanaOrKanjiLetter("１２３４５"));
  EXPECT_FALSE(ContainsNonKanaOrKanjiLetter("。、！？・-—¥$100"));
  EXPECT_FALSE(ContainsNonKanaOrKanjiLetter("東京タワー123号"));

  EXPECT_TRUE(ContainsNonKanaOrKanjiLetter("a"));
  EXPECT_TRUE(ContainsNonKanaOrKanjiLetter("ABC"));
  EXPECT_TRUE(ContainsNonKanaOrKanjiLetter("ＡＢＣ"));
  EXPECT_TRUE(ContainsNonKanaOrKanjiLetter("αβγ"));
  EXPECT_TRUE(ContainsNonKanaOrKanjiLetter("Привет"));
  EXPECT_TRUE(ContainsNonKanaOrKanjiLetter("µ"));
  EXPECT_TRUE(ContainsNonKanaOrKanjiLetter("Ā"));
  EXPECT_TRUE(ContainsNonKanaOrKanjiLetter("東京abc"));
  EXPECT_TRUE(ContainsNonKanaOrKanjiLetter("3CCD方式"));
  EXPECT_TRUE(ContainsNonKanaOrKanjiLetter("10µm"));
}

TEST(JapaneseUtilTest, ToHiragana) {
  EXPECT_EQ(ToHiragana(""), "");
  EXPECT_EQ(ToHiragana("アイウ"), "あいう");
  EXPECT_EQ(ToHiragana("グーグル"), "ぐーぐる");
  EXPECT_EQ(ToHiragana("アイウえお"), "あいうえお");
  EXPECT_EQ(ToHiragana("abcアイウde"), "abcあいうde");
  EXPECT_EQ(ToHiragana("ヴァイオリン"), "ゔぁいおりん");

  // ToHiragana doesn't remove the middle dot.
  EXPECT_EQ(ToHiragana("アイ・ウエオ"), "あい・うえお");

  EXPECT_EQ(
      ToHiragana("アイウエオァィゥェォカキクケコガギグゲゴサシスセソザジズゼゾ"
                 "タチツテト"
                 "ダヂヅデドッナニヌネノハヒフヘホバビブベボパピプペポマミムメ"
                 "モヤユヨャ"
                 "ュョラリルレロワヮヲンヰヱヴ"),
      "あいうえおぁぃぅぇぉかきくけこがぎぐげごさしすせそざじずぜぞたちつてと"
      "だぢづでどっなにぬねのはひふへほばびぶべぼぱぴぷぺぽまみむめもやゆよゃ"
      "ゅょらりるれろわゎをんゐゑゔ");
  EXPECT_EQ(ToHiragana("ワタシノナマエハナカノデスウマーヨロシュウ"),
            "わたしのなまえはなかのですうまーよろしゅう");
  EXPECT_EQ(ToHiragana("グーグル工藤ヨロシクabc"), "ぐーぐる工藤よろしくabc");

  EXPECT_EQ(ToHiragana("ヵヶ"), "ゕゖ");
  EXPECT_EQ(ToHiragana("ヽ"), "ゝ");
}

TEST(JapaneseUtilTest, ToKatakana) {
  EXPECT_EQ(ToKatakana(""), "");
  EXPECT_EQ(ToKatakana("あいう"), "アイウ");
  EXPECT_EQ(ToKatakana("ぐーぐる"), "グーグル");
  EXPECT_EQ(ToKatakana("あいうえお"), "アイウエオ");
  EXPECT_EQ(ToKatakana("abcあいうde"), "abcアイウde");
  EXPECT_EQ(ToKatakana("ゔぁいおりん"), "ヴァイオリン");

  // ToHiragana doesn't remove the middle dot.
  EXPECT_EQ(ToKatakana("あい・うえお"), "アイ・ウエオ");

  EXPECT_EQ(
      ToKatakana("あいうえおぁぃぅぇぉかきくけこがぎぐげごさしすせそざじずぜぞ"
                 "たちつてとだぢづでどっなにぬねのはひふへほばびぶべぼぱぴぷぺ"
                 "ぽまみむめ"
                 "もやゆよゃ"
                 "ゅょらりるれろわゎをんゔ"),
      "アイウエオァィゥェォカキクケコガギグゲゴサシスセソザジズゼゾタチツテト"
      "ダヂヅデドッナニヌネノハヒフヘホバビブベボパピプペポマミムメモヤユヨャ"
      "ュョラリルレロワヮヲンヴ");
  EXPECT_EQ(ToKatakana("わたしのなまえはなかのですうまーよろしゅう"),
            "ワタシノナマエハナカノデスウマーヨロシュウ");
  EXPECT_EQ(ToKatakana("グーグル工藤よろしくabc"), "グーグル工藤ヨロシクabc");

  EXPECT_EQ(ToKatakana("ゕゖ"), "ヵヶ");
  EXPECT_EQ(ToKatakana("ゝ"), "ヽ");
}

TEST(JapaneseUtilTest, IsValidPron) {
  EXPECT_TRUE(IsValidPron("ほげ"));
  EXPECT_TRUE(IsValidPron("ゔぁいおりん"));
  EXPECT_TRUE(IsValidPron("ぐーぐる"));
  EXPECT_TRUE(IsValidPron("ふぁみれす"));
  EXPECT_TRUE(IsValidPron("っ"));
  EXPECT_TRUE(IsValidPron("って"));

  EXPECT_FALSE(IsValidPron("ぐーぐる・あーす"));
  EXPECT_FALSE(IsValidPron("ホゲ"));
  EXPECT_FALSE(IsValidPron("東京すごい"));
  EXPECT_FALSE(IsValidPron(""));
  EXPECT_FALSE(IsValidPron("ーよ"));
  EXPECT_FALSE(IsValidPron("ゅと"));
  EXPECT_FALSE(IsValidPron("ゝ"));
  EXPECT_FALSE(IsValidPron("ぺゝ"));
  EXPECT_FALSE(IsValidPron("だゖ"));
  EXPECT_FALSE(IsValidPron("とゖ"));
}

TEST(JapaneseUtilTest, ValidatePron) {
  EXPECT_THAT(ValidatePron("ホゲ"),
              StatusIs(Eq(absl::StatusCode::kInvalidArgument),
                       Eq("expected Hiragana, got Katakana ホ")));
  EXPECT_THAT(ValidatePron("ゅと"),
              StatusIs(Eq(absl::StatusCode::kInvalidArgument),
                       Eq("cannot start with ゅ")));
  EXPECT_THAT(
      ValidatePron("ーゲ"),
      StatusIs(Eq(absl::StatusCode::kInvalidArgument),
               Eq("cannot start with ー; expected Hiragana, got Katakana ゲ")));
}

TEST(JapaneseUtilTest, IsSpecialSound) {
  EXPECT_TRUE(IsSpecialSound("かった"));
  EXPECT_FALSE(IsSpecialSound("かた"));
  EXPECT_TRUE(IsSpecialSound("きょーと"));
  EXPECT_TRUE(IsSpecialSound("きょーと"));
  EXPECT_TRUE(IsSpecialSound("きーと"));
  EXPECT_FALSE(IsSpecialSound("きやうと"));
}

TEST(JapaneseUtilTest, IsNumber) {
  EXPECT_TRUE(IsNumber("123"));
  EXPECT_TRUE(IsNumber("000"));
  EXPECT_TRUE(IsNumber("4141"));
  EXPECT_TRUE(IsNumber("百二十三"));
  EXPECT_TRUE(IsNumber("4141"));
  EXPECT_FALSE(IsNumber("日本"));
  EXPECT_FALSE(IsNumber("123円"));
}

TEST(JapaneseUtilTest, IsDecimal) {
  EXPECT_TRUE(IsDecimal("10000.00"));
  EXPECT_TRUE(IsDecimal("3.5"));
  EXPECT_TRUE(IsDecimal("000"));
  EXPECT_TRUE(IsDecimal("4141"));
  EXPECT_FALSE(IsDecimal("日本"));
  EXPECT_FALSE(IsDecimal("1."));
  EXPECT_FALSE(IsDecimal("."));
}

TEST(JapaneseUtilTest, StartsWithGeminatableHiragana) {
  EXPECT_TRUE(StartsWithGeminatableHiragana("か"));
  EXPECT_TRUE(StartsWithGeminatableHiragana("ぽ"));
  EXPECT_FALSE(StartsWithGeminatableHiragana("い"));
}

TEST(JapaneseUtilTest, DefaultForeignWordAccentTypeTest) {
  const auto accent_type = [](absl::string_view katakana) {
    return DefaultForeignWordAccentType(ToHiragana(katakana));
  };
  EXPECT_EQ(accent_type("バラクオバマ"), 4);
  EXPECT_EQ(accent_type("クリントン"), 2);
  EXPECT_EQ(accent_type("トラベロッジ"), 4);
  EXPECT_EQ(accent_type("ヤニス"), 1);
  EXPECT_EQ(accent_type("チャビ"), 1);
  EXPECT_EQ(accent_type("アレックス"), 2);
  EXPECT_EQ(accent_type("イアン"), 1);
  EXPECT_EQ(accent_type("アンソニー"), 1);
  EXPECT_EQ(accent_type("ブッシュ"), 1);
  EXPECT_EQ(accent_type("レーガン"), 1);
  EXPECT_EQ(accent_type("フェイスブック"), 4);
  EXPECT_EQ(accent_type("ツイッター"), 2);
  EXPECT_EQ(accent_type("ブリタニア"), 3);
  EXPECT_EQ(accent_type("オイルショック"), 4);
  EXPECT_EQ(accent_type("サイモン"), 1);
  EXPECT_EQ(accent_type("キング"), 1);
  EXPECT_EQ(accent_type("ブランテーション"), 4);
  EXPECT_EQ(accent_type("ペヨンジュン"), 2);
  EXPECT_EQ(accent_type("イミョンバク"), 2);
  EXPECT_EQ(accent_type("パククンヘ"), 3);
  EXPECT_EQ(accent_type("カルシウム"), 3);
  EXPECT_EQ(accent_type("ブリタ"), 1);
  EXPECT_EQ(accent_type("スティーブ"), 2);
  EXPECT_EQ(accent_type("ジョブス"), 1);
  EXPECT_EQ(accent_type("ポテンシャル"), 2);
  EXPECT_EQ(accent_type("ブルームバーグ"), 5);
  EXPECT_EQ(accent_type("ハルクホーガン"), 4);
  EXPECT_EQ(accent_type("コンピューター"), 3);
  EXPECT_EQ(accent_type("カイザー"), 1);
  EXPECT_EQ(accent_type("ダンパー"), 1);
  EXPECT_EQ(accent_type("ハンバーガー"), 3);
  EXPECT_EQ(accent_type("ヒースロー"), 1);
  EXPECT_EQ(accent_type("キャメロン"), 1);
  EXPECT_EQ(accent_type("ビルゲイツ"), 3);
  EXPECT_EQ(accent_type("ラリーペイジ"), 4);
  EXPECT_EQ(accent_type("アブストラクト"), 5);
  EXPECT_EQ(accent_type("エイドリアン"), 3);
  EXPECT_EQ(accent_type("ピアーズブロスナン"), 6);
  EXPECT_EQ(accent_type("アイカーン"), 3);
  EXPECT_EQ(accent_type("ミストバーン"), 4);
  EXPECT_EQ(accent_type("イチバーン"), 3);
  EXPECT_EQ(accent_type("キャンペーン"), 3);
  EXPECT_EQ(accent_type("ジョースター"), 1);
  EXPECT_EQ(accent_type("ポルナレフ"), 3);
  EXPECT_EQ(accent_type("ディオ"), 1);
  EXPECT_EQ(accent_type("ツェペリ"), 1);
  EXPECT_EQ(accent_type("ギアッチョ"), 2);
  EXPECT_EQ(accent_type("チョコラータ"), 3);
  EXPECT_EQ(accent_type("エリザベス"), 3);
  EXPECT_EQ(accent_type("スペンサー"), 2);
  EXPECT_EQ(accent_type("ダン"), 1);
  EXPECT_EQ(accent_type("グーーーーーグル"), 1);
  EXPECT_EQ(accent_type("ンーーグル"), 1);
  EXPECT_EQ(accent_type("カンーガル"), 1);
  EXPECT_EQ(accent_type("キャッッッ"), 1);
  EXPECT_EQ(accent_type("パーペーポーンッ"), 5);
  EXPECT_EQ(accent_type("ンッーバ"), 1);
  EXPECT_EQ(accent_type("ンーーンーーッー"), 1);
  EXPECT_EQ(accent_type("ッッ"), 1);
  EXPECT_EQ(accent_type("ボボボーボボーボボ"), 6);
  EXPECT_EQ(accent_type("リスティング"), 0);
  EXPECT_EQ(accent_type("キャスティング"), 0);
  EXPECT_EQ(accent_type("リーディング"), 0);
  EXPECT_EQ(accent_type("ヒーリング"), 0);
  EXPECT_EQ(accent_type("ミーティング"), 0);
  EXPECT_EQ(accent_type("ランニング"), 0);
  EXPECT_EQ(accent_type("スローイング"), 0);
  // TODO Find/implement better rule to handle the following cases
  // EXPECT_EQ(accent_type("リチャード"), 1);
  // EXPECT_EQ(accent_type("インテリジェンス"), 3);
  // EXPECT_EQ(accent_type("アイデア"), 1);
  // EXPECT_EQ(accent_type("カジュアル"), 1);
  // EXPECT_EQ(accent_type("ビジネス"), 1);
  // EXPECT_EQ(accent_type("ボクシング"), 0);
  // EXPECT_EQ(accent_type("サイクリング"), 0);
}

TEST(KanaToHiraganaReadingTest, KatakanaPhoneticExtension) {
  EXPECT_EQ(KanaToHiraganaReading("クヌカㇻ"), "くぬから");
  EXPECT_EQ(KanaToHiraganaReading("ト゚"), "とぅ");
}

}  // namespace mecari::japanese_util
