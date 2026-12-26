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

#include "mecari/base_japanese_analyzer.h"

#include <memory>
#include <optional>

#include "absl/status/status_matchers.h"
#include "flatbuffers/flatbuffer_builder.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "mecari/corpus.pb.h"
#include "mecari/japanese_lattice_populator_only.h"
#include "mecari/japanese_lattice_populator_resources.h"
#include "mecari/japanese_node_debug.h"
#include "mecari/japanese_node_populator_only.h"
#include "mecari/lexicon/builder/japanese_dictionary_builder.h"
#include "mecari/lexicon/japanese_lexicon.h"
#include "mecari/pron_type.h"
#include "mecari/testing/parse_text_proto.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"

namespace mecari {
namespace {

using ::mecari::ParseTextProtoOrDie;
using ::testing::IsEmpty;
using ::testing::Not;

using Node = JapaneseNodePopulatorOnly;
using Allocator = JapaneseLatticePopulatorOnlyAllocator;
using Lattice = JapaneseLatticePopulatorOnly;

class BaseJapaneseAnalyzerTest : public ::testing::Test {
 protected:
  const BaseJapaneseAnalyzer<Lattice>& BuildAnalyzer(
      const JapaneseDictionaryBuilder& builder) {
    dictionary_fbb_.Reset();
    const auto dict_data_offset = builder.Build(&dictionary_fbb_).value();
    dictionary_.emplace(
        HamlexJapaneseLexicon::From(
            flatbuffers::GetTemporaryPointer(dictionary_fbb_, dict_data_offset))
            .value());
    analyzer_ = std::make_unique<BaseJapaneseAnalyzer<Lattice>>(
        JapaneseLatticePopulatorResources{&dictionary_.value(), nullptr,
                                          nullptr, nullptr, nullptr,
                                          PronType::kProns});
    return *analyzer_;
  }

 private:
  std::unique_ptr<BaseJapaneseAnalyzer<Lattice>> analyzer_;
  std::optional<HamlexJapaneseLexicon> dictionary_;
  flatbuffers::FlatBufferBuilder dictionary_fbb_;
};

TEST_F(BaseJapaneseAnalyzerTest, PopulateNodes_SingleCodePointUnk) {
  JapaneseDictionaryBuilder builder;
  ABSL_EXPECT_OK(builder.Add("パトゥ", "ぱとぅ"));
  ABSL_EXPECT_OK(builder.Add("トゥ", "とー"));
  const auto& analyzer = BuildAnalyzer(builder);

  Lattice lattice;
  ABSL_EXPECT_OK(analyzer.PopulateNodes("a パトゥ", &lattice));
  EXPECT_EQ(lattice.DebugString(),
            "a えー_1 0 1 UNK LSEQ\n"
            "パトゥ ぱとぅ 1 5\n"
            "パ ぱ 1 3 UNK\n"
            "トゥ とー 3 5\n");
}

TEST_F(BaseJapaneseAnalyzerTest, PopulateNodesWithAnnotationTest) {
  JapaneseDictionaryBuilder builder;

  ABSL_ASSERT_OK(builder.Add("羽生", "はぶ"));
  ABSL_ASSERT_OK(builder.Add("羽生", "はにゅう"));
  ABSL_ASSERT_OK(builder.Add("羽", "はね"));
  ABSL_ASSERT_OK(builder.Add("生", "なま"));
  ABSL_ASSERT_OK(builder.Add("生", "き"));
  ABSL_ASSERT_OK(builder.Add("善治", "よしはる"));
  ABSL_ASSERT_OK(builder.Add("結弦", "ゆづる"));
  ABSL_ASSERT_OK(builder.Add("吉田", "よしだ"));
  ABSL_ASSERT_OK(builder.Add("筑波", "つくば"));
  ABSL_ASSERT_OK(builder.Add("山", "やま"));
  ABSL_ASSERT_OK(builder.Add("山", "さん"));

  const auto& analyzer = BuildAnalyzer(builder);

  // Format:
  // "surface pron begin end attr"
  // attr 0 => normal node
  // attr 1 => unknown node
  // attr 2 => invalid node
  // attr 3 => unknown and invalid node.

  {
    Lattice lattice;
    const AnnotatedSentence sentence = ParseTextProtoOrDie(R"doc(
      tokens { surface: "羽生" pron_parts { pron: "はにゅう" } }
      tokens { surface: "結弦" pron_parts { pron: "ゆづる" } }
)doc");
    ABSL_EXPECT_OK(analyzer.PopulateNodes(sentence, &lattice));
    EXPECT_EQ(
        "羽 はね 0 1 INVALID\n"
        "羽生 はぶ 0 2 INVALID\n"
        "羽生 はにゅう 0 2 ANNOTATION_MATCH\n"
        "生 き 1 2 INVALID\n"
        "生 なま 1 2 INVALID\n"
        "結弦 ゆづる 2 4 ANNOTATION_MATCH\n",
        lattice.DebugString());
  }

  {
    Lattice lattice;
    const AnnotatedSentence sentence = ParseTextProtoOrDie(R"doc(
      tokens { surface: "羽生" pron_parts { pron: "はにゅう" } }
      tokens { surface: "結弦" pron_parts { pron: "ゆづる" } has_preceding_space: true }
)doc");
    ABSL_EXPECT_OK(analyzer.PopulateNodes(sentence, &lattice));
    EXPECT_EQ(lattice.DebugString(),
              "羽 はね 0 1 INVALID\n"
              "羽生 はぶ 0 2 INVALID\n"
              "羽生 はにゅう 0 2 ANNOTATION_MATCH\n"
              "生 き 1 2 INVALID\n"
              "生 なま 1 2 INVALID\n"
              "結弦 ゆづる 2 5 ANNOTATION_MATCH\n");
  }

  {
    Lattice lattice;
    const AnnotatedSentence sentence = ParseTextProtoOrDie(R"doc(
      tokens { surface: "羽" }
      tokens { surface: "生" }
      tokens { surface: "結" }
      tokens { surface: "弦" }
)doc");
    ABSL_EXPECT_OK(analyzer.PopulateNodes(sentence, &lattice));
    EXPECT_EQ(lattice.DebugString(),
              "羽 はね 0 1\n"
              "羽生 はぶ 0 2 INVALID\n"
              "羽生 はにゅう 0 2 INVALID\n"
              "生 き 1 2\n"
              "生 なま 1 2\n"
              "結弦 ゆづる 2 4 INVALID\n"
              "結 * 2 3 UNK COMPOUND ANNOTATION_INSERTED\n"
              "弦 * 3 4 UNK COMPOUND ANNOTATION_INSERTED\n");
  }

  {
    Lattice lattice;
    const AnnotatedSentence sentence = ParseTextProtoOrDie(R"doc(
      tokens { surface: "羽" }
      tokens { surface: "生" }
      tokens { surface: "結弦" pron_parts { pron: "ゆづる" } has_preceding_space: true }
)doc");
    ABSL_EXPECT_OK(analyzer.PopulateNodes(sentence, &lattice));
    EXPECT_EQ(lattice.DebugString(),
              "羽 はね 0 1\n"
              "羽生 はぶ 0 2 INVALID\n"
              "羽生 はにゅう 0 2 INVALID\n"
              "生 き 1 2\n"
              "生 なま 1 2\n"
              "結弦 ゆづる 2 5 ANNOTATION_MATCH\n");
  }

  {
    Lattice lattice;
    const AnnotatedSentence sentence = ParseTextProtoOrDie(R"doc(
      tokens { surface: "羽生結" }
      tokens { surface: "弦" }
)doc");
    ABSL_EXPECT_OK(analyzer.PopulateNodes(sentence, &lattice));
    EXPECT_EQ(
        "羽 はね 0 1 INVALID\n"
        "羽生 はぶ 0 2 INVALID\n"
        "羽生 はにゅう 0 2 INVALID\n"
        "羽生結 * 0 3 UNK COMPOUND ANNOTATION_INSERTED\n"
        "生 き 1 2 INVALID\n"
        "生 なま 1 2 INVALID\n"
        "結弦 ゆづる 2 4 INVALID\n"
        "弦 * 3 4 UNK COMPOUND ANNOTATION_INSERTED\n",
        lattice.DebugString());
  }

  {
    Lattice lattice;
    const AnnotatedSentence sentence = ParseTextProtoOrDie(R"doc(
      tokens { surface: "羽生結弦" }
)doc");
    ABSL_EXPECT_OK(analyzer.PopulateNodes(sentence, &lattice));
    EXPECT_EQ(
        "羽 はね 0 1 INVALID\n"
        "羽生 はぶ 0 2 INVALID\n"
        "羽生 はにゅう 0 2 INVALID\n"
        "羽生結弦 * 0 4 UNK COMPOUND ANNOTATION_INSERTED\n"
        "生 き 1 2 INVALID\n"
        "生 なま 1 2 INVALID\n"
        "結弦 ゆづる 2 4 INVALID\n",
        lattice.DebugString());
  }

  {
    Lattice lattice;
    const AnnotatedSentence sentence = ParseTextProtoOrDie(R"doc(
      tokens { surface: "羽生結弦" token_type: COMPOUND}
)doc");
    ABSL_EXPECT_OK(analyzer.PopulateNodes(sentence, &lattice));
    EXPECT_EQ(
        "羽 はね 0 1\n"
        "羽生 はぶ 0 2\n"
        "羽生 はにゅう 0 2\n"
        "生 き 1 2\n"
        "生 なま 1 2\n"
        "結弦 ゆづる 2 4\n",
        lattice.DebugString());
  }

  {
    Lattice lattice;
    const AnnotatedSentence sentence = ParseTextProtoOrDie(R"doc(
      tokens { surface: "羽生" pron_parts { pron: "はねなま" } }
      tokens { surface: "結弦" pron_parts { pron: "むすぶげん" } }
)doc");
    ABSL_EXPECT_OK(analyzer.PopulateNodes(sentence, &lattice));
    EXPECT_EQ(
        "羽 はね 0 1 INVALID\n"
        "羽生 はぶ 0 2 INVALID\n"
        "羽生 はにゅう 0 2 INVALID\n"
        "羽生 はねなま 0 2 UNK ANNOTATION_INSERTED\n"
        "生 き 1 2 INVALID\n"
        "生 なま 1 2 INVALID\n"
        "結弦 ゆづる 2 4 INVALID\n"
        "結弦 むすぶげん 2 4 UNK ANNOTATION_INSERTED\n",
        lattice.DebugString());
  }

  {
    Lattice lattice;
    const AnnotatedSentence sentence = ParseTextProtoOrDie(R"doc(
      tokens { surface: "羽生" pron_parts { pron: "はねなま" } token_type: COMPOUND }
      tokens { surface: "結弦" pron_parts { pron: "むすぶげん" } token_type: COMPOUND }
)doc");
    ABSL_EXPECT_OK(analyzer.PopulateNodes(sentence, &lattice));
    EXPECT_EQ(lattice.DebugString(),
              "羽 はね 0 1 ANNOTATION_MATCH\n"
              "羽生 はぶ 0 2 INVALID\n"
              "羽生 はにゅう 0 2 INVALID\n"
              "生 き 1 2 INVALID\n"
              "生 なま 1 2 ANNOTATION_MATCH\n"
              "結弦 ゆづる 2 4 INVALID\n"
              "結弦 むすぶげん 2 4 UNK PARTIAL ANNOTATION_INSERTED\n");
  }

  {
    Lattice lattice;
    const AnnotatedSentence sentence = ParseTextProtoOrDie(R"doc(
      tokens { surface: "羽生結弦" pron_parts { pron: "はにゅうゆづる" } token_type: COMPOUND }
)doc");
    ABSL_EXPECT_OK(analyzer.PopulateNodes(sentence, &lattice));
    EXPECT_EQ(lattice.DebugString(),
              "羽 はね 0 1 INVALID\n"
              "羽生 はぶ 0 2 INVALID\n"
              "羽生 はにゅう 0 2 ANNOTATION_MATCH\n"
              "生 き 1 2 INVALID\n"
              "生 なま 1 2 INVALID\n"
              "結弦 ゆづる 2 4 ANNOTATION_MATCH\n");
  }

  {
    Lattice lattice;
    const AnnotatedSentence sentence = ParseTextProtoOrDie(R"doc(
      tokens { surface: "羽生善治" pron_parts { pron: "はぶよしはる" } token_type: COMPOUND }
      tokens { surface: "羽生結弦" pron_parts { pron: "はにゅうゆづる" } token_type: COMPOUND has_preceding_space: true }
)doc");
    ABSL_EXPECT_OK(analyzer.PopulateNodes(sentence, &lattice));
    EXPECT_EQ(lattice.DebugString(),
              "羽 はね 0 1 INVALID\n"
              "羽生 はぶ 0 2 ANNOTATION_MATCH\n"
              "羽生 はにゅう 0 2 INVALID\n"
              "生 き 1 2 INVALID\n"
              "生 なま 1 2 INVALID\n"
              "善治 よしはる 2 4 ANNOTATION_MATCH\n"
              "羽 はね 4 6 INVALID\n"
              "羽生 はぶ 4 7 INVALID\n"
              "羽生 はにゅう 4 7 ANNOTATION_MATCH\n"
              "生 き 6 7 INVALID\n"
              "生 なま 6 7 INVALID\n"
              "結弦 ゆづる 7 9 ANNOTATION_MATCH\n");
  }

  // Assigns completely irrelevant pron.
  {
    Lattice lattice;
    const AnnotatedSentence sentence = ParseTextProtoOrDie(R"doc(
      tokens { surface: "羽生善治" pron_parts { pron: "しょうぎ" } token_type: COMPOUND }
      tokens { surface: "羽生結弦" pron_parts { pron: "すけーと" } token_type: COMPOUND has_preceding_space: true }
)doc");
    ABSL_EXPECT_OK(analyzer.PopulateNodes(sentence, &lattice));
    EXPECT_EQ(
        "羽 はね 0 1 INVALID\n"
        "羽生 はぶ 0 2 INVALID\n"
        "羽生 はにゅう 0 2 INVALID\n"
        "羽生善治 しょうぎ 0 4 UNK COMPOUND PARTIAL ANNOTATION_INSERTED\n"
        "生 き 1 2 INVALID\n"
        "生 なま 1 2 INVALID\n"
        "善治 よしはる 2 4 INVALID\n"
        "羽 はね 4 6 INVALID\n"
        "羽生 はぶ 4 7 INVALID\n"
        "羽生 はにゅう 4 7 INVALID\n"
        "羽生結弦 すけーと 4 9 UNK COMPOUND PARTIAL ANNOTATION_INSERTED\n"
        "生 き 6 7 INVALID\n"
        "生 なま 6 7 INVALID\n"
        "結弦 ゆづる 7 9 INVALID\n",
        lattice.DebugString());
  }

  {
    Lattice lattice;
    const AnnotatedSentence sentence = ParseTextProtoOrDie(R"doc(
      tokens { surface: "吉田山" pron_parts { pron: "よしだやま" } token_type: COMPOUND }
      tokens { surface: "筑波山" pron_parts { pron: "つくばさん" } token_type: COMPOUND has_preceding_space: true }
)doc");
    ABSL_EXPECT_OK(analyzer.PopulateNodes(sentence, &lattice));
    EXPECT_EQ(lattice.DebugString(),
              "吉田 よしだ 0 2 ANNOTATION_MATCH\n"
              "山 さん 2 3 INVALID\n"
              "山 やま 2 3 ANNOTATION_MATCH\n"
              "筑波 つくば 3 6 ANNOTATION_MATCH\n"
              "山 さん 6 7 ANNOTATION_MATCH\n"
              "山 やま 6 7 INVALID\n");
  }

  {
    Lattice lattice;
    const AnnotatedSentence sentence = ParseTextProtoOrDie(R"doc(
      tokens { surface: "吉田山" pron_parts { pron: "よしだやま" } token_type: COMPOUND }
      tokens { surface: "筑波山" pron_parts { pron: "つくばさん" } token_type: COMPOUND }
)doc");
    ABSL_EXPECT_OK(analyzer.PopulateNodes(sentence, &lattice));
    EXPECT_EQ(lattice.DebugString(),
              "吉田 よしだ 0 2 ANNOTATION_MATCH\n"
              "山 さん 2 3 INVALID\n"
              "山 やま 2 3 ANNOTATION_MATCH\n"
              "筑波 つくば 3 5 ANNOTATION_MATCH\n"
              "山 さん 5 6 ANNOTATION_MATCH\n"
              "山 やま 5 6 INVALID\n");
  }

  {
    Lattice lattice;
    const AnnotatedSentence sentence = ParseTextProtoOrDie(R"doc(
      tokens { surface: "吉田山" pron_parts { pron: "よしだやま" } token_type: COMPOUND }
      tokens { surface: "筑波山" pron_parts { pron: "つくばさん" } }
)doc");
    ABSL_EXPECT_OK(analyzer.PopulateNodes(sentence, &lattice));
    EXPECT_EQ(lattice.DebugString(),
              "吉田 よしだ 0 2 ANNOTATION_MATCH\n"
              "山 さん 2 3 INVALID\n"
              "山 やま 2 3 ANNOTATION_MATCH\n"
              "筑波 つくば 3 5 INVALID\n"
              "筑波山 つくばさん 3 6 UNK COMPOUND ANNOTATION_INSERTED\n"
              "山 さん 5 6 INVALID\n"
              "山 やま 5 6 INVALID\n");
  }

  {
    Lattice lattice;
    const AnnotatedSentence sentence = ParseTextProtoOrDie(R"doc(
      tokens { surface: "吉田山" pron_parts { pron: "よしだやま" } token_type: COMPOUND }
      tokens { surface: "筑波山" pron_parts { pron: "つくばやま" } token_type: COMPOUND has_preceding_space: true}
)doc");
    ABSL_EXPECT_OK(analyzer.PopulateNodes(sentence, &lattice));
    EXPECT_EQ(lattice.DebugString(),
              "吉田 よしだ 0 2 ANNOTATION_MATCH\n"
              "山 さん 2 3 INVALID\n"
              "山 やま 2 3 ANNOTATION_MATCH\n"
              "筑波 つくば 3 6 ANNOTATION_MATCH\n"
              "山 さん 6 7 INVALID\n"
              "山 やま 6 7 ANNOTATION_MATCH\n");
  }

  {
    Lattice lattice;
    // Wildcard can match any nodes.
    const AnnotatedSentence sentence = ParseTextProtoOrDie(R"doc(
      tokens { surface: "吉田山" pron_parts { pron: "*やま" } token_type: COMPOUND }
      tokens { surface: "筑波山" pron_parts { pron: "つくば*" } token_type: COMPOUND }
)doc");
    ABSL_EXPECT_OK(analyzer.PopulateNodes(sentence, &lattice));
    EXPECT_EQ(lattice.DebugString(),
              "吉田 よしだ 0 2 PARTIAL LITERAL\n"
              "山 さん 2 3 INVALID\n"
              "山 やま 2 3 ANNOTATION_MATCH\n"
              "筑波 つくば 3 5 ANNOTATION_MATCH\n"
              "山 さん 5 6 PARTIAL LITERAL\n"
              "山 やま 5 6 PARTIAL LITERAL\n");
  }

  {
    Lattice lattice;
    const AnnotatedSentence sentence = ParseTextProtoOrDie(R"doc(
      tokens { surface: "吉田123山" pron_parts { pron: "よしだ*やま" } token_type: COMPOUND }
)doc");
    ABSL_EXPECT_OK(analyzer.PopulateNodes(sentence, &lattice));
    EXPECT_EQ(
        lattice.DebugString(),
        "吉田 よしだ 0 2 ANNOTATION_MATCH\n"
        "123 ひゃく_2 に_1 じゅー_1 さん_0 2 5 UNK PARTIAL LITERAL INTEGER\n"
        "123 いち_2 にー_1 さん_0 2 5 UNK PARTIAL LITERAL DIGITS\n"
        "123 わん_1 つー_1 すりー_2 2 5 UNK PARTIAL LITERAL DIGITS_EN\n"
        "山 さん 5 6 INVALID\n"
        "山 やま 5 6 ANNOTATION_MATCH\n");
  }
}

TEST_F(BaseJapaneseAnalyzerTest, PopulateNodesWithLowerCasedLookupTest) {
  JapaneseDictionaryBuilder builder;

  ABSL_EXPECT_OK(builder.Add("abc", "あい", {2}));
  ABSL_EXPECT_OK(builder.Add("de", "うえ"));
  ABSL_EXPECT_OK(builder.Add("FG", "かき"));

  const auto& analyzer = BuildAnalyzer(builder);

  {
    Lattice lattice;
    ABSL_EXPECT_OK(analyzer.PopulateNodes("ABC DE FG", &lattice));
    EXPECT_EQ(lattice.DebugString(),
              "ABC あい_2 0 3\n"
              "DE うえ 3 6\n"
              "FG かき 6 9\n");
  }
  {
    Lattice lattice;
    ABSL_EXPECT_OK(analyzer.PopulateNodes("abc De FG", &lattice));
    EXPECT_EQ(lattice.DebugString(),
              "abc あい_2 0 3\n"
              "De うえ 3 6\n"
              "FG かき 6 9\n");
  }
  {
    Lattice lattice;
    ABSL_EXPECT_OK(analyzer.PopulateNodes("ABCDEFG", &lattice));
    EXPECT_EQ(lattice.DebugString(),
              "ABCDEFG えー_1 びー_1 しー_1 でぃー_1 いー_1 えふ_1 じー_1 0 7"
              " UNK LSEQ\n");
  }
}

TEST_F(BaseJapaneseAnalyzerTest, PopulateNodesWithNfkcLookupTest) {
  JapaneseDictionaryBuilder builder;

  ABSL_EXPECT_OK(builder.Add(":", "sil-s"));
  ABSL_EXPECT_OK(builder.Add(":", "sil-m"));
  ABSL_EXPECT_OK(builder.Add("アパート", "あぱーと"));

  const auto& analyzer = BuildAnalyzer(builder);

  {
    Lattice lattice;
    ABSL_EXPECT_OK(analyzer.PopulateNodes("：", &lattice));
    EXPECT_EQ(lattice.DebugString(),
              "： sil-m 0 1\n"
              "： sil-s 0 1\n");
  }

  {
    Lattice lattice;
    // Normalized length is larger than the original length (㌀ -> アパート).
    ABSL_EXPECT_OK(analyzer.PopulateNodes("㌀", &lattice));
    EXPECT_EQ(lattice.DebugString(), "㌀ あぱーと 0 1\n");
  }
}

TEST_F(BaseJapaneseAnalyzerTest, CompoundAccentTest) {
  JapaneseDictionaryBuilder builder;
  ABSL_ASSERT_OK(builder.Add("onetwo", "いちにー"));
  ABSL_ASSERT_OK(builder.Add("guava", "ぐぁば"));
  ABSL_ASSERT_OK(builder.Add("kevin", "けゔぃん"));
  {
    const Token multi_part_token = ParseTextProtoOrDie(R"pb(
      surface: "threefour"
      pron_parts { pron: "さん" }
      pron_parts { pron: "よん" })pb");
    ABSL_ASSERT_OK(builder.Add(multi_part_token));
  }
  const auto& analyzer = BuildAnalyzer(builder);

  // {onetwo:いちにー} node should be invalid if the token is ^いち ^にー.
  {
    Lattice lattice;
    AnnotatedSentence sentence;
    *sentence.add_tokens() = ParseTextProtoOrDie(R"pb(
      surface: "onetwo"
      pron_parts {
        pron: "いち"
        accent { begin_group: true type: 0 }
      }
      pron_parts {
        pron: "にー"
        accent { begin_group: true type: 1 }
      }
      token_type: COMPOUND
    )pb");
    ABSL_EXPECT_OK(analyzer.PopulateNodes(sentence, &lattice));
    EXPECT_EQ(lattice.DebugString(),
              "onetwo いちにー 0 6 INVALID\n"
              "onetwo いち にー 0 6 UNK PARTIAL ANNOTATION_INSERTED\n");
    EXPECT_EQ(NodeOracleAccentsDebugString(*lattice.begin_nodes(0)[1]),
              "^いち ^に!ー");
  }

  // ^ぐあ!ば + ぐぁば  => ^ぐぁ!ば
  {
    Lattice lattice;
    AnnotatedSentence sentence;
    *sentence.add_tokens() = ParseTextProtoOrDie(R"pb(
      surface: "guava"
      pron_parts {
        pron: "ぐあば"
        accent { begin_group: true type: 2 }
      }
      token_type: COMPOUND
    )pb");
    ABSL_EXPECT_OK(analyzer.PopulateNodes(sentence, &lattice));
    EXPECT_EQ(lattice.DebugString(), "guava ぐぁば 0 5 ANNOTATION_MATCH\n");
    EXPECT_EQ(NodeOracleAccentsDebugString(*lattice.begin_nodes(0)[0]),
              "^ぐぁ!ば");
  }

  // ^ぐ!あば + ぐぁば => no alignment
  {
    Lattice lattice;
    AnnotatedSentence sentence;
    *sentence.add_tokens() = ParseTextProtoOrDie(R"pb(
      surface: "guava"
      pron_parts {
        pron: "ぐあば"
        accent { begin_group: true type: 1 }
      }
      token_type: COMPOUND
    )pb");
    ABSL_EXPECT_OK(analyzer.PopulateNodes(sentence, &lattice));
    EXPECT_EQ(lattice.DebugString(),
              "guava ぐぁば 0 5 INVALID\n"
              "guava ぐあば 0 5 UNK PARTIAL ANNOTATION_INSERTED\n");
  }

  // Multi-part token matches multi-part pron.
  {
    Lattice lattice;
    AnnotatedSentence sentence;
    *sentence.add_tokens() = ParseTextProtoOrDie(R"pb(
      surface: "threefour"
      pron_parts {
        pron: "さん"
        accent { begin_group: true type: 1 }
      }
      pron_parts {
        pron: "よん"
        accent { begin_group: true type: 1 }
      }
      token_type: COMPOUND
    )pb");
    ABSL_EXPECT_OK(analyzer.PopulateNodes(sentence, &lattice));
    EXPECT_EQ(lattice.DebugString(),
              "threefour さん よん 0 9 ANNOTATION_MATCH\n");
    EXPECT_EQ(NodeOracleAccentsDebugString(*lattice.begin_nodes(0)[0]),
              "^さ!ん ^よ!ん");
  }

  // A single token matches a node sequence.
  {
    Lattice lattice;
    AnnotatedSentence sentence;
    *sentence.add_tokens() = ParseTextProtoOrDie(R"pb(
      surface: "guava kevin onetwo"
      pron_parts {
        pron: "ぐあば"
        accent { begin_group: true type: 2 }
      }
      pron_parts {
        pron: "けびん"
        accent { begin_group: true type: 2 }
      }
      pron_parts {
        pron: "いち"
        accent { begin_group: true type: 0 }
      }
      pron_parts {
        pron: "にー"
        accent { begin_group: false type: 1 }
      }
      token_type: COMPOUND
    )pb");
    ABSL_EXPECT_OK(analyzer.PopulateNodes(sentence, &lattice));
    EXPECT_EQ(lattice.DebugString(),
              "guava ぐぁば 0 5 ANNOTATION_MATCH\n"
              "kevin けゔぃん 5 11 ANNOTATION_MATCH\n"
              "onetwo いちにー 11 18 ANNOTATION_MATCH\n");
    EXPECT_EQ(NodeOracleAccentsDebugString(*lattice.begin_nodes(0)[0]),
              "^ぐぁ!ば");
    EXPECT_EQ(NodeOracleAccentsDebugString(*lattice.begin_nodes(5)[0]),
              "^けゔぃ!ん");
    EXPECT_EQ(NodeOracleAccentsDebugString(*lattice.begin_nodes(11)[0]),
              "^いちに!ー");
  }
}

TEST_F(BaseJapaneseAnalyzerTest, ConstraintAccentTest) {
  JapaneseDictionaryBuilder builder;
  ABSL_ASSERT_OK(builder.Add("onetwo", "いちにー"));
  ABSL_ASSERT_OK(builder.Add("guava", "ぐぁば"));
  ABSL_ASSERT_OK(builder.Add("kevin", "けゔぃん"));
  {
    const Token multi_part_token = ParseTextProtoOrDie(R"pb(
      surface: "threefour"
      pron_parts { pron: "さん" }
      pron_parts { pron: "よん" })pb");
    ABSL_ASSERT_OK(builder.Add(multi_part_token));
  }
  const auto& analyzer = BuildAnalyzer(builder);

  // {onetwo:いちにー} node should be invalid if the token is ^いち ^にー.
  {
    Lattice lattice;
    AnnotatedSentence sentence;
    *sentence.add_tokens() = ParseTextProtoOrDie(R"pb(
      surface: "onetwo"
      pron_parts {
        pron: "いち"
        accent { begin_group: true type: 0 }
      }
      pron_parts {
        pron: "にー"
        accent { begin_group: true type: 1 }
      }
    )pb");
    ABSL_EXPECT_OK(analyzer.PopulateNodes(sentence, &lattice));
    EXPECT_EQ(lattice.DebugString(),
              "onetwo いちにー 0 6 INVALID\n"
              "onetwo いち にー 0 6 UNK ANNOTATION_INSERTED\n");
    EXPECT_EQ(NodeOracleAccentsDebugString(*lattice.begin_nodes(0)[1]),
              "^いち ^に!ー");
  }

  // ^ぐあ!ば + ぐぁば  => ^ぐぁ!ば
  {
    Lattice lattice;
    AnnotatedSentence sentence;
    *sentence.add_tokens() = ParseTextProtoOrDie(R"pb(
      surface: "guava"
      pron_parts {
        pron: "ぐあば"
        accent { begin_group: true type: 2 }
      }
    )pb");
    ABSL_EXPECT_OK(analyzer.PopulateNodes(sentence, &lattice));
    EXPECT_EQ(lattice.DebugString(), "guava ぐぁば 0 5 ANNOTATION_MATCH\n");
    EXPECT_EQ(NodeOracleAccentsDebugString(*lattice.begin_nodes(0)[0]),
              "^ぐぁ!ば");
  }

  // ^ぐ!あば + ぐぁば => no alignment
  {
    Lattice lattice;
    AnnotatedSentence sentence;
    *sentence.add_tokens() = ParseTextProtoOrDie(R"pb(
      surface: "guava"
      pron_parts {
        pron: "ぐあば"
        accent { begin_group: true type: 1 }
      }
    )pb");
    ABSL_EXPECT_OK(analyzer.PopulateNodes(sentence, &lattice));
    EXPECT_EQ(lattice.DebugString(),
              "guava ぐぁば 0 5 INVALID\n"
              "guava ぐあば 0 5 UNK ANNOTATION_INSERTED\n");
  }

  // Multi-part token matches multi-part pron.
  {
    Lattice lattice;
    AnnotatedSentence sentence;
    *sentence.add_tokens() = ParseTextProtoOrDie(R"pb(
      surface: "threefour"
      pron_parts {
        pron: "さん"
        accent { begin_group: true type: 1 }
      }
      pron_parts {
        pron: "よん"
        accent { begin_group: true type: 1 }
      }
    )pb");
    ABSL_EXPECT_OK(analyzer.PopulateNodes(sentence, &lattice));
    EXPECT_EQ(lattice.DebugString(),
              "threefour さん よん 0 9 ANNOTATION_MATCH\n");
    EXPECT_EQ(NodeOracleAccentsDebugString(*lattice.begin_nodes(0)[0]),
              "^さ!ん ^よ!ん");
  }
}

TEST_F(BaseJapaneseAnalyzerTest, AddSemioticConstraintTest) {
  JapaneseDictionaryBuilder builder;
  ABSL_ASSERT_OK(builder.Add("1", "いち"));

  const auto& analyzer = BuildAnalyzer(builder);

  Lattice lattice;
  AnnotatedSentence input = ParseTextProtoOrDie(R"textproto(
      tokens { surface: "20" semiotic_types: DIGITS_EN }
  )textproto");
  ABSL_ASSERT_OK(analyzer.PopulateNodes(input, &lattice));
  EXPECT_EQ(lattice.DebugString(),
            "20 に_1 じゅー_1 0 2 UNK INVALID INTEGER\n"
            "20 にー_1 ぜろ_1 0 2 UNK INVALID DIGITS\n"
            "20 にー_1 れー_1 0 2 UNK INVALID DIGITS_ZERO_REI\n"
            "20 にー_1 まる_0 0 2 UNK INVALID DIGITS_ZERO_MARU\n"
            "20 つー_1 ぜろ_1 0 2 UNK ANNOTATION_MATCH DIGITS_EN\n");
}

TEST_F(BaseJapaneseAnalyzerTest, MixedLatinNumberTest) {
  JapaneseDictionaryBuilder builder;
  ABSL_ASSERT_OK(builder.Add("新橋", "しんばし"));

  const auto& analyzer = BuildAnalyzer(builder);

  Lattice lattice;
  ABSL_EXPECT_OK(analyzer.PopulateNodes("H1B", &lattice));
  EXPECT_EQ(lattice.DebugString(),
            "H えいち_1 0 1 UNK LSEQ\n"
            "1 いち_2 1 2 UNK INTEGER\n"
            "1 わん_1 1 2 UNK DIGITS_EN\n"
            "B びー_1 2 3 UNK LSEQ\n");
}

TEST_F(BaseJapaneseAnalyzerTest, DecimalTest) {
  JapaneseDictionaryBuilder builder;
  ABSL_EXPECT_OK(builder.Add("1", "いち"));

  const auto& analyzer = BuildAnalyzer(builder);

  Lattice lattice;
  ABSL_EXPECT_OK(analyzer.PopulateNodes("1.10", &lattice));
  EXPECT_EQ(
      "1.10 いっ_2 てん_0 いち_2 ぜろ_1 0 4 UNK DECIMAL\n"
      "1.10 いち_2 がつ_0 とー_0 か_0 0 4 UNK DATE_MD\n"
      "1.10 じゅー_1 がつ_0 ついたち_4 0 4 UNK DATE_DM\n"
      "1.10 じゅー_1 ねん_0 いち_2 がつ_0 0 4 UNK DATE_MY\n",
      lattice.DebugString());
}

TEST_F(BaseJapaneseAnalyzerTest, FractionTest) {
  JapaneseDictionaryBuilder builder;
  ABSL_ASSERT_OK(builder.Add("1", "いち"));

  const auto& analyzer = BuildAnalyzer(builder);
  Lattice lattice;
  ABSL_EXPECT_OK(analyzer.PopulateNodes("1/2, 1 / 2, 3 1/2, ¾, 1¾, 1 ¾, 20⁄100",
                                        &lattice));
  EXPECT_EQ(
      "1/2 に_1 ぶん_0 の_0 いち_2 0 3 UNK FRACTION\n"
      "1/2 いち_2 がつ_0 ふつ_1 か_0 0 3 UNK DATE_MD\n"
      ", * 3 4 UNK\n"
      "1 / 2 に_1 ぶん_0 の_0 いち_2 4 10 UNK FRACTION\n"
      ", * 10 11 UNK\n"
      "3 さん_0 11 13 UNK INTEGER\n"
      "3 すりー_2 11 13 UNK DIGITS_EN\n"
      "3 1/2 さん_0 と_0 に_1 ぶん_0 の_0 いち_2 11 17 UNK FRACTION\n"
      "1/2 いち_2 がつ_0 ふつ_1 か_0 13 17 UNK DATE_MD\n"
      ", * 17 18 UNK\n"
      "¾ よん_1 ぶん_0 の_0 さん_0 18 20 UNK FRACTION\n"
      ", * 20 21 UNK\n"
      "1¾ いち_2 と_0 よん_1 ぶん_0 の_0 さん_0 21 24 UNK FRACTION\n"
      ", * 24 25 UNK\n"
      "1 ¾ いち_2 と_0 よん_1 ぶん_0 の_0 さん_0 25 29 UNK FRACTION\n"
      ", * 29 30 UNK\n"
      "20⁄100 ひゃく_2 ぶん_0 の_0 に_1 じゅー_1 30 37 UNK FRACTION\n",
      lattice.DebugString());
}

TEST_F(BaseJapaneseAnalyzerTest, TimeTest) {
  JapaneseDictionaryBuilder builder;
  ABSL_ASSERT_OK(builder.Add("1", "いち"));

  const auto& analyzer = BuildAnalyzer(builder);

  Lattice lattice;
  ABSL_EXPECT_OK(analyzer.PopulateNodes("15:30", &lattice));
  EXPECT_EQ(
      "15:30 じゅー_1 ご_1 たい_1 さん_0 じゅー_1 0 5 UNK RATIO\n"
      "15:30 じゅー_1 ご_1 じ_0 さん_0 じゅっ_0 ぷん_0 0 5 UNK TIME_OF_DAY_24\n"
      "15:30 ごご_1 さん_0 じ_0 さん_0 じゅっ_0 ぷん_0 0 5 UNK "
      "TIME_OF_DAY_12\n",
      lattice.DebugString());
}

TEST_F(BaseJapaneseAnalyzerTest, LseqTest) {
  JapaneseDictionaryBuilder builder;
  ABSL_ASSERT_OK(builder.Add("1", "いち"));  // dictionary cannot be empty
  const auto& analyzer = BuildAnalyzer(builder);

  Lattice lattice;
  ABSL_EXPECT_OK(analyzer.PopulateNodes("NCIS", &lattice));
  EXPECT_EQ(lattice.DebugString(),
            "NCIS えぬ_1 しー_1 あい_1 えす_1 0 4 UNK LSEQ\n");
}

TEST_F(BaseJapaneseAnalyzerTest, SemioticAndTransliterated) {
  JapaneseDictionaryBuilder builder;
  ABSL_ASSERT_OK(builder.Add("-", "の"));
  ABSL_ASSERT_OK(builder.Add("2", "ふつ"));
  const auto& analyzer = BuildAnalyzer(builder);

  Lattice lattice;
  ABSL_EXPECT_OK(analyzer.PopulateNodes("A100-2", &lattice));
  EXPECT_EQ(lattice.DebugString(),
            "A えー_1 0 1 UNK LSEQ\n"
            "100 ひゃく_2 1 4 UNK INTEGER\n"
            "100 いち_2 ぜろ_1 ぜろ_1 1 4 UNK DIGITS\n"
            "100 いち_2 れー_1 れー_1 1 4 UNK DIGITS_ZERO_REI\n"
            "100 いち_2 まる_0 まる_0 1 4 UNK DIGITS_ZERO_MARU\n"
            "100 わん_1 ぜろ_1 ぜろ_1 1 4 UNK DIGITS_EN\n"
            "100-2 ひゃく_2 たい_1 に_1 1 6 UNK RATIO\n"
            "100-2 ひゃく_2 ねん_0 に_1 がつ_0 1 6 UNK DATE_YM\n"
            "- の 4 5\n"
            "2 ふつ 5 6\n"
            "2 に_1 5 6 UNK INTEGER\n"
            "2 にー_1 5 6 UNK DIGITS\n"
            "2 つー_1 5 6 UNK DIGITS_EN\n");
}

TEST_F(BaseJapaneseAnalyzerTest, GeminateEdgesRemovedAfterAnnotatedInsertions) {
  JapaneseDictionaryBuilder builder;
  ABSL_ASSERT_OK(builder.Add("年", "ねん"));
  ABSL_ASSERT_OK(builder.Add("日", "にち"));

  // Impossible pron before `sil`, edges from it should be removed.
  ABSL_ASSERT_OK(builder.Add("日", "にっ"));

  ABSL_ASSERT_OK(builder.Add("、", "sil-m"));
  const auto& analyzer = BuildAnalyzer(builder);

  AnnotatedSentence sentence;
  {
    // This token won't match the lattice, so a new node should be inserted.
    auto& token = *sentence.add_tokens();
    token.set_surface("69年日");
    token.add_pron_parts()->set_pron("ろくじゅーく");
    token.add_pron_parts()->set_pron("ねん");
    token.add_pron_parts()->set_pron("にち");
    token.set_token_type(Token::COMPOUND);
  }
  {
    auto& token = *sentence.add_tokens();
    token.set_surface("、");
    token.add_pron_parts()->set_pron("sil-m");
  }

  Lattice lattice;
  ABSL_EXPECT_OK(analyzer.PopulateNodes(sentence, &lattice));
  EXPECT_EQ(lattice.DebugString(),
            "69 ろく_2 じゅー_1 きゅー_1 0 2 UNK INVALID INTEGER\n"
            "69 ろく_2 きゅー_1 0 2 UNK INVALID DIGITS\n"
            "69 しっくす_1 ないん_1 0 2 UNK INVALID DIGITS_EN\n"
            "69年日 ろくじゅーく ねん にち 0 4 UNK COMPOUND PARTIAL"
            " ANNOTATION_INSERTED\n"
            "年 ねん 2 3 INVALID\n"
            "日 にち 3 4 INVALID\n"
            "日 にっ 3 4 INVALID\n"
            "、 sil-m 4 5 ANNOTATION_MATCH"
            " <- 日 にち | 69年日 ろくじゅーく ねん にち\n");
  EXPECT_THAT(analyzer.FindBestPath(lattice), Not(IsEmpty()));
}

TEST_F(BaseJapaneseAnalyzerTest,
       GeminateEdgesCleanupDoesNotRemoveAnnotationInsertedNodes) {
  JapaneseDictionaryBuilder builder;
  ABSL_ASSERT_OK(builder.Add("接", "せつ"));
  const auto& analyzer = BuildAnalyzer(builder);

  AnnotatedSentence sentence;
  {
    // This token won't match the lattice, so a new node should be inserted.
    auto& token = *sentence.add_tokens();
    token.set_surface("接");
    // Invalid at the end of a sentence, but should not be removed because it
    // is annotation-inserted.
    token.add_pron_parts()->set_pron("せっ");
  }

  Lattice lattice;
  ABSL_EXPECT_OK(analyzer.PopulateNodes(sentence, &lattice));
  EXPECT_EQ(lattice.DebugString(),
            "接 せつ 0 1 INVALID\n"
            "接 せっ 0 1 UNK ANNOTATION_INSERTED\n");
  EXPECT_THAT(analyzer.FindBestPath(lattice), Not(IsEmpty()));
}

TEST_F(BaseJapaneseAnalyzerTest,
       GeminateEdgesCleanupDoesNotRemoveAnnotationMatchNodes) {
  JapaneseDictionaryBuilder builder;
  ABSL_ASSERT_OK(builder.Add("接", "せつ"));
  ABSL_ASSERT_OK(builder.Add("接", "せっ"));
  const auto& analyzer = BuildAnalyzer(builder);

  AnnotatedSentence sentence;
  {
    // This token won't match the lattice, so a new node should be inserted.
    auto& token = *sentence.add_tokens();
    token.set_surface("接");
    // Invalid at the end of a sentence, but should not be removed because it
    // is annotation-matched.
    token.add_pron_parts()->set_pron("せっ");
  }

  Lattice lattice;
  ABSL_EXPECT_OK(analyzer.PopulateNodes(sentence, &lattice));
  EXPECT_EQ(lattice.DebugString(),
            "接 せっ 0 1 ANNOTATION_MATCH\n"
            "接 せつ 0 1 INVALID\n");
  EXPECT_THAT(analyzer.FindBestPath(lattice), Not(IsEmpty()));
}

TEST_F(BaseJapaneseAnalyzerTest,
       PopulateNodesPlainTextPrunesInvalidGeminateEdges) {
  {
    JapaneseDictionaryBuilder builder;
    ABSL_ASSERT_OK(builder.Add("接", "せつ"));
    ABSL_ASSERT_OK(builder.Add("接", "せっ"));
    ABSL_ASSERT_OK(builder.Add("あ", "あ"));
    const auto& analyzer = BuildAnalyzer(builder);

    Lattice lattice;
    ABSL_ASSERT_OK_AND_ASSIGN(const auto path,
                              analyzer.Analyze("接あ", &lattice, nullptr));
    ASSERT_EQ(path.size(), 2);
    EXPECT_EQ(path[0]->subnodes.front().pron(), "せつ");
    EXPECT_EQ(path[1]->subnodes.front().pron(), "あ");
    EXPECT_EQ(analyzer.NBest(lattice, 2).size(), 1);
  }
  // When a geminate node is the sole candidate at a boundary, PostProcess keeps
  // the edge so the path remains traversable.
  {
    JapaneseDictionaryBuilder builder;
    ABSL_ASSERT_OK(builder.Add("接", "せっ"));
    ABSL_ASSERT_OK(builder.Add("あ", "あ"));
    const auto& analyzer = BuildAnalyzer(builder);

    Lattice lattice;
    ABSL_ASSERT_OK_AND_ASSIGN(const auto path,
                              analyzer.Analyze("接あ", &lattice, nullptr));
    ASSERT_EQ(path.size(), 2);
    EXPECT_EQ(path[0]->subnodes.front().pron(), "せっ");
    EXPECT_EQ(path[1]->subnodes.front().pron(), "あ");
  }
}

}  // namespace
}  // namespace mecari
