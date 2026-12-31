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

#include "mecari/foreign_script/foreign_to_kana/vocabulary/g2p_vocabulary.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/strings/string_view.h"
#include "flatbuffers/buffer.h"
#include "flatbuffers/flatbuffer_builder.h"
#include "flatbuffers/string.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "mecari/foreign_script/foreign_to_kana/tools/g2p_vocabulary_builder.h"
#include "mecari/foreign_script/foreign_to_kana/vocabulary/g2p_vocabulary.lite.fbs.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"
#include "subako_nlp/hamlex/builder/list_offsets_builder.h"
#include "subako_nlp/hamlex/builder/trie_builder.h"

namespace mecari::foreign_to_kana {
namespace {

using ::testing::UnorderedElementsAre;

TEST(G2PVocabularyTest, LoadTrainedModel) {
  flatbuffers::FlatBufferBuilder fbb;
  ABSL_ASSERT_OK_AND_ASSIGN(
      flatbuffers::Offset<G2PVocabularyFb> g2p_vocab_offset,
      tools::BuildG2PVocabularyFb(fbb, {
                                           {"t", {{"t", 1.0f}, {"to", 0.5f}}},
                                           {"e", {{"e", 1.0f}}},
                                           {"s", {{"s", 1.0f}, {"su", 0.25f}}},
                                       }));
  fbb.Finish(g2p_vocab_offset);
  const G2PVocabularyFb* vocab_fb =
      flatbuffers::GetRoot<G2PVocabularyFb>(fbb.GetBufferPointer());
  ABSL_ASSERT_OK_AND_ASSIGN(auto vocab, G2PVocabulary::From(vocab_fb));

  // The builder stores log(p) - log(max_p) for each span's entries.
  // Top-ranked candidates get 0.0; others get a negative value.
  auto to_vector = [](G2PVocabulary::EntriesRange range) {
    std::vector<G2PVocabulary::Entry> result;
    for (const auto& entry : range) {
      result.push_back(entry);
    }
    return result;
  };

  EXPECT_THAT(to_vector(vocab.Lookup("t")),
              UnorderedElementsAre(G2PVocabulary::Entry{.romaji = "t"},
                                   G2PVocabulary::Entry{.romaji = "to"}));
  EXPECT_THAT(to_vector(vocab.Lookup("e")),
              UnorderedElementsAre(G2PVocabulary::Entry{.romaji = "e"}));
  EXPECT_THAT(to_vector(vocab.Lookup("s")),
              UnorderedElementsAre(G2PVocabulary::Entry{.romaji = "s"},
                                   G2PVocabulary::Entry{.romaji = "su"}));
  EXPECT_THAT(to_vector(vocab.Lookup("x")), UnorderedElementsAre());
}

TEST(G2PVocabularyTest, RejectsCorruptTrie) {
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceVectorAlignment(16, sizeof(std::uint8_t), 8);
  const auto bad_trie = fbb.CreateVector(std::vector<std::uint8_t>(16, 0xAB));
  const auto romaji_data = fbb.CreateVector(std::vector<std::uint8_t>{});
  const auto offsets =
      subako_nlp::hamlex::BuildListOffsets({0, 0}).ToFlatBuffer(fbb);
  const auto romaji_table =
      fbb.CreateVectorOfStrings(std::vector<std::string>{});
  fbb.Finish(
      CreateG2PVocabularyFb(fbb, bad_trie, romaji_data, offsets, romaji_table));
  const auto* vocab_fb =
      flatbuffers::GetRoot<G2PVocabularyFb>(fbb.GetBufferPointer());
  EXPECT_THAT(G2PVocabulary::From(vocab_fb),
              absl_testing::StatusIs(absl::StatusCode::kInvalidArgument,
                                     testing::HasSubstr("Marisa")));
}

TEST(G2PVocabularyTest, RejectsInvalidTablesOffsetsAndRomajiIds) {
  subako_nlp::hamlex::TrieBuilder trie_builder;
  trie_builder.Add("a");
  const auto valid_trie = std::move(trie_builder).Build();

  // Missing romaji_table.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto trie_vec = valid_trie.ToFlatBuffer(fbb);
    const auto romaji_data = fbb.CreateVector(std::vector<std::uint8_t>{0});
    const auto offsets =
        subako_nlp::hamlex::BuildListOffsets({0, 1}).ToFlatBuffer(fbb);
    fbb.Finish(CreateG2PVocabularyFb(fbb, trie_vec, romaji_data, offsets,
                                     /*romaji_table=*/0));
    EXPECT_THAT(G2PVocabulary::From(flatbuffers::GetRoot<G2PVocabularyFb>(
                    fbb.GetBufferPointer())),
                absl_testing::StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Offsets shorter than trie.size() + 1.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto trie_vec = valid_trie.ToFlatBuffer(fbb);
    const auto romaji_data = fbb.CreateVector(std::vector<std::uint8_t>{0});
    const auto offsets =
        subako_nlp::hamlex::BuildListOffsets({0}).ToFlatBuffer(fbb);
    const auto table = fbb.CreateVectorOfStrings(std::vector<std::string>{"a"});
    fbb.Finish(
        CreateG2PVocabularyFb(fbb, trie_vec, romaji_data, offsets, table));
    EXPECT_THAT(G2PVocabulary::From(flatbuffers::GetRoot<G2PVocabularyFb>(
                    fbb.GetBufferPointer())),
                absl_testing::StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Offsets max_value exceeds encoded_romaji_data size.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto trie_vec = valid_trie.ToFlatBuffer(fbb);
    const auto romaji_data = fbb.CreateVector(std::vector<std::uint8_t>{0});
    const auto offsets =
        subako_nlp::hamlex::BuildListOffsets({0, 10}).ToFlatBuffer(fbb);
    const auto table = fbb.CreateVectorOfStrings(std::vector<std::string>{"a"});
    fbb.Finish(
        CreateG2PVocabularyFb(fbb, trie_vec, romaji_data, offsets, table));
    EXPECT_THAT(G2PVocabulary::From(flatbuffers::GetRoot<G2PVocabularyFb>(
                    fbb.GetBufferPointer())),
                absl_testing::StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Out-of-range romaji ID rejected by Validate() and safely terminated during
  // iteration.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto trie_vec = valid_trie.ToFlatBuffer(fbb);
    const auto romaji_data = fbb.CreateVector(std::vector<std::uint8_t>{5});
    const auto offsets =
        subako_nlp::hamlex::BuildListOffsets({0, 1}).ToFlatBuffer(fbb);
    const auto table = fbb.CreateVectorOfStrings(std::vector<std::string>{"a"});
    fbb.Finish(
        CreateG2PVocabularyFb(fbb, trie_vec, romaji_data, offsets, table));
    ABSL_ASSERT_OK_AND_ASSIGN(
        const G2PVocabulary vocab,
        G2PVocabulary::From(
            flatbuffers::GetRoot<G2PVocabularyFb>(fbb.GetBufferPointer())));
    EXPECT_THAT(vocab.Validate(),
                absl_testing::StatusIs(absl::StatusCode::kInvalidArgument));
    const auto range = vocab.Lookup("a");
    EXPECT_EQ(range.begin(), range.end());
  }

  // Malformed varint rejected by Validate() and safely terminated during
  // iteration without QCHECK crash.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto trie_vec = valid_trie.ToFlatBuffer(fbb);
    const auto romaji_data = fbb.CreateVector(std::vector<std::uint8_t>{0x80});
    const auto offsets =
        subako_nlp::hamlex::BuildListOffsets({0, 1}).ToFlatBuffer(fbb);
    const auto table = fbb.CreateVectorOfStrings(std::vector<std::string>{"a"});
    fbb.Finish(
        CreateG2PVocabularyFb(fbb, trie_vec, romaji_data, offsets, table));
    ABSL_ASSERT_OK_AND_ASSIGN(
        const G2PVocabulary vocab,
        G2PVocabulary::From(
            flatbuffers::GetRoot<G2PVocabularyFb>(fbb.GetBufferPointer())));
    EXPECT_THAT(vocab.Validate(),
                absl_testing::StatusIs(absl::StatusCode::kInvalidArgument));
    const auto range = vocab.Lookup("a");
    EXPECT_EQ(range.begin(), range.end());
  }

  // Empty romaji_table entry is rejected by Validate() and terminates
  // iteration.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto trie_vec = valid_trie.ToFlatBuffer(fbb);
    const auto romaji_data = fbb.CreateVector(std::vector<std::uint8_t>{0});
    const auto offsets =
        subako_nlp::hamlex::BuildListOffsets({0, 1}).ToFlatBuffer(fbb);
    const auto table = fbb.CreateVectorOfStrings(std::vector<std::string>{""});
    fbb.Finish(
        CreateG2PVocabularyFb(fbb, trie_vec, romaji_data, offsets, table));
    ABSL_ASSERT_OK_AND_ASSIGN(
        const G2PVocabulary vocab,
        G2PVocabulary::From(
            flatbuffers::GetRoot<G2PVocabularyFb>(fbb.GetBufferPointer())));
    EXPECT_THAT(vocab.Validate(),
                absl_testing::StatusIs(absl::StatusCode::kInvalidArgument));
    const auto range = vocab.Lookup("a");
    EXPECT_EQ(range.begin(), range.end());
    EXPECT_TRUE(vocab.GetRomajiString(1).empty());
    EXPECT_TRUE(vocab.GetRomajiString(UINT32_MAX).empty());
  }

  // Empty grapheme key in trie_data must be rejected in From().
  {
    subako_nlp::hamlex::TrieBuilder empty_key_trie_builder;
    empty_key_trie_builder.Add("");
    empty_key_trie_builder.Add("a");
    const auto empty_key_trie = std::move(empty_key_trie_builder).Build();
    flatbuffers::FlatBufferBuilder fbb;
    const auto trie_vec = empty_key_trie.ToFlatBuffer(fbb);
    const auto offsets =
        subako_nlp::hamlex::BuildListOffsets({0, 1, 2}).ToFlatBuffer(fbb);
    const auto encoded = fbb.CreateVector(std::vector<uint8_t>{0, 0});
    const auto romaji_table =
        fbb.CreateVector(std::vector<flatbuffers::Offset<flatbuffers::String>>{
            fbb.CreateString("a")});
    fbb.Finish(
        CreateG2PVocabularyFb(fbb, trie_vec, encoded, offsets, romaji_table));
    const auto* fb =
        flatbuffers::GetRoot<G2PVocabularyFb>(fbb.GetBufferPointer());
    EXPECT_THAT(G2PVocabulary::From(fb),
                absl_testing::StatusIs(absl::StatusCode::kInvalidArgument,
                                       testing::HasSubstr("empty grapheme")));
  }

  // GetRomaji() with an out-of-range ID returns an empty range safely.
  {
    flatbuffers::FlatBufferBuilder fbb;
    ABSL_ASSERT_OK_AND_ASSIGN(
        const auto vocab_offset,
        tools::BuildG2PVocabularyFb(fbb, {{"a", {{"a", 1.0f}}}}));
    fbb.Finish(vocab_offset);
    ABSL_ASSERT_OK_AND_ASSIGN(
        const G2PVocabulary vocab,
        G2PVocabulary::From(
            flatbuffers::GetRoot<G2PVocabularyFb>(fbb.GetBufferPointer())));
    const auto out_of_range = vocab.GetRomaji(vocab.num_spellings());
    EXPECT_EQ(out_of_range.begin(), out_of_range.end());
  }
}

}  // namespace
}  // namespace mecari::foreign_to_kana
