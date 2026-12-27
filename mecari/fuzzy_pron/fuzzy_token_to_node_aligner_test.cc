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

#include "mecari/fuzzy_pron/fuzzy_token_to_node_aligner.h"

#include <cstddef>
#include <type_traits>
#include <utility>
#include <vector>

#include "absl/status/status_matchers.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "mecari/corpus.pb.h"
#include "mecari/japanese_node_debug.h"
#include "mecari/japanese_node_mecari.h"
#include "mecari/japanese_node_mecari_pron_only.h"
#include "mecari/mecab_mozc/japanese_node_mecab.h"
#include "mecari/pitch_accent/accent_label.h"
#include "mecari/testing/parse_text_proto.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"
#include "subako_nlp/mallocator/mallocator.h"

namespace mecari {
namespace {

using ::mecari::ParseTextProtoOrDie;
using ::mecari::fuzzy_token_to_node_aligner_internal::GetMoraAlignment;
using ::mecari::fuzzy_token_to_node_aligner_internal::GetTokenNodeMoraAlignment;
using ::testing::ElementsAre;
using ::testing::Pair;

TEST(GetMoraAlignmentTest, FuzzyTest) {
  EXPECT_THAT(
      GetMoraAlignment({"ゆ", "ー", "な", "ら"}, {"い", "う", "な", "ら"},
                       {{0, 0}, {6, 6}, {12, 12}}),
      ElementsAre(Pair(ElementsAre("ゆ"), ElementsAre("い")),
                  Pair(ElementsAre("ー"), ElementsAre("う")),
                  Pair(ElementsAre("な"), ElementsAre("な")),
                  Pair(ElementsAre("ら"), ElementsAre("ら"))));
}

TEST(GetMoraAlignmentTest, FuzzyShorterTest) {
  EXPECT_THAT(GetMoraAlignment({"け", "び", "ん"}, {"け", "ゔぃ", "ん"},
                               {{0, 0}, {3, 3}, {6, 9}, {9, 12}}),
              ElementsAre(Pair(ElementsAre("け"), ElementsAre("け")),
                          Pair(ElementsAre("び"), ElementsAre("ゔぃ")),
                          Pair(ElementsAre("ん"), ElementsAre("ん"))));
}

TEST(GetMoraAlignmentTest, FuzzyLongerTest) {
  EXPECT_THAT(GetMoraAlignment({"け", "ゔぃ", "ん"}, {"け", "び", "ん"},
                               {{0, 0}, {3, 3}, {9, 6}, {12, 9}}),
              ElementsAre(Pair(ElementsAre("け"), ElementsAre("け")),
                          Pair(ElementsAre("ゔぃ"), ElementsAre("び")),
                          Pair(ElementsAre("ん"), ElementsAre("ん"))));
}

TEST(GetMoraAlignmentTest, FuzzyMixedTest) {
  EXPECT_THAT(
      GetMoraAlignment({"け", "ゔぃ", "け", "び"}, {"け", "び", "け", "ゔぃ"},
                       {{0, 0}, {3, 3}, {9, 6}, {12, 9}, {15, 15}}),
      ElementsAre(Pair(ElementsAre("け"), ElementsAre("け")),
                  Pair(ElementsAre("ゔぃ"), ElementsAre("び")),
                  Pair(ElementsAre("け"), ElementsAre("け")),
                  Pair(ElementsAre("び"), ElementsAre("ゔぃ"))));
}

TEST(GetMoraAlignmentTest, FuzzyAlignmentWithinMoraBoundaryTest) {
  EXPECT_THAT(GetMoraAlignment({"きぉ", "ぅ", "ば"}, {"きぉ", "う", "ば"},
                               {{0, 0}, {3, 3}, {9, 9}, {12, 12}}),
              ElementsAre(Pair(ElementsAre("きぉ"), ElementsAre("きぉ")),
                          Pair(ElementsAre("ぅ"), ElementsAre("う")),
                          Pair(ElementsAre("ば"), ElementsAre("ば"))));
}

TEST(GetMoraAlignmentTest, FuzzyFewerMorasTest) {
  EXPECT_THAT(GetMoraAlignment({"ぐぁ", "ば"}, {"ぐ", "あ", "ば"},
                               {{0, 0}, {3, 3}, {9, 9}}),
              ElementsAre(Pair(ElementsAre("ぐぁ"), ElementsAre("ぐ", "あ")),
                          Pair(ElementsAre("ば"), ElementsAre("ば"))));
}

TEST(GetMoraAlignmentTest, FuzzyMoreMorasTest) {
  EXPECT_THAT(GetMoraAlignment({"ぐ", "あ", "ば"}, {"ぐぁ", "ば"},
                               {{0, 0}, {3, 3}, {9, 9}}),
              ElementsAre(Pair(ElementsAre("ぐ", "あ"), ElementsAre("ぐぁ")),
                          Pair(ElementsAre("ば"), ElementsAre("ば"))));
}

TEST(GetMoraAlignmentTest, SmallToLong) {
  EXPECT_THAT(GetMoraAlignment({"まぁ"}, {"ま", "ー"}, {{0, 0}, {6, 6}}),
              ElementsAre(Pair(ElementsAre("まぁ"), ElementsAre("ま", "ー"))));
}

TEST(GetMoraAlignmentTest, LongToSmall) {
  EXPECT_THAT(GetMoraAlignment({"ま", "ー"}, {"まぁ"}, {{0, 0}, {6, 6}}),
              ElementsAre(Pair(ElementsAre("ま", "ー"), ElementsAre("まぁ"))));
}

TEST(GetMoraAlignmentTest, FuzzyMixedMorasTest) {
  EXPECT_THAT(
      GetMoraAlignment({"ぐぁ", "ば", "ぐ", "あ", "ば"},
                       {"ぐ", "あ", "ば", "ぐぁ", "ば"},
                       {{0, 0}, {6, 6}, {9, 9}, {12, 12}, {15, 15}, {18, 18}}),
      ElementsAre(Pair(ElementsAre("ぐぁ"), ElementsAre("ぐ", "あ")),
                  Pair(ElementsAre("ば"), ElementsAre("ば")),
                  Pair(ElementsAre("ぐ", "あ"), ElementsAre("ぐぁ")),
                  Pair(ElementsAre("ば"), ElementsAre("ば"))));
}

template <typename NodeT>
class GetTokenNodeMoraAlignmentTest : public ::testing::Test {};

TYPED_TEST_SUITE_P(GetTokenNodeMoraAlignmentTest);

TYPED_TEST_P(GetTokenNodeMoraAlignmentTest, Basic) {
  using Node = TypeParam;

  Token token = ParseTextProtoOrDie(R"pb(
    surface: "123"
    pron_parts {
      pron: "いち"
      accent { begin_group: true type: 1 }
    }
    pron_parts {
      pron: "にー"
      accent { begin_group: true type: 0 }
    }
    pron_parts {
      pron: "さん"
      accent { begin_group: true type: 0 }
    }
  )pb");
  Node node("123");
  node.set_prons({{"いち"}, {"にー"}, {"さん"}});
  const std::vector<std::pair<std::size_t, std::size_t>> alignments = {
      {0, 0}, {18, 18}};
  EXPECT_THAT(GetTokenNodeMoraAlignment(token, node, alignments, 0, 0),
              ElementsAre(Pair(ElementsAre("い"), ElementsAre("い")),
                          Pair(ElementsAre("ち"), ElementsAre("ち")),
                          Pair(ElementsAre("に"), ElementsAre("に")),
                          Pair(ElementsAre("ー"), ElementsAre("ー")),
                          Pair(ElementsAre("さ"), ElementsAre("さ")),
                          Pair(ElementsAre("ん"), ElementsAre("ん"))));
}

REGISTER_TYPED_TEST_SUITE_P(GetTokenNodeMoraAlignmentTest, Basic);
INSTANTIATE_TYPED_TEST_SUITE_P(MecabNode, GetTokenNodeMoraAlignmentTest,
                               JapaneseNodeMecab);
INSTANTIATE_TYPED_TEST_SUITE_P(MecariNode, GetTokenNodeMoraAlignmentTest,
                               JapaneseNodeMecari);

template <typename NodeT>
class FuzzyTokenToNodeAlignerTest : public ::testing::Test {
 public:
  FuzzyTokenToNodeAligner MakeAligner(const Token& token) {
    if constexpr (std::is_same_v<NodeT, JapaneseNodeMecari>) {
      return FuzzyTokenToNodeAligner(&accent_label_allocator_, token);
    } else {
      return FuzzyTokenToNodeAligner(&other_allocator_, token);
    }
  }

 private:
  ::subako_nlp::mallocator::AllocT<AccentLabel, 16> accent_label_allocator_;
  ::subako_nlp::mallocator::AllocT<char, 1> other_allocator_;
};

TYPED_TEST_SUITE_P(FuzzyTokenToNodeAlignerTest);

TYPED_TEST_P(FuzzyTokenToNodeAlignerTest, Basic) {
  using Node = TypeParam;

  Token token = ParseTextProtoOrDie(R"pb(
    surface: "123"
    pron_parts {
      pron: "いち"
      accent { begin_group: true type: 1 }
    }
    pron_parts {
      pron: "にー"
      accent { begin_group: true type: 0 }
    }
    pron_parts {
      pron: "さん"
      accent { begin_group: true type: 0 }
    }
  )pb");

  auto aligner = this->MakeAligner(token);
  Node node("123");
  const std::vector<std::pair<std::size_t, std::size_t>> alignments = {
      {0, 0}, {18, 18}};
  {
    node.set_prons({{"いち"}, {"にー"}, {"さん"}});
    EXPECT_TRUE(aligner.PopulateMatchedAccent(0, 0, alignments, &node));
    EXPECT_EQ(NodeOracleAccentsDebugString(node), "^い!ち ^にー ^さん");
  }
  {
    node.set_prons({{"い"}, {"ち"}, {"にー"}, {"さ"}, {"ん"}});
    EXPECT_TRUE(aligner.PopulateMatchedAccent(0, 0, alignments, &node));
    EXPECT_EQ(NodeOracleAccentsDebugString(node), "^い! ち ^にー ^さ ん");
  }
  {
    node.set_prons({{"いちにーさん"}});
    EXPECT_FALSE(aligner.PopulateMatchedAccent(0, 0, alignments, &node));
  }
}

TYPED_TEST_P(FuzzyTokenToNodeAlignerTest, RejectsLossOfFlatAccent) {
  const Token token = ParseTextProtoOrDie(R"pb(
    pron_parts {
      pron: "か"
      accent { begin_group: true }
    }
    pron_parts { pron: "き" }
  )pb");
  auto aligner = this->MakeAligner(token);
  TypeParam node("カキ");
  node.set_prons({{"かき"}});
  const std::vector<std::pair<std::size_t, std::size_t>> alignment = {
      {0, 0}, {3, 3}, {6, 6}};

  EXPECT_FALSE(aligner.CanPopulateMatchedAccent(0, 0, alignment, &node));
  EXPECT_FALSE(aligner.PopulateMatchedAccent(0, 0, alignment, &node));
}

TYPED_TEST_P(FuzzyTokenToNodeAlignerTest,
             RejectsExtendingAccentToUnlabeledMora) {
  // No phrase start here: this must fail because of coverage alone.
  const Token token = ParseTextProtoOrDie(R"pb(
    pron_parts { pron: "か" }
    pron_parts {
      pron: "き"
      accent { type: 1 }
    }
  )pb");
  auto aligner = this->MakeAligner(token);
  TypeParam node("カキ");
  node.set_prons({{"かき"}});
  const std::vector<std::pair<std::size_t, std::size_t>> alignment = {
      {0, 0}, {3, 3}, {6, 6}};

  EXPECT_FALSE(aligner.CanPopulateMatchedAccent(0, 0, alignment, &node));
  EXPECT_FALSE(aligner.PopulateMatchedAccent(0, 0, alignment, &node));
}

TYPED_TEST_P(FuzzyTokenToNodeAlignerTest, CoverageCanChangeBetweenSubnodes) {
  const Token token = ParseTextProtoOrDie(R"pb(
    pron_parts {
      pron: "か"
      accent { begin_group: true type: 1 }
    }
    pron_parts { pron: "き" }
  )pb");
  auto aligner = this->MakeAligner(token);
  TypeParam node("カキ");
  node.set_prons({{"か"}, {"き"}});
  const std::vector<std::pair<std::size_t, std::size_t>> alignment = {
      {0, 0}, {3, 3}, {6, 6}};

  EXPECT_TRUE(aligner.CanPopulateMatchedAccent(0, 0, alignment, &node));
  ASSERT_TRUE(aligner.PopulateMatchedAccent(0, 0, alignment, &node));
  EXPECT_EQ(NodeOracleAccentsDebugString(node), "^か! き");
  EXPECT_FALSE(node.subnodes[1].oracle_accent().has_value());
}

TYPED_TEST_P(FuzzyTokenToNodeAlignerTest, ChecksEachMoraInFuzzyContraction) {
  // Both input moras map to one output mora in the same alignment pair.
  const Token token = ParseTextProtoOrDie(R"pb(
    pron_parts {
      pron: "ぐ"
      accent { begin_group: true }
    }
    pron_parts { pron: "あ" }
  )pb");
  auto aligner = this->MakeAligner(token);
  TypeParam node("グァ");
  node.set_prons({{"ぐぁ"}});
  const std::vector<std::pair<std::size_t, std::size_t>> alignment = {{0, 0},
                                                                      {6, 6}};

  EXPECT_FALSE(aligner.CanPopulateMatchedAccent(0, 0, alignment, &node));
  EXPECT_FALSE(aligner.PopulateMatchedAccent(0, 0, alignment, &node));
}

TYPED_TEST_P(FuzzyTokenToNodeAlignerTest,
             ChecksUnlabeledFirstMoraInFuzzyContraction) {
  const Token token = ParseTextProtoOrDie(R"pb(
    pron_parts { pron: "ぐ" }
    pron_parts {
      pron: "あ"
      accent {}
    }
  )pb");
  auto aligner = this->MakeAligner(token);
  TypeParam node("グァ");
  node.set_prons({{"ぐぁ"}});
  const std::vector<std::pair<std::size_t, std::size_t>> alignment = {{0, 0},
                                                                      {6, 6}};

  EXPECT_FALSE(aligner.CanPopulateMatchedAccent(0, 0, alignment, &node));
  EXPECT_FALSE(aligner.PopulateMatchedAccent(0, 0, alignment, &node));
}

TYPED_TEST_P(FuzzyTokenToNodeAlignerTest, RejectsPhraseStartInsideContraction) {
  // Both input moras are flat and labeled, but only the first phrase start
  // can be represented when ぐあ contracts to one mora.
  const Token token = ParseTextProtoOrDie(R"pb(
    pron_parts {
      pron: "ぐ"
      accent { begin_group: true }
    }
    pron_parts {
      pron: "あ"
      accent { begin_group: true }
    }
  )pb");
  auto aligner = this->MakeAligner(token);
  TypeParam node("グァ");
  node.set_prons({{"ぐぁ"}});
  const std::vector<std::pair<std::size_t, std::size_t>> alignment = {{0, 0},
                                                                      {6, 6}};

  EXPECT_FALSE(aligner.CanPopulateMatchedAccent(0, 0, alignment, &node));
  EXPECT_FALSE(aligner.PopulateMatchedAccent(0, 0, alignment, &node));
  EXPECT_FALSE(node.subnodes[0].oracle_accent().has_value());
}

TYPED_TEST_P(FuzzyTokenToNodeAlignerTest, RejectsCoverageChangeInsideYoon) {
  // The small kana joins the preceding kana before mora alignment.
  const Token token = ParseTextProtoOrDie(R"pb(
    pron_parts {
      pron: "き"
      accent { begin_group: true }
    }
    pron_parts { pron: "ゃ" }
  )pb");
  auto aligner = this->MakeAligner(token);
  TypeParam node("キャ");
  node.set_prons({{"きゃ"}});
  const std::vector<std::pair<std::size_t, std::size_t>> alignment = {{0, 0},
                                                                      {6, 6}};

  EXPECT_FALSE(aligner.CanPopulateMatchedAccent(0, 0, alignment, &node));
  EXPECT_FALSE(aligner.PopulateMatchedAccent(0, 0, alignment, &node));
}

TYPED_TEST_P(FuzzyTokenToNodeAlignerTest, RejectsUnlabeledFirstMoraInsideYoon) {
  const Token token = ParseTextProtoOrDie(R"pb(
    pron_parts { pron: "き" }
    pron_parts {
      pron: "ゃ"
      accent {}
    }
  )pb");
  auto aligner = this->MakeAligner(token);
  TypeParam node("キャ");
  node.set_prons({{"きゃ"}});
  const std::vector<std::pair<std::size_t, std::size_t>> alignment = {{0, 0},
                                                                      {6, 6}};

  EXPECT_FALSE(aligner.CanPopulateMatchedAccent(0, 0, alignment, &node));
  EXPECT_FALSE(aligner.PopulateMatchedAccent(0, 0, alignment, &node));
}

TYPED_TEST_P(FuzzyTokenToNodeAlignerTest, RejectsPhraseStartInsideYoon) {
  const Token token = ParseTextProtoOrDie(R"pb(
    pron_parts {
      pron: "き"
      accent { begin_group: true }
    }
    pron_parts {
      pron: "ゃ"
      accent { begin_group: true }
    }
  )pb");
  auto aligner = this->MakeAligner(token);
  TypeParam node("キャ");
  node.set_prons({{"きゃ"}});
  const std::vector<std::pair<std::size_t, std::size_t>> alignment = {{0, 0},
                                                                      {6, 6}};

  EXPECT_FALSE(aligner.CanPopulateMatchedAccent(0, 0, alignment, &node));
  EXPECT_FALSE(aligner.PopulateMatchedAccent(0, 0, alignment, &node));
}

TYPED_TEST_P(FuzzyTokenToNodeAlignerTest, AllowsFlatContinuationInsideYoon) {
  const Token token = ParseTextProtoOrDie(R"pb(
    pron_parts {
      pron: "き"
      accent { begin_group: true }
    }
    pron_parts {
      pron: "ゃ"
      accent { type: 0 }
    }
  )pb");
  auto aligner = this->MakeAligner(token);
  TypeParam node("キャ");
  node.set_prons({{"きゃ"}});
  const std::vector<std::pair<std::size_t, std::size_t>> alignment = {{0, 0},
                                                                      {6, 6}};

  EXPECT_TRUE(aligner.CanPopulateMatchedAccent(0, 0, alignment, &node));
  ASSERT_TRUE(aligner.PopulateMatchedAccent(0, 0, alignment, &node));
  const auto accent = node.subnodes[0].oracle_accent();
  ASSERT_TRUE(accent.has_value());
  EXPECT_TRUE(accent->phrase_start);
  EXPECT_EQ(accent->type, 0);
}

TYPED_TEST_P(FuzzyTokenToNodeAlignerTest, TokenPronPartLongerThanSubNode) {
  using Node = TypeParam;

  Token token = ParseTextProtoOrDie(R"pb(
    surface: "カキクケコ"
    pron_parts {
      pron: "かきくけこ"
      accent { begin_group: true type: 3 }
    }
  )pb");
  auto aligner = this->MakeAligner(token);
  Node node("カキクケコ");
  const std::vector<std::pair<std::size_t, std::size_t>> alignments = {
      {0, 0}, {15, 15}};

  {
    node.set_prons({{"か"}, {"き"}, {"く"}, {"けこ"}});
    EXPECT_TRUE(aligner.PopulateMatchedAccent(0, 0, alignments, &node));
    EXPECT_EQ(NodeOracleAccentsDebugString(node), "^か き く! けこ");
  }
  {
    node.set_prons({{"か"}, {"きく"}, {"けこ"}});
    EXPECT_TRUE(aligner.PopulateMatchedAccent(0, 0, alignments, &node));
    EXPECT_EQ(NodeOracleAccentsDebugString(node), "^か きく! けこ");
  }
  {
    node.set_prons({{"かき"}, {"く"}, {"けこ"}});
    EXPECT_TRUE(aligner.PopulateMatchedAccent(0, 0, alignments, &node));
    EXPECT_EQ(NodeOracleAccentsDebugString(node), "^かき く! けこ");
  }
  {
    node.set_prons({{"かき"}, {"くけこ"}});
    EXPECT_TRUE(aligner.PopulateMatchedAccent(0, 0, alignments, &node));
    EXPECT_EQ(NodeOracleAccentsDebugString(node), "^かき く!けこ");
  }
}

TYPED_TEST_P(FuzzyTokenToNodeAlignerTest,
             FuzzyMatchSameLengthPronMultipleParts) {
  using Node = TypeParam;

  Token token = ParseTextProtoOrDie(R"pb(
    surface: "言うなら"
    pron_parts {
      pron: "ゆ"
      accent { begin_group: true type: 1 }
    }
    pron_parts {
      pron: "ーなら"
      accent { begin_group: false type: 0 }
    }
  )pb");
  auto aligner = this->MakeAligner(token);
  Node node("言うなら");
  const std::vector<std::pair<std::size_t, std::size_t>> alignments = {
      {0, 0}, {6, 6}, {12, 12}};
  node.set_prons({{"いう"}, {"なら"}});
  EXPECT_TRUE(aligner.PopulateMatchedAccent(0, 0, alignments, &node));
  EXPECT_EQ(NodeOracleAccentsDebugString(node), "^い!う なら");
}

TYPED_TEST_P(FuzzyTokenToNodeAlignerTest, FuzzyMatchSameMoraCountLongerPron) {
  using Node = TypeParam;

  Token token = ParseTextProtoOrDie(R"pb(
    surface: "Kevin"
    pron_parts {
      pron: "けゔぃん"
      accent { begin_group: true type: 2 }
    }
  )pb");
  auto aligner = this->MakeAligner(token);
  Node node("Kevin");
  node.set_prons({{"けびん"}});
  const std::vector<std::pair<std::size_t, std::size_t>> alignments = {
      {0, 0}, {3, 3}, {9, 6}, {12, 9}};
  {
    token.mutable_pron_parts(0)->mutable_accent()->set_type(1);
    EXPECT_TRUE(aligner.PopulateMatchedAccent(0, 0, alignments, &node));
    EXPECT_EQ(NodeOracleAccentsDebugString(node), "^け!びん");
  }
  {
    token.mutable_pron_parts(0)->mutable_accent()->set_type(2);
    EXPECT_TRUE(aligner.PopulateMatchedAccent(0, 0, alignments, &node));
    EXPECT_EQ(NodeOracleAccentsDebugString(node), "^けび!ん");
  }
  {
    token.mutable_pron_parts(0)->mutable_accent()->set_type(3);
    EXPECT_TRUE(aligner.PopulateMatchedAccent(0, 0, alignments, &node));
    EXPECT_EQ(NodeOracleAccentsDebugString(node), "^けびん!");
  }
}

TYPED_TEST_P(FuzzyTokenToNodeAlignerTest, FuzzyMatchSameMoraCountShorterPron) {
  using Node = TypeParam;

  Token token = ParseTextProtoOrDie(R"pb(
    surface: "Kevin"
    pron_parts {
      pron: "けびん"
      accent { begin_group: true type: 2 }
    }
  )pb");
  auto aligner = this->MakeAligner(token);
  Node node("Kevin");
  node.set_prons({{"けゔぃん"}});
  const std::vector<std::pair<std::size_t, std::size_t>> alignments = {
      {0, 0}, {3, 3}, {6, 9}, {9, 12}};
  {
    token.mutable_pron_parts(0)->mutable_accent()->set_type(1);
    EXPECT_TRUE(aligner.PopulateMatchedAccent(0, 0, alignments, &node));
    EXPECT_EQ(NodeOracleAccentsDebugString(node), "^け!ゔぃん");
  }
  {
    token.mutable_pron_parts(0)->mutable_accent()->set_type(2);
    EXPECT_TRUE(aligner.PopulateMatchedAccent(0, 0, alignments, &node));
    EXPECT_EQ(NodeOracleAccentsDebugString(node), "^けゔぃ!ん");
  }
  {
    token.mutable_pron_parts(0)->mutable_accent()->set_type(3);
    EXPECT_TRUE(aligner.PopulateMatchedAccent(0, 0, alignments, &node));
    EXPECT_EQ(NodeOracleAccentsDebugString(node), "^けゔぃん!");
  }
}

TYPED_TEST_P(FuzzyTokenToNodeAlignerTest, FuzzyMatchFewerMora) {
  using Node = TypeParam;

  Token token = ParseTextProtoOrDie(R"pb(
    surface: "Guava"
    pron_parts {
      pron: "ぐぁば"
      accent { begin_group: true type: 0 }
    }
  )pb");
  auto aligner = this->MakeAligner(token);
  Node node("Guava");
  node.set_prons({{"ぐあば"}});
  const std::vector<std::pair<std::size_t, std::size_t>> alignments = {
      {0, 0}, {6, 6}, {9, 9}};
  {
    token.mutable_pron_parts(0)->mutable_accent()->set_type(0);
    EXPECT_TRUE(aligner.PopulateMatchedAccent(0, 0, alignments, &node));
    EXPECT_EQ(NodeOracleAccentsDebugString(node), "^ぐあば");
  }
  {
    token.mutable_pron_parts(0)->mutable_accent()->set_type(1);
    EXPECT_TRUE(aligner.PopulateMatchedAccent(0, 0, alignments, &node));
    EXPECT_EQ(NodeOracleAccentsDebugString(node), "^ぐあ!ば");
  }
  {
    token.mutable_pron_parts(0)->mutable_accent()->set_type(2);
    EXPECT_TRUE(aligner.PopulateMatchedAccent(0, 0, alignments, &node));
    EXPECT_EQ(NodeOracleAccentsDebugString(node), "^ぐあば!");
  }
}

TYPED_TEST_P(FuzzyTokenToNodeAlignerTest,
             FuzzyMatchAccentShiftElongatedToSmall) {
  using Node = TypeParam;

  Token token = ParseTextProtoOrDie(R"pb(
    surface: "まぁ"
    pron_parts {
      pron: "まー"
      accent { begin_group: true type: 1 }
    }
  )pb");
  auto aligner = this->MakeAligner(token);
  Node node("まぁ");
  node.set_prons({{"まぁ"}});
  const std::vector<std::pair<std::size_t, std::size_t>> alignments = {{0, 0},
                                                                       {6, 6}};
  {
    EXPECT_TRUE(aligner.PopulateMatchedAccent(0, 0, alignments, &node));
    EXPECT_EQ(NodeOracleAccentsDebugString(node), "^まぁ!");
  }
}

TYPED_TEST_P(FuzzyTokenToNodeAlignerTest, FuzzyMatchMoreMora) {
  using Node = TypeParam;

  Token token = ParseTextProtoOrDie(R"pb(
    surface: "Guava"
    pron_parts {
      pron: "ぐあば"
      accent { begin_group: true type: 0 }
    }
  )pb");
  auto aligner = this->MakeAligner(token);
  Node node("Guava");
  node.set_prons({{"ぐぁば"}});
  const std::vector<std::pair<std::size_t, std::size_t>> alignments = {
      {0, 0}, {6, 6}, {9, 9}};
  {
    token.mutable_pron_parts(0)->mutable_accent()->set_type(0);
    EXPECT_TRUE(aligner.PopulateMatchedAccent(0, 0, alignments, &node));
    EXPECT_EQ(NodeOracleAccentsDebugString(node), "^ぐぁば");
  }
  {
    // Clear begin group (set to true by the previous test).
    if constexpr (std::is_same_v<Node, JapaneseNodeMecari>) {
      node.subnodes[0].accent_label = nullptr;
    } else {
      node.subnodes[0].set_oracle_accent(false, 0);
    }
    token.mutable_pron_parts(0)->mutable_accent()->set_type(1);
    EXPECT_FALSE(aligner.PopulateMatchedAccent(0, 0, alignments, &node));
    EXPECT_EQ(NodeOracleAccentsDebugString(node), "ぐぁば");
  }
  {
    token.mutable_pron_parts(0)->mutable_accent()->set_type(2);
    EXPECT_TRUE(aligner.PopulateMatchedAccent(0, 0, alignments, &node));
    EXPECT_EQ(NodeOracleAccentsDebugString(node), "^ぐぁ!ば");
  }
  {
    token.mutable_pron_parts(0)->mutable_accent()->set_type(3);
    EXPECT_TRUE(aligner.PopulateMatchedAccent(0, 0, alignments, &node));
    EXPECT_EQ(NodeOracleAccentsDebugString(node), "^ぐぁば!");
  }
}

TYPED_TEST_P(FuzzyTokenToNodeAlignerTest, BoundaryMismatch) {
  using Node = TypeParam;

  Token token = ParseTextProtoOrDie(R"pb(
    surface: "ズラタンイブラヒモヴィッチ"
    pron_parts {
      pron: "ずらたん"
      accent { begin_group: true }
    }
    pron_parts {
      pron: "いぶらひもびっち"
      accent { begin_group: true type: 6 }
    }
  )pb");
  auto aligner = this->MakeAligner(token);
  Node node("ズラタンイブラヒモヴィッチ");
  node.set_prons({{"ずらたんいぶらひもゔぃっち"}});
  const std::vector<std::pair<std::size_t, std::size_t>> alignments = {
      {0, 0},   {3, 3},   {6, 6},   {9, 9},   {12, 12}, {15, 15}, {18, 18},
      {21, 21}, {24, 24}, {27, 27}, {30, 33}, {33, 36}, {36, 39}};
  EXPECT_FALSE(aligner.PopulateMatchedAccent(0, 0, alignments, &node));
  EXPECT_EQ(NodeOracleAccentsDebugString(node), "ずらたんいぶらひもゔぃっち");
}

TYPED_TEST_P(FuzzyTokenToNodeAlignerTest, RejectsMergedAccentOutOfRange) {
  using Node = TypeParam;

  std::string moras_64;
  moras_64.reserve(64 * 3);
  for (int i = 0; i < 64; ++i) moras_64 += "あ";
  std::string moras_63;
  moras_63.reserve(63 * 3);
  for (int i = 0; i < 63; ++i) moras_63 += "あ";

  // 64 + 63 moras with phrase start reaches type 127 + begin_group (exceeds
  // byte-encoded accent label range).
  {
    Token token;
    auto* p0 = token.add_pron_parts();
    p0->set_pron(moras_64);
    p0->mutable_accent()->set_begin_group(true);
    p0->mutable_accent()->set_type(0);
    auto* p1 = token.add_pron_parts();
    p1->set_pron(moras_63);
    p1->mutable_accent()->set_type(63);
    auto aligner = this->MakeAligner(token);
    Node node("ア");
    const std::string pron_127 = moras_64 + moras_63;
    node.set_prons({{pron_127}});
    const std::vector<std::pair<std::size_t, std::size_t>> alignments = {
        {0, 0}, {pron_127.size(), pron_127.size()}};
    EXPECT_FALSE(aligner.CanPopulateMatchedAccent(0, 0, alignments, &node));
    EXPECT_FALSE(aligner.PopulateMatchedAccent(0, 0, alignments, &node));
  }

  // 64 + 63 moras without phrase start reaches type 127 (max encodable value).
  {
    Token token;
    auto* p0 = token.add_pron_parts();
    p0->set_pron(moras_64);
    p0->mutable_accent()->set_type(0);
    auto* p1 = token.add_pron_parts();
    p1->set_pron(moras_63);
    p1->mutable_accent()->set_type(63);
    auto aligner = this->MakeAligner(token);
    Node node("ア");
    const std::string pron_127 = moras_64 + moras_63;
    node.set_prons({{pron_127}});
    const std::vector<std::pair<std::size_t, std::size_t>> alignments = {
        {0, 0}, {pron_127.size(), pron_127.size()}};
    EXPECT_TRUE(aligner.CanPopulateMatchedAccent(0, 0, alignments, &node));
    EXPECT_TRUE(aligner.PopulateMatchedAccent(0, 0, alignments, &node));
    const auto accent = node.subnodes[0].oracle_accent();
    ASSERT_TRUE(accent.has_value());
    EXPECT_FALSE(accent->phrase_start);
    EXPECT_EQ(accent->type, 127);
  }

  // 64 + 64 moras without phrase start reaches type 128 (exceeds range).
  {
    Token token;
    auto* p0 = token.add_pron_parts();
    p0->set_pron(moras_64);
    p0->mutable_accent()->set_type(0);
    auto* p1 = token.add_pron_parts();
    p1->set_pron(moras_64);
    p1->mutable_accent()->set_type(64);
    auto aligner = this->MakeAligner(token);
    Node node("ア");
    const std::string pron_128 = moras_64 + moras_64;
    node.set_prons({{pron_128}});
    const std::vector<std::pair<std::size_t, std::size_t>> alignments = {
        {0, 0}, {pron_128.size(), pron_128.size()}};
    EXPECT_FALSE(aligner.CanPopulateMatchedAccent(0, 0, alignments, &node));
    EXPECT_FALSE(aligner.PopulateMatchedAccent(0, 0, alignments, &node));
  }
}

REGISTER_TYPED_TEST_SUITE_P(
    FuzzyTokenToNodeAlignerTest, Basic, RejectsLossOfFlatAccent,
    RejectsExtendingAccentToUnlabeledMora, CoverageCanChangeBetweenSubnodes,
    ChecksEachMoraInFuzzyContraction,
    ChecksUnlabeledFirstMoraInFuzzyContraction,
    RejectsPhraseStartInsideContraction, RejectsCoverageChangeInsideYoon,
    RejectsUnlabeledFirstMoraInsideYoon, RejectsPhraseStartInsideYoon,
    AllowsFlatContinuationInsideYoon, TokenPronPartLongerThanSubNode,
    FuzzyMatchSameLengthPronMultipleParts, FuzzyMatchSameMoraCountLongerPron,
    FuzzyMatchSameMoraCountShorterPron, FuzzyMatchFewerMora,
    FuzzyMatchAccentShiftElongatedToSmall, FuzzyMatchMoreMora, BoundaryMismatch,
    RejectsMergedAccentOutOfRange);

INSTANTIATE_TYPED_TEST_SUITE_P(MecabNode, FuzzyTokenToNodeAlignerTest,
                               JapaneseNodeMecab);

INSTANTIATE_TYPED_TEST_SUITE_P(MecariNode, FuzzyTokenToNodeAlignerTest,
                               JapaneseNodeMecari);

INSTANTIATE_TYPED_TEST_SUITE_P(MecariPronOnlyNode, FuzzyTokenToNodeAlignerTest,
                               JapaneseNodeMecariPronOnly);

}  // namespace
}  // namespace mecari
