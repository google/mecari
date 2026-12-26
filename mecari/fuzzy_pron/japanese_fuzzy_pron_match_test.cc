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

#include "mecari/fuzzy_pron/japanese_fuzzy_pron_match.h"

#include "absl/status/status_matchers.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"

namespace mecari {
namespace {

using ::testing::ElementsAre;
using ::testing::Pair;

TEST(FuzzyPronMatchTest, Basic) {
  EXPECT_EQ(FuzzyPronMatch("", ""), 0);
  EXPECT_EQ(FuzzyPronMatch("あ", ""), 0);
  EXPECT_EQ(FuzzyPronMatch("あ", "い"), 0);
  EXPECT_GT(FuzzyPronMatch("あー", "ああ"), 0);
  EXPECT_GT(FuzzyPronMatch("ああ", "あー"), 0);
  EXPECT_GT(FuzzyPronMatch("ぢづゐゑを", "じずいえお"), 0);
  EXPECT_GT(FuzzyPronMatch("じずいえお", "ぢづゐゑを"), 0);
  EXPECT_GT(FuzzyPronMatch("おじさん", "をじさん"), 0);
  EXPECT_GT(FuzzyPronMatch("かーさん", "かあさん"), 0);
  EXPECT_GT(FuzzyPronMatch("かあさん", "かーさん"), 0);
  EXPECT_GT(FuzzyPronMatch("くうき", "くーき"), 0);
  EXPECT_GT(FuzzyPronMatch("くーき", "くうき"), 0);
  EXPECT_GT(FuzzyPronMatch("いいとし", "いーとし"), 0);
  EXPECT_GT(FuzzyPronMatch("いーとし", "いいとし"), 0);
  EXPECT_GT(FuzzyPronMatch("けいたい", "けーたい"), 0);
  EXPECT_GT(FuzzyPronMatch("けーたい", "けいたい"), 0);
  EXPECT_GT(FuzzyPronMatch("けえたい", "けーたい"), 0);
  EXPECT_EQ(FuzzyPronMatch("けえたい", "けーたー"), 0);
  EXPECT_EQ(FuzzyPronMatch("けあたい", "けーたい"), 0);
  EXPECT_EQ(FuzzyPronMatch("けうたい", "けーたい"), 0);
  EXPECT_GT(FuzzyPronMatch("ぷれいぼーる", "ぷれーぼうる"), 0);
  EXPECT_EQ(FuzzyPronMatch("きょうと", "きょえと"), 0);
  EXPECT_GT(FuzzyPronMatch("きょうと", "きょーと"), 0);
  EXPECT_GT(FuzzyPronMatch("きょうと", "きょうと"), 0);
  EXPECT_GT(FuzzyPronMatch("おんせいごうせい", "おんせーごーせー"), 0);
  EXPECT_GT(FuzzyPronMatch("おんせいごうせい", "おんせいごーせー"), 0);
  EXPECT_GT(FuzzyPronMatch("しゃあ", "しゃー"), 0);
}

TEST(FuzzyPronMatchTest, Bu) {
  EXPECT_GT(FuzzyPronMatch("あばい", "あゔぁい"), 0);
  EXPECT_GT(FuzzyPronMatch("あびい", "あゔぃい"), 0);
  EXPECT_GT(FuzzyPronMatch("あぶい", "あゔい"), 0);
  EXPECT_GT(FuzzyPronMatch("あべい", "あゔぇい"), 0);
  EXPECT_GT(FuzzyPronMatch("あぼい", "あゔぉい"), 0);
  EXPECT_GT(FuzzyPronMatch("あゔぁい", "あばい"), 0);
  EXPECT_GT(FuzzyPronMatch("あゔぃい", "あびい"), 0);
  EXPECT_GT(FuzzyPronMatch("あゔい", "あぶい"), 0);
  EXPECT_GT(FuzzyPronMatch("あゔぇい", "あべい"), 0);
  EXPECT_GT(FuzzyPronMatch("あゔぉい", "あぼい"), 0);

  EXPECT_GT(FuzzyPronMatch("ばい", "ゔぁい"), 0);
  EXPECT_GT(FuzzyPronMatch("びい", "ゔぃい"), 0);
  EXPECT_GT(FuzzyPronMatch("ぶい", "ゔい"), 0);
  EXPECT_GT(FuzzyPronMatch("べい", "ゔぇい"), 0);
  EXPECT_GT(FuzzyPronMatch("ぼい", "ゔぉい"), 0);
  EXPECT_GT(FuzzyPronMatch("ゔぁい", "ばい"), 0);
  EXPECT_GT(FuzzyPronMatch("ゔぃい", "びい"), 0);
  EXPECT_GT(FuzzyPronMatch("ゔい", "ぶい"), 0);
  EXPECT_GT(FuzzyPronMatch("ゔぇい", "べい"), 0);
  EXPECT_GT(FuzzyPronMatch("ゔぉい", "ぼい"), 0);

  EXPECT_GT(FuzzyPronMatch("ば", "ゔぁ"), 0);
  EXPECT_GT(FuzzyPronMatch("び", "ゔぃ"), 0);
  EXPECT_GT(FuzzyPronMatch("ぶ", "ゔ"), 0);
  EXPECT_GT(FuzzyPronMatch("べ", "ゔぇ"), 0);
  EXPECT_GT(FuzzyPronMatch("ぼ", "ゔぉ"), 0);
  EXPECT_GT(FuzzyPronMatch("ゔぁ", "ば"), 0);
  EXPECT_GT(FuzzyPronMatch("ゔぃ", "び"), 0);
  EXPECT_GT(FuzzyPronMatch("ゔ", "ぶ"), 0);
  EXPECT_GT(FuzzyPronMatch("ゔぇ", "べ"), 0);
  EXPECT_GT(FuzzyPronMatch("ゔぉ", "ぼ"), 0);
}

TEST(FuzzyPronMatchTest, MultipleFuzzies) {
  EXPECT_GT(FuzzyPronMatch("ばいおりん", "ゔぁいおりん"), 0);
  EXPECT_GT(FuzzyPronMatch("ゔぁいおりん", "ばいおりん"), 0);
  EXPECT_GT(FuzzyPronMatch("べーとーべん", "ゔぇいとうゔぇん"), 0);
  EXPECT_GT(FuzzyPronMatch("ゔぇいとうゔぇん", "べーとーべん"), 0);
  EXPECT_GT(FuzzyPronMatch("えばんげりをん", "ゑゔぁんげりをん"), 0);
  EXPECT_GT(FuzzyPronMatch("ゑゔぁんげりをん", "えばんげりをん"), 0);
  EXPECT_GT(
      FuzzyPronMatch("しんせーきゑゔぁんげりをん", "しんせいきえばんげりをん"),
      0);
}

TEST(FuzzyPronMatchTest, HistoricalOrthography) {
  // https://en.wikipedia.org/wiki/Historical_kana_orthography
  EXPECT_GT(FuzzyPronMatch("けふ", "きょう"), 0);
  EXPECT_GT(FuzzyPronMatch("かは", "かわ"), 0);
  EXPECT_GT(FuzzyPronMatch("こゑ", "こえ"), 0);
  EXPECT_GT(FuzzyPronMatch("みづ", "みず"), 0);
  EXPECT_GT(FuzzyPronMatch("わう", "わふ"), 0);
  EXPECT_GT(FuzzyPronMatch("てふ", "ちょう"), 0);
  EXPECT_GT(FuzzyPronMatch("ゐる", "いる"), 0);
  EXPECT_GT(FuzzyPronMatch("あはれ", "あわれ"), 0);
  EXPECT_GT(FuzzyPronMatch("かへる", "かえる"), 0);
  EXPECT_GT(FuzzyPronMatch("くわし", "かし"), 0);
  EXPECT_GT(FuzzyPronMatch("とうきゃう", "とうきやう"), 0);
  EXPECT_GT(FuzzyPronMatch("とーきょー", "とうきやう"), 0);
  EXPECT_GT(FuzzyPronMatch("おちやのみづ", "おちゃのみず"), 0);
  EXPECT_GT(FuzzyPronMatch("せう", "しょう"), 0);
  EXPECT_GT(FuzzyPronMatch("くわをりをたのしませふ", "かおりをたのしましょう"),
            0);
  EXPECT_GT(FuzzyPronMatch("あまんじよー", "あまんじよふ"), 0);
  EXPECT_GT(FuzzyPronMatch("あまんじよー", "あまんぢよふ"), 0);
  EXPECT_GT(FuzzyPronMatch("よっぱろふ", "よっぱろー"), 0);
  EXPECT_GT(FuzzyPronMatch("わびよふ", "わびよー"), 0);
  EXPECT_GT(FuzzyPronMatch("わびよー", "わびよふ"), 0);

  // This is true for historical kana orthography but matching つ to っ is
  // dangerous in general.
  EXPECT_EQ(FuzzyPronMatch("かつた", "かった"), 0);

  EXPECT_GT(FuzzyPronMatch("ぐゎんたん", "がんたん"), 0);
  EXPECT_GT(FuzzyPronMatch("いふげん", "ゆうげん"), 0);
  EXPECT_GT(FuzzyPronMatch("せうと", "しょうと"), 0);
  EXPECT_GT(FuzzyPronMatch("せうと", "しょーと"), 0);
  EXPECT_GT(FuzzyPronMatch("まうす", "もーす"), 0);
  EXPECT_GT(FuzzyPronMatch("たがひに", "たがいに"), 0);
  EXPECT_GT(FuzzyPronMatch("かやう", "かよー"), 0);
  EXPECT_GT(FuzzyPronMatch("いひける", "いーける"), 0);
  EXPECT_GT(FuzzyPronMatch("あらん", "あらむ"), 0);
  EXPECT_GT(FuzzyPronMatch("いふやうなる", "いうようなる"), 0);
  EXPECT_GT(FuzzyPronMatch("すくなふ", "すくのー"), 0);
  EXPECT_GT(FuzzyPronMatch("あふぎ", "おーぎ"), 0);
}

TEST(FuzzyPronMatchTest, Regression) {
  EXPECT_GT(FuzzyPronMatch("えくせんれんとゔぃら", "えくせんれんとびら"), 0);
  EXPECT_GT(FuzzyPronMatch("えくれーるゔぃら", "えくれーるびら"), 0);
  EXPECT_GT(FuzzyPronMatch("じぇいしーおー", "じぇーしーおー"), 0);

  EXPECT_GT(FuzzyPronMatch("うぁん", "わん"), 0);

  EXPECT_GT(FuzzyPronMatch("いう", "ゆう"), 0);
  EXPECT_GT(FuzzyPronMatch("いう", "ゆー"), 0);
  EXPECT_EQ(FuzzyPronMatch("いう", "ゆ"), 0);
  EXPECT_EQ(FuzzyPronMatch("い", "ゆう"), 0);

  EXPECT_GT(FuzzyPronMatch("あぐぅ", "あぐー"), 0);

  EXPECT_GT(FuzzyPronMatch("あしょろ", "あしょろ"),
            FuzzyPronMatch("あしょろ", "あしよろ"));

  EXPECT_GT(FuzzyPronMatch("おおおって", "おおーって"), 0);
  EXPECT_GT(FuzzyPronMatch("たよっていいの", "たよっていーの"), 0);
  EXPECT_GT(FuzzyPronMatch("りみふうだい", "りみふーだい"), 0);
  EXPECT_GT(FuzzyPronMatch("せーかくにゆうと", "せーかくにゆーと"), 0);
  EXPECT_GT(FuzzyPronMatch("じんるいわはんえいえの", "じんるいわはんえーえの"),
            0);
  EXPECT_GT(
      FuzzyPronMatch("りんおかいしてえいぽすの", "りんおかいしてえーぽすの"),
      0);
  EXPECT_GT(FuzzyPronMatch("えふしーげーにんのおうんごーる",
                           "えふしーげーにんのおーんごーる"),
            0);
  EXPECT_GT(FuzzyPronMatch("がるでろーべれいびょーにてえいえんの",
                           "がるでろーべれーびょーにてえーえんの"),
            0);
  EXPECT_GT(FuzzyPronMatch("きもちいいです", "きもちいーです"), 0);

  // グアバ: https://ja.wikipedia.org/wiki/%E3%82%B0%E3%82%A2%E3%83%90
  EXPECT_GT(FuzzyPronMatch("ぐぁば", "ぐあば"), 0);
}

TEST(FuzzyPronMatchTest, CrossBoundaryAmbiguityBacktracking) {
  // を+おお / を+おう vs お+おー (greedily matching をお vs おお strands お/う
  // vs ー).
  EXPECT_GT(FuzzyPronMatch("ほんきょをおおさかに", "ほんきょおおーさかに"), 0);
  EXPECT_GT(FuzzyPronMatch("ほんきょおおーさかに", "ほんきょをおおさかに"), 0);
  EXPECT_GT(FuzzyPronMatch("ざっしをおうだんして", "ざっしおおーだんして"), 0);
  EXPECT_GT(FuzzyPronMatch("ざっしおおーだんして", "ざっしをおうだんして"), 0);

  // を+ふう vs お+ふー (greedily matching をふ vs おふ strands う vs ー).
  EXPECT_GT(FuzzyPronMatch("きおくをふうか", "きおくおふーか"), 0);
  EXPECT_GT(FuzzyPronMatch("きおくおふーか", "きおくをふうか"), 0);
  EXPECT_GT(FuzzyPronMatch("うごきをふうじた", "うごきおふーじた"), 0);

  // Other overlapping multi-char/single-char rule boundaries.
  EXPECT_GT(FuzzyPronMatch("をうう", "おうー"), 0);
  EXPECT_GT(FuzzyPronMatch("はうう", "わうー"), 0);
  EXPECT_GT(FuzzyPronMatch("ばああ", "ゔぁあー"), 0);
  EXPECT_GT(FuzzyPronMatch("ゔぁあー", "ばああ"), 0);
  EXPECT_GT(FuzzyPronMatch("きゅうう", "きゆうー"), 0);

  // Prefix matching and byte-level alignments through the DP fallback.
  int consumed = 0;
  MatchedAlignments alignments;
  EXPECT_GT(
      FuzzyPronStartsWith("をおおさかふ", "おおーさか", &consumed, &alignments),
      0);
  EXPECT_EQ(consumed, 15);
  EXPECT_THAT(alignments, ElementsAre(Pair(0, 0), Pair(3, 3), Pair(9, 9),
                                      Pair(12, 12), Pair(15, 15)));

  alignments.clear();
  EXPECT_GT(FuzzyPronMatch("をふうか", "おふーか", &alignments), 0);
  EXPECT_THAT(alignments,
              ElementsAre(Pair(0, 0), Pair(3, 3), Pair(9, 9), Pair(12, 12)));

  // Non-matches with overlapping prefixes must still return 0.
  EXPECT_EQ(FuzzyPronMatch("をおいさか", "おおーさか"), 0);
  EXPECT_EQ(FuzzyPronMatch("をふいか", "おふーか"), 0);
}

TEST(FuzzyPronMatchTest, ConsumedSize) {
  int consumed = 0;
  EXPECT_GT(FuzzyPronStartsWith("きょーとだいがく", "きょうと", &consumed), 0);
  EXPECT_EQ(12, consumed);

  EXPECT_GT(FuzzyPronStartsWith("きょーとだいがく", "きょう", &consumed), 0);
  EXPECT_EQ(9, consumed);

  EXPECT_EQ(FuzzyPronStartsWith("きょーとだいがく", "", &consumed), 0);

  EXPECT_GE(FuzzyPronStartsWith("ゔぇーかーましゅう", "べいかー", &consumed),
            0);
  EXPECT_EQ(15, consumed);

  EXPECT_EQ(FuzzyPronStartsWith("せた", "せたがや", &consumed), 0);
  EXPECT_GE(FuzzyPronStartsWith("せたがや", "せた", &consumed), 0);
  EXPECT_EQ(6, consumed);
}

TEST(FuzzyPronMatchTest, Alignment) {
  int consumed;
  {
    MatchedAlignments alignments;
    EXPECT_GT(
        FuzzyPronStartsWith("けゔぃんさん", "けびん", &consumed, &alignments),
        0);
    EXPECT_THAT(alignments,
                ElementsAre(Pair(0, 0), Pair(3, 3), Pair(9, 6), Pair(12, 9)));
  }
  {
    MatchedAlignments alignments;
    EXPECT_GT(FuzzyPronStartsWith("ぐぁば", "ぐあば", &consumed, &alignments),
              0);
    EXPECT_THAT(alignments, ElementsAre(Pair(0, 0), Pair(6, 6), Pair(9, 9)));
  }
  {
    MatchedAlignments alignments;
    EXPECT_GT(FuzzyPronStartsWith("まー", "まぁ", &consumed, &alignments), 0);
    EXPECT_THAT(alignments, ElementsAre(Pair(0, 0), Pair(6, 6)));
  }
  {
    MatchedAlignments alignments;
    EXPECT_GT(FuzzyPronStartsWith("まぁ", "まー", &consumed, &alignments), 0);
    EXPECT_THAT(alignments, ElementsAre(Pair(0, 0), Pair(6, 6)));
  }
  {
    MatchedAlignments alignments;
    EXPECT_GT(
        FuzzyPronStartsWith("きぉぅば", "きぉうば", &consumed, &alignments), 0);
    EXPECT_THAT(alignments,
                ElementsAre(Pair(0, 0), Pair(3, 3), Pair(9, 9), Pair(12, 12)));
  }
  {
    MatchedAlignments alignments;
    EXPECT_GT(
        FuzzyPronStartsWith("けゔぃけび", "けびけゔぃ", &consumed, &alignments),
        0);
    EXPECT_THAT(alignments, ElementsAre(Pair(0, 0), Pair(3, 3), Pair(9, 6),
                                        Pair(12, 9), Pair(15, 15)));
  }
  {
    MatchedAlignments alignments;
    EXPECT_GT(
        FuzzyPronStartsWith("さーびす", "さーゔぃす", &consumed, &alignments),
        0);
    EXPECT_THAT(alignments, ElementsAre(Pair(0, 0), Pair(3, 3), Pair(6, 6),
                                        Pair(9, 12), Pair(12, 15)));
  }
  {
    MatchedAlignments alignments;
    EXPECT_GT(FuzzyPronStartsWith("ずらたんいぶらひもびっち",
                                  "ずらたんいぶらひもゔぃっち", &consumed,
                                  &alignments),
              0);
    EXPECT_THAT(alignments,
                ElementsAre(Pair(0, 0), Pair(3, 3), Pair(6, 6), Pair(9, 9),
                            Pair(12, 12), Pair(15, 15), Pair(18, 18),
                            Pair(21, 21), Pair(24, 24), Pair(27, 27),
                            Pair(30, 33), Pair(33, 36), Pair(36, 39)));
  }
}

}  // namespace
}  // namespace mecari
