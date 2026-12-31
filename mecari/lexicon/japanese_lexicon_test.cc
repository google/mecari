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

#include "mecari/lexicon/japanese_lexicon.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "absl/log/check.h"
#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/strings/string_view.h"
#include "flatbuffers/buffer.h"
#include "flatbuffers/detached_buffer.h"
#include "flatbuffers/flatbuffer_builder.h"
#include "flatbuffers/stl_emulation.h"
#include "gloop/util/coding/elias_fano/coding.h"
#include "gloop/util/coding/elias_fano/options.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "mecari/corpus.pb.h"
#include "mecari/filesystem.h"
#include "mecari/lexicon/builder/japanese_lexicon_builder.h"
#include "mecari/lexicon/japanese_dictionary_tag.h"
#include "mecari/lexicon/japanese_lexicon_data.h"
#include "mecari/lexicon/japanese_lexicon_data.lite.fbs.h"
#include "mecari/lexicon/japanese_pronunciation_codebook.h"
#include "mecari/lexicon/japanese_pronunciation_list_data.h"
#include "mecari/lexicon/japanese_pronunciation_list_data.lite.fbs.h"
#include "mecari/testing/get_runfiles_dir.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"
#include "subako_nlp/hamlex/builder/list_offsets_builder.h"
#include "subako_nlp/hamlex/builder/shrunk_array_builder.h"
#include "subako_nlp/hamlex/builder/trie_builder.h"
#include "subako_nlp/hamlex/decoders/shrunk_array.lite.fbs.h"
#include "subako_nlp/hamlex/entry_list_trie.lite.fbs.h"

namespace mecari {
namespace {

using ::absl_testing::StatusIs;
using ::testing::ElementsAre;
using ::testing::Eq;
using ::testing::FieldsAre;
using ::testing::HasSubstr;
using ::testing::IsEmpty;
using ::testing::Optional;

mecari::TextDictionary GetBasicDictionary() {
  mecari::TextDictionary dict;
  CHECK_OK(
      filesystem::GetTextProto(::mecari::testing::GetDataDependencyFilepath(
                                   "mecari/mecari/lexicon/testdata/"
                                   "basic_dictionary.textproto"),
                               &dict));
  return dict;
}

JapaneseDictionaryTagMaskType Tags(
    std::initializer_list<JapaneseDictionaryTag> tags) {
  return JapaneseDictionaryTagsMask(tags);
}

TEST(HamlexJapaneseLexiconTest, Basic) {
  ABSL_ASSERT_OK_AND_ASSIGN(const HamlexJapaneseLexicon lexicon,
                            BuildHamlexJapaneseLexicon(GetBasicDictionary()));
  EXPECT_THAT(lexicon["not-in-the-lexicon"], IsEmpty());
  // `ElementsAre` to test iteration over an empty result:
  EXPECT_THAT(lexicon["not-in-the-lexicon"], ElementsAre());

  EXPECT_THAT(lexicon["有鱗"],
              ElementsAre(FieldsAre(
                  ElementsAre(FieldsAre("ゆーりん", ElementsAre(3), "")),
                  Tags({}), Eq(std::nullopt))));
  EXPECT_THAT(lexicon["!"],
              ElementsAre(FieldsAre(
                  ElementsAre(FieldsAre("かんたんふ", ElementsAre(), "")),
                  Tags({JapaneseDictionaryTag::VERBATIM,
                        JapaneseDictionaryTag::EMOJI_CONCISE}),
                  Eq(std::nullopt))));

  EXPECT_THAT(lexicon["NHK"],
              ElementsAre(FieldsAre(
                  ElementsAre(FieldsAre("えぬえちけー", ElementsAre(5), "")),
                  Tags({}), Eq(std::nullopt))));

  EXPECT_THAT(lexicon["R・マドリード"],
              ElementsAre(FieldsAre(
                  ElementsAre(FieldsAre("れある", ElementsAre(0), ""),
                              FieldsAre("まどりーど", ElementsAre(3), "")),
                  Tags({}), Eq(std::nullopt))));

  EXPECT_THAT(
      lexicon["special"],
      ElementsAre(FieldsAre(ElementsAre(FieldsAre("sil-s", ElementsAre(), ""),
                                        FieldsAre("∅", ElementsAre(), ""),
                                        FieldsAre("sil-m", ElementsAre(), ""),
                                        FieldsAre("sil-l", ElementsAre(), "")),
                            Tags({}), Eq(std::nullopt))));

  EXPECT_TRUE(lexicon.Contains("有鱗", "ゆーりん"));
  EXPECT_FALSE(lexicon.Contains("unknown", "ゆーりん"));
  EXPECT_FALSE(lexicon.Contains("有鱗", "ゆ"));

  // This entry has 2 pron parts. The `Contains` method should
  // return false when only the first pron part matches.
  EXPECT_FALSE(lexicon.Contains("R・マドリード", "れある"));

  EXPECT_THAT(
      lexicon.PredictiveSearch("日"),
      ElementsAre(
          FieldsAre(
              "日",
              ElementsAre(
                  FieldsAre(ElementsAre(FieldsAre("ひ", ElementsAre(0, 1), "")),
                            Tags({}), Eq(std::nullopt)),
                  FieldsAre(ElementsAre(FieldsAre("にち", ElementsAre(1), "")),
                            Tags({}), Eq(std::nullopt)))),
          FieldsAre("日曜日", ElementsAre(FieldsAre(
                                  ElementsAre(FieldsAre("にちよーび",
                                                        ElementsAre(3), "")),
                                  Tags({}), Eq(std::nullopt))))));

  EXPECT_THAT(
      lexicon.PrefixSearch("日曜日a"),
      ElementsAre(
          FieldsAre(
              "日",
              ElementsAre(
                  FieldsAre(ElementsAre(FieldsAre("ひ", ElementsAre(0, 1), "")),
                            Tags({}), Eq(std::nullopt)),
                  FieldsAre(ElementsAre(FieldsAre("にち", ElementsAre(1), "")),
                            Tags({}), Eq(std::nullopt)))),
          FieldsAre("日曜日", ElementsAre(FieldsAre(
                                  ElementsAre(FieldsAre("にちよーび",
                                                        ElementsAre(3), "")),
                                  Tags({}), Eq(std::nullopt))))));

  EXPECT_THAT(lexicon["17"],
              ElementsAre(FieldsAre(
                  ElementsAre(FieldsAre("じゅー", ElementsAre(1), "十"),
                              FieldsAre("しち", ElementsAre(2), "七")),
                  Tags({}), Eq(std::nullopt))));

  EXPECT_EQ(lexicon.size(), 8);
}

TEST(HamlexJapaneseLexiconTest, UseReading) {
  ABSL_ASSERT_OK_AND_ASSIGN(
      const HamlexJapaneseLexicon lexicon,
      BuildHamlexJapaneseLexicon(GetBasicDictionary(),
                                 /*use_reading_instead_of_pron=*/true));
  EXPECT_THAT(lexicon["有鱗"],
              ElementsAre(FieldsAre(
                  ElementsAre(FieldsAre("ゆうりん", ElementsAre(3), "")),
                  Tags({}), Eq(std::nullopt))));
  EXPECT_THAT(lexicon["!"],
              ElementsAre(FieldsAre(
                  ElementsAre(FieldsAre("かんたんふ", ElementsAre(), "")),
                  Tags({JapaneseDictionaryTag::VERBATIM,
                        JapaneseDictionaryTag::EMOJI_CONCISE}),
                  Eq(std::nullopt))));
}

TEST(HamlexJapaneseLexiconTest, FromString) {
  flatbuffers::FlatBufferBuilder fbb;
  ABSL_ASSERT_OK_AND_ASSIGN(
      const flatbuffers::Offset<HamlexJapaneseLexiconDataFb> data,
      CompileJapaneseLexicon(fbb, GetBasicDictionary()));
  fbb.Finish(data);
  absl::string_view data_str_view{
      reinterpret_cast<const char*>(fbb.GetBufferPointer()), fbb.GetSize()};
  {
    ABSL_ASSERT_OK_AND_ASSIGN(
        const auto lexicon,
        HamlexJapaneseLexicon::From(std::string(data_str_view)));
    EXPECT_TRUE(lexicon.Contains("日", "にち"));
  }
  {
    ABSL_ASSERT_OK_AND_ASSIGN(
        const auto lexicon, HamlexJapaneseLexicon::From(
                                std::make_unique<std::string>(data_str_view)));
    EXPECT_TRUE(lexicon.Contains("日", "にち"));
  }
}

TEST(HamlexJapaneseLexiconTest, QueryResults) {
  ABSL_ASSERT_OK_AND_ASSIGN(const HamlexJapaneseLexicon lexicon,
                            BuildHamlexJapaneseLexicon(GetBasicDictionary()));
  const HamlexJapaneseLexicon::QueryResults results =
      lexicon.PredictiveSearch("日");

  EXPECT_FALSE(results.empty());
  EXPECT_EQ(results.size(), 2);

  HamlexJapaneseLexicon::Iterator it = results.begin();
  EXPECT_EQ((*(it++)).spelling, "日");  // `it++` returns a `ValueProxy`.
  EXPECT_EQ((*it).spelling, "日曜日");
  EXPECT_EQ((*(*it).entries.begin()).pronunciation.size(), 1);

  std::ostringstream os;
  os << results;
  EXPECT_EQ(
      os.str(),
      R"(spelling: "日" entries: [ { pron_parts { pron: "ひ" lex_accent_type: [0, 1] } }, { pron_parts { pron: "にち" lex_accent_type: 1 } }]
spelling: "日曜日" entries: [ { pron_parts { pron: "にちよーび" lex_accent_type: 3 } }])");
}

TEST(HamlexJapaneseLexiconTest, WithMecabContextInfo) {
  ABSL_ASSERT_OK_AND_ASSIGN(
      const HamlexJapaneseLexicon lexicon,
      BuildHamlexJapaneseLexicon(GetBasicDictionary(),
                                 /*use_reading_instead_of_pron=*/false,
                                 /*populate_mecab_context_info=*/true));
  EXPECT_THAT(lexicon["有鱗"],
              ElementsAre(FieldsAre(
                  ElementsAre(FieldsAre("ゆーりん", ElementsAre(3), "")),
                  Tags({}), Eq(std::nullopt))));
  EXPECT_THAT(lexicon["!"],
              ElementsAre(FieldsAre(
                  ElementsAre(FieldsAre("かんたんふ", ElementsAre(), "")),
                  Tags({JapaneseDictionaryTag::VERBATIM,
                        JapaneseDictionaryTag::EMOJI_CONCISE}),
                  Eq(std::nullopt))));
  EXPECT_THAT(lexicon["NHK"],
              ElementsAre(FieldsAre(
                  ElementsAre(FieldsAre("えぬえちけー", ElementsAre(5), "")),
                  Tags({}), Optional(FieldsAre(-3056, 14808, 7378)))));
}

TEST(HamlexJapaneseLexiconTest, Empty) {
  ABSL_ASSERT_OK_AND_ASSIGN(
      const HamlexJapaneseLexicon lexicon,
      BuildHamlexJapaneseLexicon(mecari::TextDictionary::default_instance()));
  EXPECT_THAT(lexicon["a"], IsEmpty());
}

TEST(HamlexJapaneseLexiconTest, EmptyLexiconWithNullPronunciationDataSucceeds) {
  flatbuffers::FlatBufferBuilder fbb;
  ABSL_ASSERT_OK_AND_ASSIGN(
      const flatbuffers::Offset<HamlexJapaneseLexiconDataFb> offset,
      CompileJapaneseLexicon(fbb, mecari::TextDictionary::default_instance()));
  fbb.Finish(offset);
  const auto* root =
      flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(fbb.GetBufferPointer());
  ASSERT_EQ(root->pronunciation_data(), nullptr);
  ABSL_ASSERT_OK_AND_ASSIGN(const HamlexJapaneseLexicon lexicon,
                            HamlexJapaneseLexicon::From(root));
  EXPECT_EQ(lexicon.size(), 0);
  EXPECT_THAT(lexicon["日"], IsEmpty());
}

TEST(HamlexJapaneseLexiconTest, SingleSpellingWithNullShrunkArraySucceeds) {
  mecari::TextDictionary dict;
  mecari::Token& entry = *dict.add_entries();
  entry.set_surface("日");
  entry.add_pron_parts()->set_pron("にち");

  flatbuffers::FlatBufferBuilder fbb;
  ABSL_ASSERT_OK_AND_ASSIGN(
      const flatbuffers::Offset<HamlexJapaneseLexiconDataFb> offset,
      CompileJapaneseLexicon(fbb, dict));
  fbb.Finish(offset);
  const auto* root =
      flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(fbb.GetBufferPointer());
  ASSERT_NE(root->pronunciation_data(), nullptr);
  ASSERT_NE(root->pronunciation_data()->spelling_to_trie_index(), nullptr);
  ASSERT_EQ(root->pronunciation_data()->spelling_to_trie_index()->array(),
            nullptr);

  ABSL_ASSERT_OK_AND_ASSIGN(const HamlexJapaneseLexicon lexicon,
                            HamlexJapaneseLexicon::From(root));
  EXPECT_EQ(lexicon.size(), 1);
  EXPECT_TRUE(lexicon.Contains("日", "にち"));
}

TEST(HamlexJapaneseLexiconTest, RejectsNullPointers) {
  EXPECT_THAT(HamlexJapaneseLexicon::From(
                  static_cast<const HamlexJapaneseLexiconDataFb*>(nullptr)),
              StatusIs(absl::StatusCode::kInvalidArgument));
  EXPECT_THAT(
      HamlexJapaneseLexicon::From(std::unique_ptr<std::string>(nullptr)),
      StatusIs(absl::StatusCode::kInvalidArgument));
  EXPECT_THAT(HamlexJapaneseLexiconData::From(
                  static_cast<const HamlexJapaneseLexiconDataFb*>(nullptr)),
              StatusIs(absl::StatusCode::kInvalidArgument));
  EXPECT_THAT(JapanesePronunciationListData::From(nullptr),
              StatusIs(absl::StatusCode::kInvalidArgument));
}

TEST(HamlexJapaneseLexiconTest, RejectsInvalidRawBuffers) {
  EXPECT_THAT(HamlexJapaneseLexicon::From(std::string("")),
              StatusIs(absl::StatusCode::kInvalidArgument));
  EXPECT_THAT(HamlexJapaneseLexicon::From(std::string("not-a-flatbuffer")),
              StatusIs(absl::StatusCode::kInvalidArgument));
  EXPECT_THAT(
      HamlexJapaneseLexicon::From(std::make_unique<std::string>("truncated")),
      StatusIs(absl::StatusCode::kInvalidArgument));
  EXPECT_THAT(HamlexJapaneseLexicon::From(flatbuffers::DetachedBuffer()),
              StatusIs(absl::StatusCode::kInvalidArgument));
  EXPECT_THAT(HamlexJapaneseLexiconData::From(absl::string_view("bad")),
              StatusIs(absl::StatusCode::kInvalidArgument));

  // Mid-buffer truncation of a valid compiled lexicon.
  flatbuffers::FlatBufferBuilder fbb;
  ABSL_ASSERT_OK_AND_ASSIGN(
      const flatbuffers::Offset<HamlexJapaneseLexiconDataFb> offset,
      CompileJapaneseLexicon(fbb, GetBasicDictionary()));
  fbb.Finish(offset);
  const std::string truncated(
      reinterpret_cast<const char*>(fbb.GetBufferPointer()), fbb.GetSize() / 2);
  EXPECT_THAT(HamlexJapaneseLexiconData::From(absl::string_view(truncated)),
              StatusIs(absl::StatusCode::kInvalidArgument));
}

TEST(HamlexJapaneseLexiconTest, RejectsMissingEntryListTrieAndVectors) {
  subako_nlp::hamlex::TrieBuilder trie_builder;
  trie_builder.Add("日");
  const subako_nlp::hamlex::TrieBuilderResult valid_trie =
      std::move(trie_builder).Build();

  // Missing entry_list_trie.
  {
    flatbuffers::FlatBufferBuilder fbb;
    fbb.Finish(CreateHamlexJapaneseLexiconDataFb(fbb));
    const auto* root = flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(
        fbb.GetBufferPointer());
    EXPECT_THAT(HamlexJapaneseLexiconData::From(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Missing trie_data.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto data_vec = fbb.CreateVector(std::vector<uint8_t>{});
    const auto offsets_vec = fbb.CreateVector(std::vector<uint8_t>{0});
    const auto elt = subako_nlp::hamlex::CreateEntryListTrieFb(
        fbb, /*trie_data=*/0, data_vec, offsets_vec);
    fbb.Finish(CreateHamlexJapaneseLexiconDataFb(fbb, elt));
    const auto* root = flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(
        fbb.GetBufferPointer());
    EXPECT_THAT(HamlexJapaneseLexiconData::From(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Empty trie_data.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto empty_trie = fbb.CreateVector(std::vector<uint8_t>{});
    const auto data_vec = fbb.CreateVector(std::vector<uint8_t>{});
    const auto offsets_vec = fbb.CreateVector(std::vector<uint8_t>{0});
    const auto elt = subako_nlp::hamlex::CreateEntryListTrieFb(
        fbb, empty_trie, data_vec, offsets_vec);
    fbb.Finish(CreateHamlexJapaneseLexiconDataFb(fbb, elt));
    const auto* root = flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(
        fbb.GetBufferPointer());
    EXPECT_THAT(HamlexJapaneseLexiconData::From(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Missing entry_list_data.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto trie_vec = valid_trie.ToFlatBuffer(fbb);
    const auto offsets_vec = fbb.CreateVector(std::vector<uint8_t>{0});
    const auto elt = subako_nlp::hamlex::CreateEntryListTrieFb(
        fbb, trie_vec, /*entry_list_data=*/0, offsets_vec);
    fbb.Finish(CreateHamlexJapaneseLexiconDataFb(fbb, elt));
    const auto* root = flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(
        fbb.GetBufferPointer());
    EXPECT_THAT(HamlexJapaneseLexiconData::From(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Missing entry_list_offsets.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto trie_vec = valid_trie.ToFlatBuffer(fbb);
    const auto data_vec = fbb.CreateVector(std::vector<uint8_t>{});
    const auto elt = subako_nlp::hamlex::CreateEntryListTrieFb(
        fbb, trie_vec, data_vec, /*entry_list_offsets=*/0);
    fbb.Finish(CreateHamlexJapaneseLexiconDataFb(fbb, elt));
    const auto* root = flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(
        fbb.GetBufferPointer());
    EXPECT_THAT(HamlexJapaneseLexiconData::From(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }
}

TEST(HamlexJapaneseLexiconTest,
     RejectsMissingPronunciationDataForNonEmptyLexicon) {
  flatbuffers::FlatBufferBuilder valid_fbb;
  ABSL_ASSERT_OK_AND_ASSIGN(
      const flatbuffers::Offset<HamlexJapaneseLexiconDataFb> valid_offset,
      CompileJapaneseLexicon(valid_fbb, GetBasicDictionary()));
  valid_fbb.Finish(valid_offset);
  const auto* valid_root = flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(
      valid_fbb.GetBufferPointer());
  const auto* valid_elt = valid_root->entry_list_trie();
  ASSERT_NE(valid_elt, nullptr);

  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceVectorAlignment(valid_elt->trie_data()->size(), sizeof(uint8_t), 8);
  const auto trie_vec = fbb.CreateVector(valid_elt->trie_data()->data(),
                                         valid_elt->trie_data()->size());
  const auto data_vec = fbb.CreateVector(valid_elt->entry_list_data()->data(),
                                         valid_elt->entry_list_data()->size());
  fbb.ForceVectorAlignment(valid_elt->entry_list_offsets()->size(),
                           sizeof(uint8_t), 8);
  const auto offsets_vec =
      fbb.CreateVector(valid_elt->entry_list_offsets()->data(),
                       valid_elt->entry_list_offsets()->size());
  const auto elt = subako_nlp::hamlex::CreateEntryListTrieFb(
      fbb, trie_vec, data_vec, offsets_vec);
  fbb.Finish(CreateHamlexJapaneseLexiconDataFb(fbb, elt,
                                               /*pronunciation_data=*/0));

  const auto* root =
      flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(fbb.GetBufferPointer());
  EXPECT_THAT(HamlexJapaneseLexicon::From(root),
              StatusIs(absl::StatusCode::kInvalidArgument));
}

TEST(JapanesePronunciationListDataTest, RejectsMissingSubtables) {
  subako_nlp::hamlex::TrieBuilder trie_builder;
  trie_builder.Add("にち");
  const subako_nlp::hamlex::TrieBuilderResult valid_trie =
      std::move(trie_builder).Build();

  // Missing trie.
  {
    flatbuffers::FlatBufferBuilder fbb;
    subako_nlp::hamlex::ShrunkArrayFbKey zero_key;
    const auto shrunk = subako_nlp::hamlex::CreateShrunkArrayFb(fbb, &zero_key);
    fbb.Finish(CreateJapanesePronunciationListDataFb(fbb, /*trie=*/0, shrunk));
    const auto* root = flatbuffers::GetRoot<JapanesePronunciationListDataFb>(
        fbb.GetBufferPointer());
    EXPECT_THAT(JapanesePronunciationListData::From(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Empty trie.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto empty_trie = fbb.CreateVector(std::vector<uint8_t>{});
    subako_nlp::hamlex::ShrunkArrayFbKey zero_key;
    const auto shrunk = subako_nlp::hamlex::CreateShrunkArrayFb(fbb, &zero_key);
    fbb.Finish(CreateJapanesePronunciationListDataFb(fbb, empty_trie, shrunk));
    const auto* root = flatbuffers::GetRoot<JapanesePronunciationListDataFb>(
        fbb.GetBufferPointer());
    EXPECT_THAT(JapanesePronunciationListData::From(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Missing spelling_to_trie_index.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto trie_vec = valid_trie.ToFlatBuffer(fbb);
    fbb.Finish(CreateJapanesePronunciationListDataFb(
        fbb, trie_vec, /*spelling_to_trie_index=*/0));
    const auto* root = flatbuffers::GetRoot<JapanesePronunciationListDataFb>(
        fbb.GetBufferPointer());
    EXPECT_THAT(JapanesePronunciationListData::From(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Missing spelling_to_trie_index->key.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto trie_vec = valid_trie.ToFlatBuffer(fbb);
    const auto array_vec = fbb.CreateVector(std::vector<uint8_t>(8, 0));
    const auto shrunk = subako_nlp::hamlex::CreateShrunkArrayFb(
        fbb, /*key=*/nullptr, array_vec);
    fbb.Finish(CreateJapanesePronunciationListDataFb(fbb, trie_vec, shrunk));
    const auto* root = flatbuffers::GetRoot<JapanesePronunciationListDataFb>(
        fbb.GetBufferPointer());
    EXPECT_THAT(JapanesePronunciationListData::From(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Non-zero decode key with null array.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto trie_vec = valid_trie.ToFlatBuffer(fbb);
    uint8_t nonzero_key_bytes[16] = {};
    nonzero_key_bytes[0] = 1;
    const subako_nlp::hamlex::ShrunkArrayFbKey nonzero_key(
        flatbuffers::make_span(nonzero_key_bytes));
    const auto shrunk =
        subako_nlp::hamlex::CreateShrunkArrayFb(fbb, &nonzero_key, /*array=*/0);
    fbb.Finish(CreateJapanesePronunciationListDataFb(fbb, trie_vec, shrunk));
    const auto* root = flatbuffers::GetRoot<JapanesePronunciationListDataFb>(
        fbb.GetBufferPointer());
    EXPECT_THAT(JapanesePronunciationListData::From(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Non-zero decode key with empty array.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto trie_vec = valid_trie.ToFlatBuffer(fbb);
    uint8_t nonzero_key_bytes[16] = {};
    nonzero_key_bytes[0] = 1;
    const subako_nlp::hamlex::ShrunkArrayFbKey nonzero_key(
        flatbuffers::make_span(nonzero_key_bytes));
    const auto empty_array = fbb.CreateVector(std::vector<uint8_t>{});
    const auto shrunk =
        subako_nlp::hamlex::CreateShrunkArrayFb(fbb, &nonzero_key, empty_array);
    fbb.Finish(CreateJapanesePronunciationListDataFb(fbb, trie_vec, shrunk));
    const auto* root = flatbuffers::GetRoot<JapanesePronunciationListDataFb>(
        fbb.GetBufferPointer());
    EXPECT_THAT(JapanesePronunciationListData::From(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }
}

TEST(HamlexJapaneseLexiconTest, RejectsMisalignedTrieData) {
  flatbuffers::FlatBufferBuilder fbb;
  ABSL_ASSERT_OK_AND_ASSIGN(
      const flatbuffers::Offset<HamlexJapaneseLexiconDataFb> offset,
      CompileJapaneseLexicon(fbb, GetBasicDictionary()));
  fbb.Finish(offset);

  // 1-byte unaligned raw buffer is rejected before dereferencing the root.
  {
    std::string shifted(fbb.GetSize() + 1, '\0');
    shifted.replace(1, fbb.GetSize(),
                    reinterpret_cast<const char*>(fbb.GetBufferPointer()),
                    fbb.GetSize());
    EXPECT_THAT(
        HamlexJapaneseLexiconData::From(absl::string_view(shifted).substr(1)),
        StatusIs(absl::StatusCode::kInvalidArgument));
  }

#ifndef __ANDROID__
  // 4-byte aligned buffer passes FlatBuffer verification, but leaves 8-byte
  // trie_data misaligned on non-Android platforms.
  {
    std::vector<uint64_t> storage((fbb.GetSize() + 4 + 7) / 8, 0);
    char* unaligned_base = reinterpret_cast<char*>(storage.data()) + 4;
    std::copy(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize(),
              reinterpret_cast<uint8_t*>(unaligned_base));
    EXPECT_THAT(HamlexJapaneseLexiconData::From(
                    absl::string_view(unaligned_base, fbb.GetSize())),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }
#endif
}

#ifndef __ANDROID__
TEST(JapanesePronunciationListDataTest, RejectsMisalignedTrieData) {
  subako_nlp::hamlex::TrieBuilder trie_builder;
  trie_builder.Add("にち");
  const subako_nlp::hamlex::TrieBuilderResult valid_trie =
      std::move(trie_builder).Build();
  flatbuffers::FlatBufferBuilder fbb;
  const auto trie_vec = valid_trie.ToFlatBuffer(fbb);
  subako_nlp::hamlex::ShrunkArrayFbKey zero_key;
  const auto shrunk = subako_nlp::hamlex::CreateShrunkArrayFb(fbb, &zero_key);
  fbb.Finish(CreateJapanesePronunciationListDataFb(fbb, trie_vec, shrunk));

  std::vector<uint64_t> storage((fbb.GetSize() + 4 + 7) / 8, 0);
  uint8_t* unaligned_base = reinterpret_cast<uint8_t*>(storage.data()) + 4;
  std::copy(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize(),
            unaligned_base);
  const auto* root =
      flatbuffers::GetRoot<JapanesePronunciationListDataFb>(unaligned_base);
  EXPECT_THAT(JapanesePronunciationListData::From(root),
              StatusIs(absl::StatusCode::kInvalidArgument));
}
#endif

TEST(HamlexJapaneseLexiconTest, RejectsInvalidEntryListOffsets) {
  subako_nlp::hamlex::TrieBuilder trie_builder;
  trie_builder.Add("日");
  const subako_nlp::hamlex::TrieBuilderResult valid_trie =
      std::move(trie_builder).Build();

  auto build_pron_data = [&](flatbuffers::FlatBufferBuilder& fbb) {
    subako_nlp::hamlex::TrieBuilder pron_trie_builder;
    pron_trie_builder.Add("にち");
    const auto pron_trie = std::move(pron_trie_builder).Build();
    subako_nlp::hamlex::ShrunkArrayFbKey zero_key;
    const auto shrunk = subako_nlp::hamlex::CreateShrunkArrayFb(fbb, &zero_key);
    return CreateJapanesePronunciationListDataFb(
        fbb, pron_trie.ToFlatBuffer(fbb), shrunk);
  };

  // Corrupt Elias-Fano bytes.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto trie_vec = valid_trie.ToFlatBuffer(fbb);
    const auto data_vec = fbb.CreateVector(std::vector<uint8_t>{});
    const auto bad_offsets = fbb.CreateVector(std::vector<uint8_t>{0xFF, 0xFF});
    const auto elt = subako_nlp::hamlex::CreateEntryListTrieFb(
        fbb, trie_vec, data_vec, bad_offsets);
    fbb.Finish(
        CreateHamlexJapaneseLexiconDataFb(fbb, elt, build_pron_data(fbb)));
    const auto* root = flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(
        fbb.GetBufferPointer());
    EXPECT_THAT(HamlexJapaneseLexiconData::From(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Valid Elias-Fano stream with fewer offsets than trie.size() + 1.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto trie_vec = valid_trie.ToFlatBuffer(fbb);
    const auto data_vec = fbb.CreateVector(std::vector<uint8_t>{});
    const auto short_offsets =
        subako_nlp::hamlex::BuildListOffsets({0}).ToFlatBuffer(fbb);
    const auto elt = subako_nlp::hamlex::CreateEntryListTrieFb(
        fbb, trie_vec, data_vec, short_offsets);
    fbb.Finish(
        CreateHamlexJapaneseLexiconDataFb(fbb, elt, build_pron_data(fbb)));
    const auto* root = flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(
        fbb.GetBufferPointer());
    EXPECT_THAT(HamlexJapaneseLexiconData::From(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Valid Elias-Fano stream whose max_value exceeds entry_list_data size.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto trie_vec = valid_trie.ToFlatBuffer(fbb);
    const auto data_vec = fbb.CreateVector(std::vector<uint8_t>{0, 1});
    const auto oob_offsets =
        subako_nlp::hamlex::BuildListOffsets({0, 10}).ToFlatBuffer(fbb);
    const auto elt = subako_nlp::hamlex::CreateEntryListTrieFb(
        fbb, trie_vec, data_vec, oob_offsets);
    fbb.Finish(
        CreateHamlexJapaneseLexiconDataFb(fbb, elt, build_pron_data(fbb)));
    const auto* root = flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(
        fbb.GetBufferPointer());
    EXPECT_THAT(HamlexJapaneseLexiconData::From(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Unsupported Elias-Fano version (version 1) is rejected without hitting
  // MakeL2's version DCHECK.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto trie_vec = valid_trie.ToFlatBuffer(fbb);
    const auto data_vec = fbb.CreateVector(std::vector<uint8_t>{0, 1});
    // Version 1 header: version=1, index=0, size=2, max_value=0, plus padding.
    fbb.ForceVectorAlignment(16, sizeof(uint8_t), 8);
    const auto v1_offsets = fbb.CreateVector(
        std::vector<uint8_t>{1, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0});
    const auto elt = subako_nlp::hamlex::CreateEntryListTrieFb(
        fbb, trie_vec, data_vec, v1_offsets);
    fbb.Finish(
        CreateHamlexJapaneseLexiconDataFb(fbb, elt, build_pron_data(fbb)));
    const auto* root = flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(
        fbb.GetBufferPointer());
    EXPECT_THAT(HamlexJapaneseLexiconData::From(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Unknown Elias-Fano index flags are rejected in kBasic (requires bits > 64
  // so Options::indexes() does not clear index flags for tiny arrays).
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto trie_vec = valid_trie.ToFlatBuffer(fbb);
    const auto data_vec = fbb.CreateVector(std::vector<uint8_t>(100, 0));
    // version=3, index=0x7F, size=65, max_value=0, width=0.
    const auto bad_index_offsets = fbb.CreateVector(std::vector<uint8_t>{
        3, 0x7F, 65, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0,    0,  0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0});
    const auto elt = subako_nlp::hamlex::CreateEntryListTrieFb(
        fbb, trie_vec, data_vec, bad_index_offsets);
    fbb.Finish(
        CreateHamlexJapaneseLexiconDataFb(fbb, elt, build_pron_data(fbb)));
    const auto* root = flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(
        fbb.GetBufferPointer());
    EXPECT_THAT(HamlexJapaneseLexiconData::From(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Valid v3 Elias-Fano header (5 bytes) truncated before its body is rejected
  // in kBasic.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto trie_vec = valid_trie.ToFlatBuffer(fbb);
    const auto data_vec = fbb.CreateVector(std::vector<uint8_t>{0, 1});
    // version=3, index=1, size=2, max_value=1, width=0 (no payload bytes).
    const auto truncated_offsets =
        fbb.CreateVector(std::vector<uint8_t>{3, 1, 2, 1, 0});
    const auto elt = subako_nlp::hamlex::CreateEntryListTrieFb(
        fbb, trie_vec, data_vec, truncated_offsets);
    fbb.Finish(
        CreateHamlexJapaneseLexiconDataFb(fbb, elt, build_pron_data(fbb)));
    const auto* root = flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(
        fbb.GetBufferPointer());
    EXPECT_THAT(HamlexJapaneseLexiconData::From(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Crafted v3 header claiming UINT32_MAX elements on a tiny buffer is rejected
  // before Decoder::Make without overflow or OOB pointer arithmetic.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto trie_vec = valid_trie.ToFlatBuffer(fbb);
    const auto data_vec = fbb.CreateVector(std::vector<uint8_t>{0, 1});
    // version=3, index=1, size=UINT32_MAX, max_value=0, width=0.
    const auto huge_count_offsets = fbb.CreateVector(
        std::vector<uint8_t>{3, 1, 0xFF, 0xFF, 0xFF, 0xFF, 0x0F, 0, 0});
    const auto elt = subako_nlp::hamlex::CreateEntryListTrieFb(
        fbb, trie_vec, data_vec, huge_count_offsets);
    fbb.Finish(
        CreateHamlexJapaneseLexiconDataFb(fbb, elt, build_pron_data(fbb)));
    const auto* root = flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(
        fbb.GetBufferPointer());
    EXPECT_THAT(HamlexJapaneseLexiconData::From(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }
}

TEST(HamlexJapaneseLexiconTest,
     RejectsZeroKeyPronunciationTrieAndOutOfRangeIndices) {
  subako_nlp::hamlex::TrieBuilder empty_trie_builder;
  const subako_nlp::hamlex::TrieBuilderResult zero_key_trie =
      std::move(empty_trie_builder).Build();

  // Valid 0-key Marisa trie in pronunciation_data is rejected.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto trie_vec = zero_key_trie.ToFlatBuffer(fbb);
    subako_nlp::hamlex::ShrunkArrayFbKey zero_key;
    const auto shrunk = subako_nlp::hamlex::CreateShrunkArrayFb(fbb, &zero_key);
    fbb.Finish(CreateJapanesePronunciationListDataFb(fbb, trie_vec, shrunk));
    const auto* root = flatbuffers::GetRoot<JapanesePronunciationListDataFb>(
        fbb.GetBufferPointer());
    EXPECT_THAT(JapanesePronunciationListData::From(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Non-empty lexicon whose spelling_to_trie_index points past pronunciation
  // trie size is rejected under full validation.
  {
    subako_nlp::hamlex::TrieBuilder spelling_trie_builder;
    spelling_trie_builder.Add("日");
    const auto spelling_trie = std::move(spelling_trie_builder).Build();
    subako_nlp::hamlex::TrieBuilder pron_trie_builder;
    pron_trie_builder.Add("にち");
    const auto pron_trie = std::move(pron_trie_builder).Build();

    flatbuffers::FlatBufferBuilder fbb;
    const auto trie_vec = spelling_trie.ToFlatBuffer(fbb);
    const auto data_vec = fbb.CreateVector(std::vector<uint8_t>{});
    const auto offsets_vec =
        subako_nlp::hamlex::BuildListOffsets({0, 0}).ToFlatBuffer(fbb);
    const auto elt = subako_nlp::hamlex::CreateEntryListTrieFb(
        fbb, trie_vec, data_vec, offsets_vec);
    const std::vector<uint64_t> bad_indices = {5};
    const auto shrunk =
        subako_nlp::hamlex::BuildShrunkArrayFlatBuffer(fbb, bad_indices);
    const auto pron_data = CreateJapanesePronunciationListDataFb(
        fbb, pron_trie.ToFlatBuffer(fbb), shrunk);
    fbb.Finish(CreateHamlexJapaneseLexiconDataFb(fbb, elt, pron_data));
    const auto* root = flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(
        fbb.GetBufferPointer());
    ABSL_ASSERT_OK_AND_ASSIGN(const HamlexJapaneseLexiconData lexicon_data,
                              HamlexJapaneseLexiconData::From(root));
    EXPECT_THAT(lexicon_data.Validate(),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }
}

TEST(HamlexJapaneseLexiconTest, FullValidationSucceedsOnValidDictionary) {
  flatbuffers::FlatBufferBuilder fbb;
  ABSL_ASSERT_OK_AND_ASSIGN(
      const flatbuffers::Offset<HamlexJapaneseLexiconDataFb> offset,
      CompileJapaneseLexicon(fbb, GetBasicDictionary(),
                             /*use_reading_instead_of_pron=*/false,
                             /*populate_mecab_context_info=*/true));
  fbb.Finish(offset);
  const auto* root =
      flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(fbb.GetBufferPointer());
  ABSL_ASSERT_OK_AND_ASSIGN(const HamlexJapaneseLexicon lexicon,
                            HamlexJapaneseLexicon::From(root));
  ABSL_EXPECT_OK(lexicon.Validate());
  EXPECT_EQ(lexicon.size(), 8);
  EXPECT_TRUE(lexicon.Contains("日", "にち"));
}

TEST(HamlexJapaneseLexiconTest,
     FullValidationSucceedsWithDeduplicatingReferences) {
  mecari::TextDictionary dict;
  for (const absl::string_view surface : {"あ", "い"}) {
    mecari::Token& entry = *dict.add_entries();
    entry.set_surface(surface);
    entry.add_pron_parts()->set_pron(surface);
    entry.set_cost(100);
    entry.set_lid(10);
    entry.set_rid(20);
  }
  flatbuffers::FlatBufferBuilder fbb;
  ABSL_ASSERT_OK_AND_ASSIGN(
      const flatbuffers::Offset<HamlexJapaneseLexiconDataFb> offset,
      CompileJapaneseLexicon(fbb, dict, /*use_reading_instead_of_pron=*/false,
                             /*populate_mecab_context_info=*/true));
  fbb.Finish(offset);
  const auto* root =
      flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(fbb.GetBufferPointer());
  ABSL_ASSERT_OK_AND_ASSIGN(const HamlexJapaneseLexicon lexicon,
                            HamlexJapaneseLexicon::From(root));
  ABSL_EXPECT_OK(lexicon.Validate());
  EXPECT_EQ(lexicon.size(), 2);
  EXPECT_THAT(
      lexicon["あ"],
      ElementsAre(FieldsAre(ElementsAre(FieldsAre("あ", ElementsAre(), "")),
                            Tags({}), Optional(FieldsAre(100, 10, 20)))));
  EXPECT_THAT(
      lexicon["い"],
      ElementsAre(FieldsAre(ElementsAre(FieldsAre("い", ElementsAre(), "")),
                            Tags({}), Optional(FieldsAre(100, 10, 20)))));
}

TEST(HamlexJapaneseLexiconTest, RejectsMalformedEntryListDataSlices) {
  auto build_pron_data = [](flatbuffers::FlatBufferBuilder& fbb,
                            std::size_t num_spellings) {
    subako_nlp::hamlex::TrieBuilder pron_trie_builder;
    pron_trie_builder.Add("にち");
    const auto pron_trie = std::move(pron_trie_builder).Build();
    const std::vector<uint64_t> indices(num_spellings, 0);
    const auto shrunk =
        subako_nlp::hamlex::BuildShrunkArrayFlatBuffer(fbb, indices);
    return CreateJapanesePronunciationListDataFb(
        fbb, pron_trie.ToFlatBuffer(fbb), shrunk);
  };

  // Unterminated varint in entry_list_data slice.
  {
    subako_nlp::hamlex::TrieBuilder trie_builder;
    trie_builder.Add("日");
    const auto valid_trie = std::move(trie_builder).Build();

    flatbuffers::FlatBufferBuilder fbb;
    const auto trie_vec = valid_trie.ToFlatBuffer(fbb);
    const auto data_vec = fbb.CreateVector(std::vector<uint8_t>{0x80});
    const auto offsets_vec =
        subako_nlp::hamlex::BuildListOffsets({0, 1}).ToFlatBuffer(fbb);
    const auto elt = subako_nlp::hamlex::CreateEntryListTrieFb(
        fbb, trie_vec, data_vec, offsets_vec);
    fbb.Finish(
        CreateHamlexJapaneseLexiconDataFb(fbb, elt, build_pron_data(fbb, 1)));
    const auto* root = flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(
        fbb.GetBufferPointer());
    ABSL_ASSERT_OK_AND_ASSIGN(const HamlexJapaneseLexiconData lexicon_data,
                              HamlexJapaneseLexiconData::From(root));
    EXPECT_THAT(lexicon_data.Validate(),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Single-varint deduplicating reference pointing out of range.
  {
    subako_nlp::hamlex::TrieBuilder trie_builder;
    trie_builder.Add("日");
    const auto valid_trie = std::move(trie_builder).Build();

    flatbuffers::FlatBufferBuilder fbb;
    const auto trie_vec = valid_trie.ToFlatBuffer(fbb);
    const auto data_vec = fbb.CreateVector(std::vector<uint8_t>{0x05});
    const auto offsets_vec =
        subako_nlp::hamlex::BuildListOffsets({0, 1}).ToFlatBuffer(fbb);
    const auto elt = subako_nlp::hamlex::CreateEntryListTrieFb(
        fbb, trie_vec, data_vec, offsets_vec);
    fbb.Finish(
        CreateHamlexJapaneseLexiconDataFb(fbb, elt, build_pron_data(fbb, 1)));
    const auto* root = flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(
        fbb.GetBufferPointer());
    ABSL_ASSERT_OK_AND_ASSIGN(const HamlexJapaneseLexiconData lexicon_data,
                              HamlexJapaneseLexiconData::From(root));
    EXPECT_THAT(lexicon_data.Validate(),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Single-varint deduplicating reference pointing to an empty slice.
  {
    subako_nlp::hamlex::TrieBuilder trie_builder;
    trie_builder.Add("日");
    trie_builder.Add("月");
    const auto valid_trie = std::move(trie_builder).Build();

    flatbuffers::FlatBufferBuilder fbb;
    const auto trie_vec = valid_trie.ToFlatBuffer(fbb);
    const auto data_vec = fbb.CreateVector(std::vector<uint8_t>{0x00});
    const auto offsets_vec =
        subako_nlp::hamlex::BuildListOffsets({0, 0, 1}).ToFlatBuffer(fbb);
    const auto elt = subako_nlp::hamlex::CreateEntryListTrieFb(
        fbb, trie_vec, data_vec, offsets_vec);
    fbb.Finish(
        CreateHamlexJapaneseLexiconDataFb(fbb, elt, build_pron_data(fbb, 2)));
    const auto* root = flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(
        fbb.GetBufferPointer());
    ABSL_ASSERT_OK_AND_ASSIGN(const HamlexJapaneseLexiconData lexicon_data,
                              HamlexJapaneseLexiconData::From(root));
    EXPECT_THAT(lexicon_data.Validate(),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Self-referencing deduplicating slice (slice 0 references index 0).
  {
    subako_nlp::hamlex::TrieBuilder trie_builder;
    trie_builder.Add("日");
    const auto valid_trie = std::move(trie_builder).Build();

    flatbuffers::FlatBufferBuilder fbb;
    const auto trie_vec = valid_trie.ToFlatBuffer(fbb);
    const auto data_vec = fbb.CreateVector(std::vector<uint8_t>{0x00});
    const auto offsets_vec =
        subako_nlp::hamlex::BuildListOffsets({0, 1}).ToFlatBuffer(fbb);
    const auto elt = subako_nlp::hamlex::CreateEntryListTrieFb(
        fbb, trie_vec, data_vec, offsets_vec);
    fbb.Finish(
        CreateHamlexJapaneseLexiconDataFb(fbb, elt, build_pron_data(fbb, 1)));
    const auto* root = flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(
        fbb.GetBufferPointer());
    ABSL_ASSERT_OK_AND_ASSIGN(const HamlexJapaneseLexiconData lexicon_data,
                              HamlexJapaneseLexiconData::From(root));
    EXPECT_THAT(lexicon_data.Validate(),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Chained deduplicating reference targeting another single-varint slice.
  {
    subako_nlp::hamlex::TrieBuilder trie_builder;
    trie_builder.Add("日");
    trie_builder.Add("月");
    const auto valid_trie = std::move(trie_builder).Build();

    flatbuffers::FlatBufferBuilder fbb;
    const auto trie_vec = valid_trie.ToFlatBuffer(fbb);
    const auto data_vec = fbb.CreateVector(std::vector<uint8_t>{0x04, 0x00});
    const auto offsets_vec =
        subako_nlp::hamlex::BuildListOffsets({0, 1, 2}).ToFlatBuffer(fbb);
    const auto elt = subako_nlp::hamlex::CreateEntryListTrieFb(
        fbb, trie_vec, data_vec, offsets_vec);
    fbb.Finish(
        CreateHamlexJapaneseLexiconDataFb(fbb, elt, build_pron_data(fbb, 2)));
    const auto* root = flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(
        fbb.GetBufferPointer());
    ABSL_ASSERT_OK_AND_ASSIGN(const HamlexJapaneseLexiconData lexicon_data,
                              HamlexJapaneseLexiconData::From(root));
    EXPECT_THAT(lexicon_data.Validate(),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Unsupported field mask bit, truncated tag varint, truncated trailing mask,
  // and truncated MeCab context varints.
  for (const std::vector<uint8_t>& bad_slice :
       std::vector<std::vector<uint8_t>>{
           {0x01, 0x00},        // unsupported field ID 0
           {0x04, 0x80},        // kTagMaskId set, unterminated tag varint
           {0x00, 0x80},        // empty entry followed by unterminated mask
           {0x08, 0x01, 0x02},  // kMecabContextInfoId set, only 2 of 3 varints
       }) {
    subako_nlp::hamlex::TrieBuilder trie_builder;
    trie_builder.Add("日");
    const auto valid_trie = std::move(trie_builder).Build();

    flatbuffers::FlatBufferBuilder fbb;
    const auto trie_vec = valid_trie.ToFlatBuffer(fbb);
    const auto data_vec = fbb.CreateVector(bad_slice);
    const auto offsets_vec =
        subako_nlp::hamlex::BuildListOffsets({0, bad_slice.size()})
            .ToFlatBuffer(fbb);
    const auto elt = subako_nlp::hamlex::CreateEntryListTrieFb(
        fbb, trie_vec, data_vec, offsets_vec);
    fbb.Finish(
        CreateHamlexJapaneseLexiconDataFb(fbb, elt, build_pron_data(fbb, 1)));
    const auto* root = flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(
        fbb.GetBufferPointer());
    ABSL_ASSERT_OK_AND_ASSIGN(const HamlexJapaneseLexiconData lexicon_data,
                              HamlexJapaneseLexiconData::From(root));
    EXPECT_THAT(lexicon_data.Validate(),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }
}

TEST(HamlexJapaneseLexiconTest, RejectsCorruptTriesAndShrunkArrays) {
  subako_nlp::hamlex::TrieBuilder pron_trie_builder;
  pron_trie_builder.Add("にち");
  const auto valid_pron_trie = std::move(pron_trie_builder).Build();

  // Corrupt Marisa bytes in entry_list_trie.trie_data are rejected safely.
  {
    flatbuffers::FlatBufferBuilder fbb;
    fbb.ForceVectorAlignment(16, sizeof(uint8_t), 8);
    const auto bad_trie = fbb.CreateVector(std::vector<uint8_t>(16, 0xAB));
    const auto data_vec = fbb.CreateVector(std::vector<uint8_t>{});
    const auto offsets_vec =
        subako_nlp::hamlex::BuildListOffsets({0, 0}).ToFlatBuffer(fbb);
    const auto elt = subako_nlp::hamlex::CreateEntryListTrieFb(
        fbb, bad_trie, data_vec, offsets_vec);
    fbb.Finish(CreateHamlexJapaneseLexiconDataFb(fbb, elt));
    const auto* root = flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(
        fbb.GetBufferPointer());
    EXPECT_THAT(HamlexJapaneseLexiconData::From(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Corrupt Marisa bytes in pronunciation_data.trie are rejected safely.
  {
    flatbuffers::FlatBufferBuilder fbb;
    fbb.ForceVectorAlignment(16, sizeof(uint8_t), 8);
    const auto bad_trie = fbb.CreateVector(std::vector<uint8_t>(16, 0xCD));
    subako_nlp::hamlex::ShrunkArrayFbKey zero_key;
    const auto shrunk = subako_nlp::hamlex::CreateShrunkArrayFb(fbb, &zero_key);
    fbb.Finish(CreateJapanesePronunciationListDataFb(fbb, bad_trie, shrunk));
    const auto* root = flatbuffers::GetRoot<JapanesePronunciationListDataFb>(
        fbb.GetBufferPointer());
    EXPECT_THAT(JapanesePronunciationListData::From(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Malformed ShrunkArray decode key is rejected in From().
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto trie_vec = valid_pron_trie.ToFlatBuffer(fbb);
    uint8_t bad_key_bytes[16] = {};
    bad_key_bytes[0] = 65;  // main width 3 > 64
    const subako_nlp::hamlex::ShrunkArrayFbKey bad_key(
        flatbuffers::make_span(bad_key_bytes));
    const auto arr = fbb.CreateVector(std::vector<uint8_t>(8, 0));
    const auto shrunk =
        subako_nlp::hamlex::CreateShrunkArrayFb(fbb, &bad_key, arr);
    fbb.Finish(CreateJapanesePronunciationListDataFb(fbb, trie_vec, shrunk));
    const auto* root = flatbuffers::GetRoot<JapanesePronunciationListDataFb>(
        fbb.GetBufferPointer());
    EXPECT_THAT(JapanesePronunciationListData::From(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Truncated multi-word ShrunkArray buffer passes O(1) From() (element 0
  // fits) and is rejected by Validate() before spelling index lookups.
  {
    subako_nlp::hamlex::TrieBuilder multi_spelling_builder;
    std::vector<uint64_t> values;
    std::vector<uint64_t> list_offsets = {0};
    for (int i = 0; i < 16; ++i) {
      multi_spelling_builder.Add(std::string(1, static_cast<char>('a' + i)));
      values.push_back(static_cast<uint64_t>((i + 1) * 100));
      list_offsets.push_back(0);
    }
    const auto multi_spelling_trie = std::move(multi_spelling_builder).Build();

    flatbuffers::FlatBufferBuilder src_fbb;
    const auto valid_shrunk_offset =
        subako_nlp::hamlex::BuildShrunkArrayFlatBuffer(
            src_fbb, values,
            subako_nlp::hamlex::ShrunkArrayComplexity::kZerosMsb);
    const auto* valid_shrunk =
        flatbuffers::GetTemporaryPointer(src_fbb, valid_shrunk_offset);
    ASSERT_NE(valid_shrunk->key(), nullptr);
    ASSERT_NE(valid_shrunk->array(), nullptr);
    ASSERT_GE(valid_shrunk->array()->size(), 16);

    flatbuffers::FlatBufferBuilder fbb;
    const auto trie_vec = multi_spelling_trie.ToFlatBuffer(fbb);
    const auto data_vec = fbb.CreateVector(std::vector<uint8_t>{});
    const auto offsets_vec =
        subako_nlp::hamlex::BuildListOffsets(list_offsets).ToFlatBuffer(fbb);
    const auto elt = subako_nlp::hamlex::CreateEntryListTrieFb(
        fbb, trie_vec, data_vec, offsets_vec);
    const subako_nlp::hamlex::ShrunkArrayFbKey key = *valid_shrunk->key();
    const auto truncated_arr = fbb.CreateVector(
        valid_shrunk->array()->data(), valid_shrunk->array()->size() - 8);
    const auto shrunk =
        subako_nlp::hamlex::CreateShrunkArrayFb(fbb, &key, truncated_arr);
    const auto pron_data = CreateJapanesePronunciationListDataFb(
        fbb, valid_pron_trie.ToFlatBuffer(fbb), shrunk);
    fbb.Finish(CreateHamlexJapaneseLexiconDataFb(fbb, elt, pron_data));
    const auto* root = flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(
        fbb.GetBufferPointer());
    ABSL_ASSERT_OK_AND_ASSIGN(const HamlexJapaneseLexiconData lexicon_data,
                              HamlexJapaneseLexiconData::From(root));
    EXPECT_THAT(lexicon_data.Validate(),
                StatusIs(absl::StatusCode::kInvalidArgument,
                         HasSubstr("shrunk_array")));
  }
}

TEST(HamlexJapaneseLexiconTest, RejectsEntryListOffsetsMissingOnesIndex) {
  subako_nlp::hamlex::TrieBuilder trie_builder;
  trie_builder.Add("日");
  const auto spelling_trie = std::move(trie_builder).Build();

  subako_nlp::hamlex::TrieBuilder pron_trie_builder;
  pron_trie_builder.Add("にち");
  const auto pron_trie = std::move(pron_trie_builder).Build();

  elias_fano::Encoder2 offsets_encoder(elias_fano::Options::NONE);
  for (uint32_t i = 0; i <= elias_fano::Options::kMaxBitsNoIndex; ++i) {
    ASSERT_TRUE(offsets_encoder.Append(0));
  }
  ABSL_ASSERT_OK_AND_ASSIGN(const std::string encoded_offsets,
                            offsets_encoder.FinalizeToStr());

  flatbuffers::FlatBufferBuilder fbb;
  const auto trie_vec = spelling_trie.ToFlatBuffer(fbb);
  const auto data_vec = fbb.CreateVector(std::vector<uint8_t>{});
  fbb.ForceVectorAlignment(encoded_offsets.size(), sizeof(uint8_t), 8);
  const auto offsets_vec =
      fbb.CreateVector(reinterpret_cast<const uint8_t*>(encoded_offsets.data()),
                       encoded_offsets.size());
  const auto elt = subako_nlp::hamlex::CreateEntryListTrieFb(
      fbb, trie_vec, data_vec, offsets_vec);
  subako_nlp::hamlex::ShrunkArrayFbKey zero_key;
  const auto shrunk = subako_nlp::hamlex::CreateShrunkArrayFb(fbb, &zero_key);
  const auto pron_data = CreateJapanesePronunciationListDataFb(
      fbb, pron_trie.ToFlatBuffer(fbb), shrunk);
  fbb.Finish(CreateHamlexJapaneseLexiconDataFb(fbb, elt, pron_data));
  const auto* root =
      flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(fbb.GetBufferPointer());
  EXPECT_THAT(HamlexJapaneseLexiconData::From(root),
              StatusIs(absl::StatusCode::kInvalidArgument,
                       HasSubstr("missing required Elias-Fano index flags")));
}

TEST(HamlexJapaneseLexiconTest, EntriesIteratorStopsWhenEntryCountMismatches) {
  // Build a lexicon where `entry_list_trie` encodes 1 entry (empty slice =
  // 1 default entry with mask 0) while `pronunciation_data` encodes 2
  // pronunciations separated by kJapanesePronunciationEntrySeparator.
  subako_nlp::hamlex::TrieBuilder trie_builder;
  trie_builder.Add("日");
  const auto spelling_trie = std::move(trie_builder).Build();

  subako_nlp::hamlex::TrieBuilder pron_trie_builder;
  pron_trie_builder.Add(
      std::string("にち") +
      static_cast<char>(kJapanesePronunciationEntrySeparator) + "ひ");
  const auto pron_trie = std::move(pron_trie_builder).Build();

  flatbuffers::FlatBufferBuilder fbb;
  const auto elt = subako_nlp::hamlex::CreateEntryListTrieFb(
      fbb, spelling_trie.ToFlatBuffer(fbb),
      fbb.CreateVector(std::vector<uint8_t>{}),
      subako_nlp::hamlex::BuildListOffsets({0, 0}).ToFlatBuffer(fbb));
  subako_nlp::hamlex::ShrunkArrayFbKey zero_key;
  const auto shrunk = subako_nlp::hamlex::CreateShrunkArrayFb(fbb, &zero_key);
  const auto pron_data = CreateJapanesePronunciationListDataFb(
      fbb, pron_trie.ToFlatBuffer(fbb), shrunk);
  fbb.Finish(CreateHamlexJapaneseLexiconDataFb(fbb, elt, pron_data));
  const auto* root =
      flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(fbb.GetBufferPointer());
  ABSL_ASSERT_OK_AND_ASSIGN(const HamlexJapaneseLexicon lexicon,
                            HamlexJapaneseLexicon::From(root));
  ABSL_EXPECT_OK(lexicon.Validate());

  int count = 0;
  for (const HamlexJapaneseLexicon::Entry& entry : lexicon["日"]) {
    (void)entry;
    ++count;
  }
  EXPECT_EQ(count, 1);

  // Leading entry separator yields an empty pronunciation part; Contains()
  // must skip it safely instead of hitting DCHECK(!AtEnd()).
  {
    std::string encoded_nichi;
    absl::string_view rem = "にち";
    while (!rem.empty()) {
      ABSL_ASSERT_OK_AND_ASSIGN(const uint8_t code,
                                ToJapanesePronunciationSymbolCode(rem));
      encoded_nichi.push_back(static_cast<char>(code));
    }
    subako_nlp::hamlex::TrieBuilder empty_part_pron_builder;
    empty_part_pron_builder.Add(
        std::string(1,
                    static_cast<char>(kJapanesePronunciationEntrySeparator)) +
        encoded_nichi);
    const auto empty_part_pron_trie =
        std::move(empty_part_pron_builder).Build();
    flatbuffers::FlatBufferBuilder fbb2;
    const auto elt2 = subako_nlp::hamlex::CreateEntryListTrieFb(
        fbb2, spelling_trie.ToFlatBuffer(fbb2),
        fbb2.CreateVector(std::vector<uint8_t>{}),
        subako_nlp::hamlex::BuildListOffsets({0, 0}).ToFlatBuffer(fbb2));
    const auto shrunk2 =
        subako_nlp::hamlex::CreateShrunkArrayFb(fbb2, &zero_key);
    const auto pron_data2 = CreateJapanesePronunciationListDataFb(
        fbb2, empty_part_pron_trie.ToFlatBuffer(fbb2), shrunk2);
    fbb2.Finish(CreateHamlexJapaneseLexiconDataFb(fbb2, elt2, pron_data2));
    ABSL_ASSERT_OK_AND_ASSIGN(
        const HamlexJapaneseLexicon lexicon2,
        HamlexJapaneseLexicon::From(
            flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(
                fbb2.GetBufferPointer())));
    EXPECT_TRUE(lexicon2.Contains("日", "にち"));
    EXPECT_FALSE(lexicon2.Contains("日", "ひ"));
  }
}

}  // namespace
}  // namespace mecari
