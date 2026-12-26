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

#include "mecari/lexicon/japanese_lexicon_export.h"

#include "absl/status/status_matchers.h"
#include "flatbuffers/buffer.h"
#include "flatbuffers/flatbuffer_builder.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "mecari/corpus.pb.h"
#include "mecari/lexicon/builder/japanese_dictionary_builder.h"
#include "mecari/lexicon/japanese_lexicon.h"
#include "mecari/lexicon/japanese_lexicon_data.lite.fbs.h"
#include "mecari/testing/parse_text_proto.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"

namespace mecari {
namespace {

using ::mecari::ParseTextProtoOrDie;
using ::testing::UnorderedElementsAre;

TEST(JapaneseLexiconExportTest, RoundTripsEntriesAccentsPartsAndTags) {
  const TextDictionary input = ParseTextProtoOrDie(R"pb(
    entries {
      surface: "橋"
      pron_parts { pron: "はし" lex_accent_type: 0 lex_accent_type: 2 }
    }
    entries {
      surface: "🈸"
      pron_parts { pron: "もーしこみ" lex_accent_type: 0 }
      pron_parts { pron: "さいん" lex_accent_type: 1 }
      tags: TAG_EMOJI
      tags: TAG_EMOJI_CONCISE
    }
    entries {
      surface: "!"
      pron_parts { pron: "かんたんふ" }
      tags: TAG_VERBATIM
    }
    entries {
      surface: "10"
      pron_parts { pron: "じゅー" spelling: "十" }
    }
  )pb");

  flatbuffers::FlatBufferBuilder fbb;
  ABSL_ASSERT_OK_AND_ASSIGN(
      const auto fb_offset,
      JapaneseDictionaryBuilder::Build(input, &fbb,
                                       /*populate_mecab_context_info=*/false));
  fbb.Finish(fb_offset);

  ABSL_ASSERT_OK_AND_ASSIGN(
      const HamlexJapaneseLexicon lexicon,
      HamlexJapaneseLexicon::From(
          flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(
              fbb.GetBufferPointer())));

  const TextDictionary exported =
      ExportJapaneseLexiconToTextDictionary(lexicon);
  EXPECT_THAT(
      exported.entries(),
      UnorderedElementsAre(protobuf_matchers::EqualsProto(input.entries(0)),
                           protobuf_matchers::EqualsProto(input.entries(1)),
                           protobuf_matchers::EqualsProto(input.entries(2)),
                           protobuf_matchers::EqualsProto(input.entries(3))));
}

TEST(JapaneseLexiconExportTest, ExportAndMergeAddsNewEntriesWithoutLoss) {
  TextDictionary base_dict = ParseTextProtoOrDie(R"pb(
    entries {
      surface: "東京"
      pron_parts { pron: "とーきょー" lex_accent_type: 0 }
    }
    entries {
      surface: "東京"
      pron_parts { pron: "ひがしきょー" }
    }
  )pb");

  flatbuffers::FlatBufferBuilder base_fbb;
  ABSL_ASSERT_OK_AND_ASSIGN(
      const auto base_offset,
      JapaneseDictionaryBuilder::Build(base_dict, &base_fbb));
  base_fbb.Finish(base_offset);
  ABSL_ASSERT_OK_AND_ASSIGN(
      const HamlexJapaneseLexicon base_lexicon,
      HamlexJapaneseLexicon::From(
          flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(
              base_fbb.GetBufferPointer())));

  TextDictionary merged = ExportJapaneseLexiconToTextDictionary(base_lexicon);
  *merged.add_entries() = ParseTextProtoOrDie(R"pb(
    surface: "SIMD"
    pron_parts { pron: "しむど" lex_accent_type: 1 }
  )pb");

  flatbuffers::FlatBufferBuilder merged_fbb;
  ABSL_ASSERT_OK_AND_ASSIGN(
      const auto merged_offset,
      JapaneseDictionaryBuilder::Build(merged, &merged_fbb));
  merged_fbb.Finish(merged_offset);
  ABSL_ASSERT_OK_AND_ASSIGN(
      const HamlexJapaneseLexicon merged_lexicon,
      HamlexJapaneseLexicon::From(
          flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(
              merged_fbb.GetBufferPointer())));

  EXPECT_TRUE(merged_lexicon.Contains("東京", "とーきょー"));
  EXPECT_TRUE(merged_lexicon.Contains("東京", "ひがしきょー"));
  EXPECT_TRUE(merged_lexicon.Contains("SIMD", "しむど"));
}

TEST(JapaneseLexiconExportTest, EmptyLexiconExportsEmptyDictionary) {
  flatbuffers::FlatBufferBuilder fbb;
  ABSL_ASSERT_OK_AND_ASSIGN(
      const auto fb_offset,
      JapaneseDictionaryBuilder::Build(TextDictionary::default_instance(), &fbb,
                                       /*populate_mecab_context_info=*/false));
  fbb.Finish(fb_offset);
  ABSL_ASSERT_OK_AND_ASSIGN(
      const HamlexJapaneseLexicon lexicon,
      HamlexJapaneseLexicon::From(
          flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(
              fbb.GetBufferPointer())));
  EXPECT_TRUE(ExportJapaneseLexiconToTextDictionary(lexicon).entries().empty());
}

TEST(JapaneseLexiconExportTest, RoundTripsMecabContextInfo) {
  const TextDictionary input = ParseTextProtoOrDie(R"pb(
    entries {
      surface: "猫"
      pron_parts { pron: "ねこ" lex_accent_type: 1 }
      cost: 1234
      lid: 42
      rid: 99
    }
  )pb");

  flatbuffers::FlatBufferBuilder fbb;
  ABSL_ASSERT_OK_AND_ASSIGN(
      const auto fb_offset,
      JapaneseDictionaryBuilder::Build(input, &fbb,
                                       /*populate_mecab_context_info=*/true));
  fbb.Finish(fb_offset);
  ABSL_ASSERT_OK_AND_ASSIGN(
      const HamlexJapaneseLexicon lexicon,
      HamlexJapaneseLexicon::From(
          flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(
              fbb.GetBufferPointer())));

  const TextDictionary exported =
      ExportJapaneseLexiconToTextDictionary(lexicon);
  EXPECT_THAT(
      exported.entries(),
      UnorderedElementsAre(protobuf_matchers::EqualsProto(input.entries(0))));
}

}  // namespace
}  // namespace mecari
