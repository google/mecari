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

#include "mecari/japanese_lattice_populator_resources.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/status/statusor.h"
#include "flatbuffers/base.h"
#include "flatbuffers/buffer.h"
#include "flatbuffers/flatbuffer_builder.h"
#include "flatbuffers/vector.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "mecari/corpus.pb.h"
#include "mecari/counter_suffix/suffix_word_map.lite.fbs.h"
#include "mecari/counter_suffix/suffix_word_verbalizer.lite.fbs.h"
#include "mecari/counter_suffix/suffix_word_verbalizer_rules.lite.fbs.h"
#include "mecari/japanese_analyzer_linear_pron_only_resources.h"
#include "mecari/japanese_analyzer_linear_resources.h"
#include "mecari/japanese_feature_extractor.lite.fbs.h"
#include "mecari/japanese_feature_extractor_config.lite.fbs.h"
#include "mecari/japanese_lattice_populator.lite.fbs.h"
#include "mecari/japanese_model_linear.lite.fbs.h"
#include "mecari/japanese_model_linear_pron_only.lite.fbs.h"
#include "mecari/lexicon/builder/japanese_lexicon_builder.h"
#include "mecari/lexicon/japanese_lexicon.h"
#include "mecari/lexicon/japanese_lexicon_data.lite.fbs.h"
#include "mecari/pitch_accent/japanese_accent_feature_extractor.lite.fbs.h"
#include "mecari/pitch_accent/japanese_accent_feature_extractor_config.lite.fbs.h"
#include "mecari/pron_type.h"
#include "mecari/semiotic/japanese_monetary_data/japanese_monetary_data.lite.fbs.h"
#include "mecari/semiotic/time_zone_data/time_zone_data.lite.fbs.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"
#include "subako_nlp/flatbuffers/flatbuffers_build.h"
#include "subako_nlp/hamlex/builder/trie_builder.h"
#include "subako_nlp/hamlex/entry_list_trie.lite.fbs.h"
#include "subako_nlp/structured_perceptron/feature_indexer.lite.fbs.h"
#include "subako_nlp/structured_perceptron/feature_indexer_build.h"

namespace mecari {
namespace {

using ::absl_testing::StatusIs;

flatbuffers::FlatBufferBuilder BuildValidDictionary() {
  TextDictionary dict;
  Token& entry = *dict.add_entries();
  entry.set_surface("日");
  entry.add_pron_parts()->set_pron("にち");
  flatbuffers::FlatBufferBuilder fbb;
  const auto offset = CompileJapaneseLexicon(fbb, dict).value();
  fbb.Finish(offset);
  return fbb;
}

flatbuffers::FlatBufferBuilder BuildValidSuffixWordVerbalizer() {
  flatbuffers::FlatBufferBuilder fbb;
  const auto entries = fbb.CreateVector(
      std::vector<flatbuffers::Offset<counter_suffix::SuffixWordMapEntry>>{});
  const auto map = counter_suffix::CreateSuffixWordMapData(fbb, entries);
  const auto exception_map = fbb.CreateVector(
      std::vector<flatbuffers::Offset<counter_suffix::ExceptionRuleMapping>>{});
  const auto rules =
      counter_suffix::CreateSuffixWordVerbalizerRules(fbb, exception_map);
  fbb.Finish(counter_suffix::CreateSuffixWordVerbalizerData(fbb, map, rules));
  return fbb;
}

TEST(OwnedJapaneseLatticePopulatorResourcesTest, BuildsWithRequiredFieldsOnly) {
  const flatbuffers::FlatBufferBuilder dict_fbb = BuildValidDictionary();
  const flatbuffers::FlatBufferBuilder swv_fbb =
      BuildValidSuffixWordVerbalizer();

  flatbuffers::FlatBufferBuilder fbb;
  const auto nested_dict =
      subako_nlp::CreateVectorFromFlatBufferBuilder(dict_fbb, &fbb);
  const auto nested_swv =
      subako_nlp::CreateVectorFromFlatBufferBuilder(swv_fbb, &fbb);
  fbb.Finish(CreateJapaneseLatticePopulatorData(
      fbb, nested_swv, /*monetary_data=*/0, /*time_zone_data=*/0, nested_dict,
      JapaneseOutputType::HIRAGANA_PRONUNCIATION,
      /*foreign_to_kana_model_data=*/0));

  const auto* root = flatbuffers::GetRoot<JapaneseLatticePopulatorData>(
      fbb.GetBufferPointer());
  ABSL_ASSERT_OK_AND_ASSIGN(
      const OwnedJapaneseLatticePopulatorResources owned,
      OwnedJapaneseLatticePopulatorResources::Build(root));
  const JapaneseLatticePopulatorResources res = owned.AsResources();
  ASSERT_NE(res.dictionary, nullptr);
  EXPECT_TRUE(res.dictionary->Contains("日", "にち"));
  EXPECT_NE(res.suffix_word_verbalizer, nullptr);
  EXPECT_NE(res.japanese_transliterator, nullptr);
  EXPECT_EQ(res.monetary_data, nullptr);
  EXPECT_EQ(res.time_zone_data, nullptr);
  EXPECT_EQ(res.pron_type, PronType::kProns);
}

TEST(OwnedJapaneseLatticePopulatorResourcesTest,
     BuildsWithValidOptionalMonetaryAndTimeZoneData) {
  const flatbuffers::FlatBufferBuilder dict_fbb = BuildValidDictionary();
  const flatbuffers::FlatBufferBuilder swv_fbb =
      BuildValidSuffixWordVerbalizer();

  subako_nlp::hamlex::TrieBuilder symbol_trie_builder;
  symbol_trie_builder.Add("$");
  const auto symbol_trie = std::move(symbol_trie_builder).Build();

  flatbuffers::FlatBufferBuilder monetary_fbb;
  const auto currency = CreateCurrencyInfo(
      monetary_fbb, monetary_fbb.CreateString("USD"),
      CurrencySubunitsType::HUNDRED, monetary_fbb.CreateString("べーどる"),
      monetary_fbb.CreateString("どる"), monetary_fbb.CreateString("せんと"),
      monetary_fbb.CreateString("せんと"));
  const auto currencies = monetary_fbb.CreateVector(
      std::vector<flatbuffers::Offset<CurrencyInfo>>{currency});
  const std::vector<CurrencySymbol> symbols_vec = {
      CurrencySymbol(0, CurrencyUnitCountryVerbalizationType::ANY)};
  const auto symbols = monetary_fbb.CreateVectorOfStructs(symbols_vec);
  const auto reverse_symbols = monetary_fbb.CreateVectorOfStructs(symbols_vec);
  const auto symbols_trie_vec = symbol_trie.ToFlatBuffer(monetary_fbb);
  const auto reverse_symbols_trie_vec = symbol_trie.ToFlatBuffer(monetary_fbb);
  monetary_fbb.Finish(CreateJapaneseMonetaryDataBuffer(
      monetary_fbb, currencies, symbols, symbols_trie_vec, reverse_symbols,
      reverse_symbols_trie_vec, /*max_symbol_len=*/1));

  subako_nlp::hamlex::TrieBuilder tz_trie_builder;
  tz_trie_builder.Add("JST");
  const auto tz_trie = std::move(tz_trie_builder).Build();
  flatbuffers::FlatBufferBuilder tz_fbb;
  const auto tz_entry = CreateTimeZoneDataBufferEntry(
      tz_fbb,
      tz_fbb.CreateVectorOfStrings(
          std::vector<std::string>{"じぇーえすてぃー"}),
      tz_fbb.CreateVectorOfStrings(std::vector<std::string>{"JST"}));
  const auto tz_entries = tz_fbb.CreateVector(
      std::vector<flatbuffers::Offset<TimeZoneDataBufferEntry>>{tz_entry});
  const auto tz_trie_vec = tz_trie.ToFlatBuffer(tz_fbb);
  tz_fbb.Finish(CreateTimeZoneDataBuffer(tz_fbb, tz_entries, tz_trie_vec));

  flatbuffers::FlatBufferBuilder fbb;
  const auto nested_dict =
      subako_nlp::CreateVectorFromFlatBufferBuilder(dict_fbb, &fbb);
  const auto nested_swv =
      subako_nlp::CreateVectorFromFlatBufferBuilder(swv_fbb, &fbb);
  const auto nested_monetary =
      subako_nlp::CreateVectorFromFlatBufferBuilder(monetary_fbb, &fbb);
  const auto nested_tz =
      subako_nlp::CreateVectorFromFlatBufferBuilder(tz_fbb, &fbb);
  fbb.Finish(CreateJapaneseLatticePopulatorData(
      fbb, nested_swv, nested_monetary, nested_tz, nested_dict,
      JapaneseOutputType::HIRAGANA_READING, /*foreign_to_kana_model_data=*/0));

  const auto* root = flatbuffers::GetRoot<JapaneseLatticePopulatorData>(
      fbb.GetBufferPointer());
  ABSL_ASSERT_OK_AND_ASSIGN(
      const OwnedJapaneseLatticePopulatorResources owned,
      OwnedJapaneseLatticePopulatorResources::Build(root));
  ABSL_EXPECT_OK(owned.Validate());
  const JapaneseLatticePopulatorResources res = owned.AsResources();
  EXPECT_NE(res.monetary_data, nullptr);
  EXPECT_NE(res.time_zone_data, nullptr);
  EXPECT_EQ(res.pron_type, PronType::kReadings);
}

TEST(OwnedJapaneseLatticePopulatorResourcesTest, RejectsNullData) {
  EXPECT_THAT(OwnedJapaneseLatticePopulatorResources::Build(nullptr),
              StatusIs(absl::StatusCode::kInvalidArgument));
}

TEST(OwnedJapaneseLatticePopulatorResourcesTest,
     RejectsMissingOrInvalidDictionary) {
  const flatbuffers::FlatBufferBuilder swv_fbb =
      BuildValidSuffixWordVerbalizer();

  // Missing dictionary.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto nested_swv =
        subako_nlp::CreateVectorFromFlatBufferBuilder(swv_fbb, &fbb);
    fbb.Finish(CreateJapaneseLatticePopulatorData(
        fbb, nested_swv, /*monetary_data=*/0, /*time_zone_data=*/0,
        /*dictionary=*/0));
    const auto* root = flatbuffers::GetRoot<JapaneseLatticePopulatorData>(
        fbb.GetBufferPointer());
    EXPECT_THAT(OwnedJapaneseLatticePopulatorResources::Build(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Truncated / corrupt dictionary nested FlatBuffer.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto nested_swv =
        subako_nlp::CreateVectorFromFlatBufferBuilder(swv_fbb, &fbb);
    const auto bad_dict = fbb.CreateVector(std::vector<uint8_t>{1, 2});
    fbb.Finish(CreateJapaneseLatticePopulatorData(
        fbb, nested_swv, /*monetary_data=*/0, /*time_zone_data=*/0, bad_dict));
    const auto* root = flatbuffers::GetRoot<JapaneseLatticePopulatorData>(
        fbb.GetBufferPointer());
    EXPECT_THAT(OwnedJapaneseLatticePopulatorResources::Build(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Valid FlatBuffer envelope but missing entry_list_trie inside dictionary.
  {
    flatbuffers::FlatBufferBuilder bad_dict_fbb;
    bad_dict_fbb.Finish(CreateHamlexJapaneseLexiconDataFb(bad_dict_fbb));
    flatbuffers::FlatBufferBuilder fbb;
    const auto nested_swv =
        subako_nlp::CreateVectorFromFlatBufferBuilder(swv_fbb, &fbb);
    const auto nested_dict =
        subako_nlp::CreateVectorFromFlatBufferBuilder(bad_dict_fbb, &fbb);
    fbb.Finish(
        CreateJapaneseLatticePopulatorData(fbb, nested_swv, /*monetary_data=*/0,
                                           /*time_zone_data=*/0, nested_dict));
    const auto* root = flatbuffers::GetRoot<JapaneseLatticePopulatorData>(
        fbb.GetBufferPointer());
    EXPECT_THAT(OwnedJapaneseLatticePopulatorResources::Build(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }
}

TEST(OwnedJapaneseLatticePopulatorResourcesTest,
     RejectsMissingOrInvalidSuffixWordVerbalizer) {
  const flatbuffers::FlatBufferBuilder dict_fbb = BuildValidDictionary();

  // Missing suffix_word_verbalizer.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto nested_dict =
        subako_nlp::CreateVectorFromFlatBufferBuilder(dict_fbb, &fbb);
    fbb.Finish(CreateJapaneseLatticePopulatorData(
        fbb, /*suffix_word_verbalizer=*/0, /*monetary_data=*/0,
        /*time_zone_data=*/0, nested_dict));
    const auto* root = flatbuffers::GetRoot<JapaneseLatticePopulatorData>(
        fbb.GetBufferPointer());
    EXPECT_THAT(OwnedJapaneseLatticePopulatorResources::Build(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Corrupt suffix_word_verbalizer nested FlatBuffer.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto nested_dict =
        subako_nlp::CreateVectorFromFlatBufferBuilder(dict_fbb, &fbb);
    const auto bad_swv = fbb.CreateVector(std::vector<uint8_t>{0xFF, 0xFF});
    fbb.Finish(CreateJapaneseLatticePopulatorData(
        fbb, bad_swv, /*monetary_data=*/0, /*time_zone_data=*/0, nested_dict));
    const auto* root = flatbuffers::GetRoot<JapaneseLatticePopulatorData>(
        fbb.GetBufferPointer());
    EXPECT_THAT(OwnedJapaneseLatticePopulatorResources::Build(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }
}

TEST(OwnedJapaneseLatticePopulatorResourcesTest,
     RejectsCorruptOptionalResources) {
  const flatbuffers::FlatBufferBuilder dict_fbb = BuildValidDictionary();
  const flatbuffers::FlatBufferBuilder swv_fbb =
      BuildValidSuffixWordVerbalizer();

  // Corrupt foreign_to_kana_model_data.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto nested_dict =
        subako_nlp::CreateVectorFromFlatBufferBuilder(dict_fbb, &fbb);
    const auto nested_swv =
        subako_nlp::CreateVectorFromFlatBufferBuilder(swv_fbb, &fbb);
    const auto bad_ftk = fbb.CreateVector(std::vector<uint8_t>{1, 2, 3});
    fbb.Finish(CreateJapaneseLatticePopulatorData(
        fbb, nested_swv, /*monetary_data=*/0, /*time_zone_data=*/0, nested_dict,
        JapaneseOutputType::HIRAGANA_PRONUNCIATION, bad_ftk));
    const auto* root = flatbuffers::GetRoot<JapaneseLatticePopulatorData>(
        fbb.GetBufferPointer());
    EXPECT_THAT(OwnedJapaneseLatticePopulatorResources::Build(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Corrupt monetary_data bytes.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto nested_dict =
        subako_nlp::CreateVectorFromFlatBufferBuilder(dict_fbb, &fbb);
    const auto nested_swv =
        subako_nlp::CreateVectorFromFlatBufferBuilder(swv_fbb, &fbb);
    const auto bad_monetary = fbb.CreateVector(std::vector<uint8_t>{1, 2, 3});
    fbb.Finish(CreateJapaneseLatticePopulatorData(
        fbb, nested_swv, bad_monetary, /*time_zone_data=*/0, nested_dict));
    const auto* root = flatbuffers::GetRoot<JapaneseLatticePopulatorData>(
        fbb.GetBufferPointer());
    EXPECT_THAT(OwnedJapaneseLatticePopulatorResources::Build(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Valid FlatBuffer envelope for monetary_data but missing required fields.
  {
    flatbuffers::FlatBufferBuilder empty_monetary_fbb;
    empty_monetary_fbb.Finish(
        CreateJapaneseMonetaryDataBuffer(empty_monetary_fbb));
    flatbuffers::FlatBufferBuilder fbb;
    const auto nested_dict =
        subako_nlp::CreateVectorFromFlatBufferBuilder(dict_fbb, &fbb);
    const auto nested_swv =
        subako_nlp::CreateVectorFromFlatBufferBuilder(swv_fbb, &fbb);
    const auto nested_monetary =
        subako_nlp::CreateVectorFromFlatBufferBuilder(empty_monetary_fbb, &fbb);
    fbb.Finish(CreateJapaneseLatticePopulatorData(
        fbb, nested_swv, nested_monetary, /*time_zone_data=*/0, nested_dict));
    const auto* root = flatbuffers::GetRoot<JapaneseLatticePopulatorData>(
        fbb.GetBufferPointer());
    EXPECT_THAT(OwnedJapaneseLatticePopulatorResources::Build(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Corrupt time_zone_data bytes.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto nested_dict =
        subako_nlp::CreateVectorFromFlatBufferBuilder(dict_fbb, &fbb);
    const auto nested_swv =
        subako_nlp::CreateVectorFromFlatBufferBuilder(swv_fbb, &fbb);
    const auto bad_tz = fbb.CreateVector(std::vector<uint8_t>{1, 2, 3});
    fbb.Finish(CreateJapaneseLatticePopulatorData(
        fbb, nested_swv, /*monetary_data=*/0, bad_tz, nested_dict));
    const auto* root = flatbuffers::GetRoot<JapaneseLatticePopulatorData>(
        fbb.GetBufferPointer());
    EXPECT_THAT(OwnedJapaneseLatticePopulatorResources::Build(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Valid FlatBuffer envelope for time_zone_data but missing required fields.
  {
    flatbuffers::FlatBufferBuilder empty_tz_fbb;
    empty_tz_fbb.Finish(CreateTimeZoneDataBuffer(empty_tz_fbb));
    flatbuffers::FlatBufferBuilder fbb;
    const auto nested_dict =
        subako_nlp::CreateVectorFromFlatBufferBuilder(dict_fbb, &fbb);
    const auto nested_swv =
        subako_nlp::CreateVectorFromFlatBufferBuilder(swv_fbb, &fbb);
    const auto nested_tz =
        subako_nlp::CreateVectorFromFlatBufferBuilder(empty_tz_fbb, &fbb);
    fbb.Finish(CreateJapaneseLatticePopulatorData(
        fbb, nested_swv, /*monetary_data=*/0, nested_tz, nested_dict));
    const auto* root = flatbuffers::GetRoot<JapaneseLatticePopulatorData>(
        fbb.GetBufferPointer());
    EXPECT_THAT(OwnedJapaneseLatticePopulatorResources::Build(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Empty 0-byte nested optional vectors are rejected.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto nested_dict =
        subako_nlp::CreateVectorFromFlatBufferBuilder(dict_fbb, &fbb);
    const auto nested_swv =
        subako_nlp::CreateVectorFromFlatBufferBuilder(swv_fbb, &fbb);
    const auto empty_vec = fbb.CreateVector(std::vector<uint8_t>{});
    fbb.Finish(CreateJapaneseLatticePopulatorData(
        fbb, nested_swv, empty_vec, /*time_zone_data=*/0, nested_dict));
    const auto* root = flatbuffers::GetRoot<JapaneseLatticePopulatorData>(
        fbb.GetBufferPointer());
    EXPECT_THAT(OwnedJapaneseLatticePopulatorResources::Build(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Partial monetary_data: symbols_trie present, reverse_symbols_trie missing.
  {
    subako_nlp::hamlex::TrieBuilder trie_builder;
    trie_builder.Add("$");
    const auto symbol_trie = std::move(trie_builder).Build();
    flatbuffers::FlatBufferBuilder partial_monetary_fbb;
    const auto symbols_trie_vec =
        symbol_trie.ToFlatBuffer(partial_monetary_fbb);
    partial_monetary_fbb.Finish(CreateJapaneseMonetaryDataBuffer(
        partial_monetary_fbb, /*currencies=*/0, /*symbols=*/0, symbols_trie_vec,
        /*reverse_symbols=*/0, /*reverse_symbols_trie=*/0));
    flatbuffers::FlatBufferBuilder fbb;
    const auto nested_dict =
        subako_nlp::CreateVectorFromFlatBufferBuilder(dict_fbb, &fbb);
    const auto nested_swv =
        subako_nlp::CreateVectorFromFlatBufferBuilder(swv_fbb, &fbb);
    const auto nested_monetary = subako_nlp::CreateVectorFromFlatBufferBuilder(
        partial_monetary_fbb, &fbb);
    fbb.Finish(CreateJapaneseLatticePopulatorData(
        fbb, nested_swv, nested_monetary, /*time_zone_data=*/0, nested_dict));
    const auto* root = flatbuffers::GetRoot<JapaneseLatticePopulatorData>(
        fbb.GetBufferPointer());
    EXPECT_THAT(OwnedJapaneseLatticePopulatorResources::Build(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Oversized time_zone_data (>= 256 KiB) is rejected by the nested verifier.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto nested_dict =
        subako_nlp::CreateVectorFromFlatBufferBuilder(dict_fbb, &fbb);
    const auto nested_swv =
        subako_nlp::CreateVectorFromFlatBufferBuilder(swv_fbb, &fbb);
    const auto oversized_tz =
        fbb.CreateVector(std::vector<uint8_t>(256u << 10, 0));
    fbb.Finish(CreateJapaneseLatticePopulatorData(
        fbb, nested_swv, /*monetary_data=*/0, oversized_tz, nested_dict));
    const auto* root = flatbuffers::GetRoot<JapaneseLatticePopulatorData>(
        fbb.GetBufferPointer());
    EXPECT_THAT(
        OwnedJapaneseLatticePopulatorResources::Build(root),
        StatusIs(absl::StatusCode::kInvalidArgument,
                 testing::HasSubstr("invalid time_zone_data FlatBuffer size")));
  }
}

TEST(OwnedJapaneseLatticePopulatorResourcesTest,
     RejectsUndersizedMonetaryAndTimeZoneVectors) {
  const flatbuffers::FlatBufferBuilder dict_fbb = BuildValidDictionary();
  const flatbuffers::FlatBufferBuilder swv_fbb =
      BuildValidSuffixWordVerbalizer();

  subako_nlp::hamlex::TrieBuilder symbol_trie_builder;
  symbol_trie_builder.Add("$");
  const auto symbol_trie = std::move(symbol_trie_builder).Build();

  // Monetary data with empty symbols vector for a 1-key symbols_trie.
  {
    flatbuffers::FlatBufferBuilder monetary_fbb;
    const auto currency = CreateCurrencyInfo(
        monetary_fbb, monetary_fbb.CreateString("USD"),
        CurrencySubunitsType::HUNDRED, monetary_fbb.CreateString("べーどる"),
        monetary_fbb.CreateString("どる"), monetary_fbb.CreateString("せんと"),
        monetary_fbb.CreateString("せんと"));
    const auto currencies = monetary_fbb.CreateVector(
        std::vector<flatbuffers::Offset<CurrencyInfo>>{currency});
    const auto empty_symbols =
        monetary_fbb.CreateVectorOfStructs(std::vector<CurrencySymbol>{});
    const std::vector<CurrencySymbol> one_symbol = {
        CurrencySymbol(0, CurrencyUnitCountryVerbalizationType::ANY)};
    const auto reverse_symbols = monetary_fbb.CreateVectorOfStructs(one_symbol);
    const auto symbols_trie_vec = symbol_trie.ToFlatBuffer(monetary_fbb);
    const auto reverse_symbols_trie_vec =
        symbol_trie.ToFlatBuffer(monetary_fbb);
    monetary_fbb.Finish(CreateJapaneseMonetaryDataBuffer(
        monetary_fbb, currencies, empty_symbols, symbols_trie_vec,
        reverse_symbols, reverse_symbols_trie_vec, /*max_symbol_len=*/1));

    flatbuffers::FlatBufferBuilder fbb;
    const auto nested_dict =
        subako_nlp::CreateVectorFromFlatBufferBuilder(dict_fbb, &fbb);
    const auto nested_swv =
        subako_nlp::CreateVectorFromFlatBufferBuilder(swv_fbb, &fbb);
    const auto nested_monetary =
        subako_nlp::CreateVectorFromFlatBufferBuilder(monetary_fbb, &fbb);
    fbb.Finish(CreateJapaneseLatticePopulatorData(
        fbb, nested_swv, nested_monetary, /*time_zone_data=*/0, nested_dict));
    const auto* root = flatbuffers::GetRoot<JapaneseLatticePopulatorData>(
        fbb.GetBufferPointer());
    EXPECT_THAT(OwnedJapaneseLatticePopulatorResources::Build(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Monetary data with out-of-range currency_info_index.
  {
    flatbuffers::FlatBufferBuilder monetary_fbb;
    const auto currencies = monetary_fbb.CreateVector(
        std::vector<flatbuffers::Offset<CurrencyInfo>>{});
    const std::vector<CurrencySymbol> bad_symbols = {
        CurrencySymbol(0, CurrencyUnitCountryVerbalizationType::ANY)};
    const auto symbols = monetary_fbb.CreateVectorOfStructs(bad_symbols);
    const auto reverse_symbols =
        monetary_fbb.CreateVectorOfStructs(bad_symbols);
    const auto symbols_trie_vec = symbol_trie.ToFlatBuffer(monetary_fbb);
    const auto reverse_symbols_trie_vec =
        symbol_trie.ToFlatBuffer(monetary_fbb);
    monetary_fbb.Finish(CreateJapaneseMonetaryDataBuffer(
        monetary_fbb, currencies, symbols, symbols_trie_vec, reverse_symbols,
        reverse_symbols_trie_vec, /*max_symbol_len=*/1));

    flatbuffers::FlatBufferBuilder fbb;
    const auto nested_dict =
        subako_nlp::CreateVectorFromFlatBufferBuilder(dict_fbb, &fbb);
    const auto nested_swv =
        subako_nlp::CreateVectorFromFlatBufferBuilder(swv_fbb, &fbb);
    const auto nested_monetary =
        subako_nlp::CreateVectorFromFlatBufferBuilder(monetary_fbb, &fbb);
    fbb.Finish(CreateJapaneseLatticePopulatorData(
        fbb, nested_swv, nested_monetary, /*time_zone_data=*/0, nested_dict));
    const auto* root = flatbuffers::GetRoot<JapaneseLatticePopulatorData>(
        fbb.GetBufferPointer());
    EXPECT_THAT(OwnedJapaneseLatticePopulatorResources::Build(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // TimeZone data with empty time_zones vector for a 1-key trie.
  {
    subako_nlp::hamlex::TrieBuilder tz_trie_builder;
    tz_trie_builder.Add("JST");
    const auto tz_trie = std::move(tz_trie_builder).Build();
    flatbuffers::FlatBufferBuilder tz_fbb;
    const auto empty_tz = tz_fbb.CreateVector(
        std::vector<flatbuffers::Offset<TimeZoneDataBufferEntry>>{});
    const auto tz_trie_vec = tz_trie.ToFlatBuffer(tz_fbb);
    tz_fbb.Finish(CreateTimeZoneDataBuffer(tz_fbb, empty_tz, tz_trie_vec));

    flatbuffers::FlatBufferBuilder fbb;
    const auto nested_dict =
        subako_nlp::CreateVectorFromFlatBufferBuilder(dict_fbb, &fbb);
    const auto nested_swv =
        subako_nlp::CreateVectorFromFlatBufferBuilder(swv_fbb, &fbb);
    const auto nested_tz =
        subako_nlp::CreateVectorFromFlatBufferBuilder(tz_fbb, &fbb);
    fbb.Finish(CreateJapaneseLatticePopulatorData(
        fbb, nested_swv, /*monetary_data=*/0, nested_tz, nested_dict));
    const auto* root = flatbuffers::GetRoot<JapaneseLatticePopulatorData>(
        fbb.GetBufferPointer());
    EXPECT_THAT(OwnedJapaneseLatticePopulatorResources::Build(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Monetary data with valid symbols but empty reverse_symbols for a 1-key
  // reverse_symbols_trie.
  {
    flatbuffers::FlatBufferBuilder monetary_fbb;
    const auto currency = CreateCurrencyInfo(
        monetary_fbb, monetary_fbb.CreateString("USD"),
        CurrencySubunitsType::HUNDRED, monetary_fbb.CreateString("べーどる"),
        monetary_fbb.CreateString("どる"), monetary_fbb.CreateString("せんと"),
        monetary_fbb.CreateString("せんと"));
    const auto currencies = monetary_fbb.CreateVector(
        std::vector<flatbuffers::Offset<CurrencyInfo>>{currency});
    const std::vector<CurrencySymbol> one_symbol = {
        CurrencySymbol(0, CurrencyUnitCountryVerbalizationType::ANY)};
    const auto symbols = monetary_fbb.CreateVectorOfStructs(one_symbol);
    const auto empty_reverse_symbols =
        monetary_fbb.CreateVectorOfStructs(std::vector<CurrencySymbol>{});
    const auto symbols_trie_vec = symbol_trie.ToFlatBuffer(monetary_fbb);
    const auto reverse_symbols_trie_vec =
        symbol_trie.ToFlatBuffer(monetary_fbb);
    monetary_fbb.Finish(CreateJapaneseMonetaryDataBuffer(
        monetary_fbb, currencies, symbols, symbols_trie_vec,
        empty_reverse_symbols, reverse_symbols_trie_vec, /*max_symbol_len=*/1));

    flatbuffers::FlatBufferBuilder fbb;
    const auto nested_dict =
        subako_nlp::CreateVectorFromFlatBufferBuilder(dict_fbb, &fbb);
    const auto nested_swv =
        subako_nlp::CreateVectorFromFlatBufferBuilder(swv_fbb, &fbb);
    const auto nested_monetary =
        subako_nlp::CreateVectorFromFlatBufferBuilder(monetary_fbb, &fbb);
    fbb.Finish(CreateJapaneseLatticePopulatorData(
        fbb, nested_swv, nested_monetary, /*time_zone_data=*/0, nested_dict));
    const auto* root = flatbuffers::GetRoot<JapaneseLatticePopulatorData>(
        fbb.GetBufferPointer());
    EXPECT_THAT(OwnedJapaneseLatticePopulatorResources::Build(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Monetary data with valid symbols but out-of-range currency_info_index in
  // reverse_symbols.
  {
    flatbuffers::FlatBufferBuilder monetary_fbb;
    const auto currency = CreateCurrencyInfo(
        monetary_fbb, monetary_fbb.CreateString("USD"),
        CurrencySubunitsType::HUNDRED, monetary_fbb.CreateString("べーどる"),
        monetary_fbb.CreateString("どる"), monetary_fbb.CreateString("せんと"),
        monetary_fbb.CreateString("せんと"));
    const auto currencies = monetary_fbb.CreateVector(
        std::vector<flatbuffers::Offset<CurrencyInfo>>{currency});
    const std::vector<CurrencySymbol> valid_symbols = {
        CurrencySymbol(0, CurrencyUnitCountryVerbalizationType::ANY)};
    const std::vector<CurrencySymbol> bad_reverse_symbols = {
        CurrencySymbol(1, CurrencyUnitCountryVerbalizationType::ANY)};
    const auto symbols = monetary_fbb.CreateVectorOfStructs(valid_symbols);
    const auto reverse_symbols =
        monetary_fbb.CreateVectorOfStructs(bad_reverse_symbols);
    const auto symbols_trie_vec = symbol_trie.ToFlatBuffer(monetary_fbb);
    const auto reverse_symbols_trie_vec =
        symbol_trie.ToFlatBuffer(monetary_fbb);
    monetary_fbb.Finish(CreateJapaneseMonetaryDataBuffer(
        monetary_fbb, currencies, symbols, symbols_trie_vec, reverse_symbols,
        reverse_symbols_trie_vec, /*max_symbol_len=*/1));

    flatbuffers::FlatBufferBuilder fbb;
    const auto nested_dict =
        subako_nlp::CreateVectorFromFlatBufferBuilder(dict_fbb, &fbb);
    const auto nested_swv =
        subako_nlp::CreateVectorFromFlatBufferBuilder(swv_fbb, &fbb);
    const auto nested_monetary =
        subako_nlp::CreateVectorFromFlatBufferBuilder(monetary_fbb, &fbb);
    fbb.Finish(CreateJapaneseLatticePopulatorData(
        fbb, nested_swv, nested_monetary, /*time_zone_data=*/0, nested_dict));
    const auto* root = flatbuffers::GetRoot<JapaneseLatticePopulatorData>(
        fbb.GetBufferPointer());
    EXPECT_THAT(OwnedJapaneseLatticePopulatorResources::Build(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }
}

TEST(OwnedJapaneseLatticePopulatorResourcesTest,
     RejectsUnsupportedOutputTypeAndMisalignedNestedDictionary) {
  const flatbuffers::FlatBufferBuilder dict_fbb = BuildValidDictionary();
  const flatbuffers::FlatBufferBuilder swv_fbb =
      BuildValidSuffixWordVerbalizer();

  // Unsupported JapaneseOutputType enum value.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto nested_dict =
        subako_nlp::CreateVectorFromFlatBufferBuilder(dict_fbb, &fbb);
    const auto nested_swv =
        subako_nlp::CreateVectorFromFlatBufferBuilder(swv_fbb, &fbb);
    fbb.Finish(CreateJapaneseLatticePopulatorData(
        fbb, nested_swv, /*monetary_data=*/0, /*time_zone_data=*/0, nested_dict,
        static_cast<JapaneseOutputType>(99), /*foreign_to_kana_model_data=*/0));
    const auto* root = flatbuffers::GetRoot<JapaneseLatticePopulatorData>(
        fbb.GetBufferPointer());
    EXPECT_THAT(OwnedJapaneseLatticePopulatorResources::Build(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

#ifndef __ANDROID__
  // Outer buffer shifted to 4-byte alignment leaves nested dictionary's 8-byte
  // trie misaligned on non-Android platforms.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto nested_dict =
        subako_nlp::CreateVectorFromFlatBufferBuilder(dict_fbb, &fbb);
    const auto nested_swv =
        subako_nlp::CreateVectorFromFlatBufferBuilder(swv_fbb, &fbb);
    fbb.Finish(
        CreateJapaneseLatticePopulatorData(fbb, nested_swv, /*monetary_data=*/0,
                                           /*time_zone_data=*/0, nested_dict));
    std::vector<uint64_t> storage((fbb.GetSize() + 4 + 7) / 8, 0);
    uint8_t* unaligned_base = reinterpret_cast<uint8_t*>(storage.data()) + 4;
    std::copy(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize(),
              unaligned_base);
    const auto* root =
        flatbuffers::GetRoot<JapaneseLatticePopulatorData>(unaligned_base);
    EXPECT_THAT(OwnedJapaneseLatticePopulatorResources::Build(root),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }
#endif
}

TEST(OwnedJapaneseAnalyzerLinearResourcesTest, RejectsInvalidRootBuffers) {
  EXPECT_THAT(OwnedJapaneseAnalyzerLinearResources::Build(nullptr),
              StatusIs(absl::StatusCode::kInvalidArgument));
  EXPECT_THAT(OwnedJapaneseAnalyzerLinearResources::BuildFromRoot(
                  std::unique_ptr<std::string>(nullptr)),
              StatusIs(absl::StatusCode::kInvalidArgument));
  EXPECT_THAT(OwnedJapaneseAnalyzerLinearResources::BuildFromRoot(nullptr, 0),
              StatusIs(absl::StatusCode::kInvalidArgument));
  EXPECT_THAT(OwnedJapaneseAnalyzerLinearResources::BuildFromRoot(
                  std::make_unique<std::string>("short")),
              StatusIs(absl::StatusCode::kInvalidArgument));

  // Valid file identifier with corrupt FlatBuffer payload is rejected.
  {
    alignas(flatbuffers::uoffset_t) std::array<char, 16> bad_buf{};
    const char* id =
        JapaneseAnalyzerWithLinearNodeAndAccentScorerDataIdentifier();
    std::copy(id, id + 4, bad_buf.begin() + 4);
    bad_buf[0] = '\xFF';
    EXPECT_THAT(
        OwnedJapaneseAnalyzerLinearResources::BuildFromRoot(bad_buf.data(),
                                                            bad_buf.size()),
        StatusIs(absl::StatusCode::kInvalidArgument,
                 testing::HasSubstr("Invalid JapaneseAnalyzerWithLinearNode")));
  }

  // Same checks for pron-only resources.
  EXPECT_THAT(OwnedJapaneseAnalyzerLinearPronOnlyResources::Build(nullptr),
              StatusIs(absl::StatusCode::kInvalidArgument));
  EXPECT_THAT(OwnedJapaneseAnalyzerLinearPronOnlyResources::BuildFromRoot(
                  std::unique_ptr<std::string>(nullptr)),
              StatusIs(absl::StatusCode::kInvalidArgument));
  {
    alignas(flatbuffers::uoffset_t) std::array<char, 16> bad_buf{};
    const char* id = JapaneseAnalyzerWithLinearNodeScorerDataIdentifier();
    std::copy(id, id + 4, bad_buf.begin() + 4);
    bad_buf[0] = '\xFF';
    EXPECT_THAT(
        OwnedJapaneseAnalyzerLinearPronOnlyResources::BuildFromRoot(
            bad_buf.data(), bad_buf.size()),
        StatusIs(absl::StatusCode::kInvalidArgument,
                 testing::HasSubstr("Invalid JapaneseAnalyzerWithLinearNode")));
  }
}

TEST(OwnedJapaneseLatticePopulatorResourcesTest,
     ValidateRejectsNullDictionary) {
  const flatbuffers::FlatBufferBuilder dict_fbb = BuildValidDictionary();
  const flatbuffers::FlatBufferBuilder swv_fbb =
      BuildValidSuffixWordVerbalizer();

  flatbuffers::FlatBufferBuilder fbb;
  const auto nested_dict =
      subako_nlp::CreateVectorFromFlatBufferBuilder(dict_fbb, &fbb);
  const auto nested_swv =
      subako_nlp::CreateVectorFromFlatBufferBuilder(swv_fbb, &fbb);
  fbb.Finish(CreateJapaneseLatticePopulatorData(
      fbb, nested_swv, /*monetary_data=*/0, /*time_zone_data=*/0, nested_dict));

  ABSL_ASSERT_OK_AND_ASSIGN(
      OwnedJapaneseLatticePopulatorResources owned,
      OwnedJapaneseLatticePopulatorResources::Build(
          flatbuffers::GetRoot<JapaneseLatticePopulatorData>(
              fbb.GetBufferPointer())));
  owned.set_dictionary(nullptr);
  EXPECT_THAT(owned.Validate(), StatusIs(absl::StatusCode::kInvalidArgument));
}

TEST(OwnedJapaneseAnalyzerLinearResourcesTest,
     ValidateRejectsCorruptedNodeScorerKeys) {
  const flatbuffers::FlatBufferBuilder dict_fbb = BuildValidDictionary();
  const flatbuffers::FlatBufferBuilder swv_fbb =
      BuildValidSuffixWordVerbalizer();
  flatbuffers::FlatBufferBuilder lp_fbb;
  const auto nested_dict =
      subako_nlp::CreateVectorFromFlatBufferBuilder(dict_fbb, &lp_fbb);
  const auto nested_swv =
      subako_nlp::CreateVectorFromFlatBufferBuilder(swv_fbb, &lp_fbb);
  lp_fbb.Finish(CreateJapaneseLatticePopulatorData(
      lp_fbb, nested_swv, /*monetary_data=*/0, /*time_zone_data=*/0,
      nested_dict));

  std::vector<std::uint32_t> keys;
  std::vector<float> weights;
  for (std::uint32_t i = 0; i < 400; ++i) {
    keys.push_back(i * 17 + 1);
    weights.push_back(1.0f);
  }
  flatbuffers::FlatBufferBuilder valid_fi_fbb;
  const auto valid_keys_off =
      subako_nlp::BuildFeatureKeysData(keys, valid_fi_fbb);
  const auto valid_weights_off =
      subako_nlp::CreateFeatureWeightsFloats(valid_fi_fbb,
                                             valid_fi_fbb.CreateVector(weights))
          .Union();
  valid_fi_fbb.Finish(subako_nlp::CreateFeatureIndexerData(
      valid_fi_fbb, valid_keys_off,
      subako_nlp::FeatureWeightsData::FeatureWeightsFloats, valid_weights_off,
      subako_nlp::FeatureIndexerHashFunction::XXHASH32));
  const auto* valid_fi = flatbuffers::GetRoot<subako_nlp::FeatureIndexerData>(
      valid_fi_fbb.GetBufferPointer());
  std::vector<std::uint8_t> corrupted_keys(valid_fi->keys()->begin(),
                                           valid_fi->keys()->end());
  for (std::size_t i = 10; i < corrupted_keys.size(); ++i) {
    corrupted_keys[i] = 0;
  }

  flatbuffers::FlatBufferBuilder node_fbb;
  const auto bad_fi_off = subako_nlp::CreateFeatureIndexerData(
      node_fbb, node_fbb.CreateVector(corrupted_keys),
      subako_nlp::FeatureWeightsData::FeatureWeightsFloats,
      subako_nlp::CreateFeatureWeightsFloats(node_fbb,
                                             node_fbb.CreateVector(weights))
          .Union(),
      subako_nlp::FeatureIndexerHashFunction::XXHASH32);
  const auto node_cfg_off = CreateJapaneseFeatureExtractorConfig(
      node_fbb, /*left_context_width=*/2, /*salient_dash_tokens_trie=*/0,
      /*version=*/3);
  node_fbb.Finish(
      CreateJapaneseFeatureExtractorData(node_fbb, node_cfg_off, bad_fi_off));

  flatbuffers::FlatBufferBuilder accent_fbb;
  const auto ok_accent_fi_off = subako_nlp::CreateFeatureIndexerData(
      accent_fbb, subako_nlp::BuildFeatureKeysData(keys, accent_fbb),
      subako_nlp::FeatureWeightsData::FeatureWeightsFloats,
      subako_nlp::CreateFeatureWeightsFloats(accent_fbb,
                                             accent_fbb.CreateVector(weights))
          .Union(),
      subako_nlp::FeatureIndexerHashFunction::XXHASH32);
  const auto accent_cfg_off =
      CreateJapaneseAccentFeatureExtractorConfig(accent_fbb, /*version=*/2);
  accent_fbb.Finish(CreateJapaneseAccentFeatureExtractorData(
      accent_fbb, accent_cfg_off, ok_accent_fi_off));

  // Full analyzer resources: BuildFromRoot succeeds (O(1)), Validate() fails.
  {
    flatbuffers::FlatBufferBuilder model_fbb;
    const auto lp_vec =
        subako_nlp::CreateVectorFromFlatBufferBuilder(lp_fbb, &model_fbb);
    const auto node_vec =
        subako_nlp::CreateVectorFromFlatBufferBuilder(node_fbb, &model_fbb);
    const auto accent_vec =
        subako_nlp::CreateVectorFromFlatBufferBuilder(accent_fbb, &model_fbb);
    model_fbb.Finish(
        CreateJapaneseAnalyzerWithLinearNodeAndAccentScorerData(
            model_fbb, lp_vec, node_vec, accent_vec),
        JapaneseAnalyzerWithLinearNodeAndAccentScorerDataIdentifier());
    ABSL_ASSERT_OK_AND_ASSIGN(
        const OwnedJapaneseAnalyzerLinearResources res,
        OwnedJapaneseAnalyzerLinearResources::BuildFromRoot(
            model_fbb.GetBufferPointer(), model_fbb.GetSize()));
    EXPECT_THAT(res.Validate(), StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Pron-only analyzer resources: BuildFromRoot succeeds (O(1)), Validate()
  // fails.
  {
    flatbuffers::FlatBufferBuilder model_fbb;
    const auto lp_vec =
        subako_nlp::CreateVectorFromFlatBufferBuilder(lp_fbb, &model_fbb);
    const auto node_vec =
        subako_nlp::CreateVectorFromFlatBufferBuilder(node_fbb, &model_fbb);
    model_fbb.Finish(CreateJapaneseAnalyzerWithLinearNodeScorerData(
                         model_fbb, lp_vec, node_vec),
                     JapaneseAnalyzerWithLinearNodeScorerDataIdentifier());
    ABSL_ASSERT_OK_AND_ASSIGN(
        const OwnedJapaneseAnalyzerLinearPronOnlyResources res,
        OwnedJapaneseAnalyzerLinearPronOnlyResources::BuildFromRoot(
            model_fbb.GetBufferPointer(), model_fbb.GetSize()));
    EXPECT_THAT(res.Validate(), StatusIs(absl::StatusCode::kInvalidArgument));
  }
}

TEST(OwnedJapaneseAnalyzerLinearResourcesTest,
     ValidateSucceedsAndPropagatesDictAndV1AccentFailures) {
  auto make_lp_fbb = [](const flatbuffers::FlatBufferBuilder& dict_fbb) {
    const flatbuffers::FlatBufferBuilder swv_fbb =
        BuildValidSuffixWordVerbalizer();
    flatbuffers::FlatBufferBuilder lp_fbb;
    const auto nested_dict =
        subako_nlp::CreateVectorFromFlatBufferBuilder(dict_fbb, &lp_fbb);
    const auto nested_swv =
        subako_nlp::CreateVectorFromFlatBufferBuilder(swv_fbb, &lp_fbb);
    lp_fbb.Finish(CreateJapaneseLatticePopulatorData(
        lp_fbb, nested_swv, /*monetary_data=*/0, /*time_zone_data=*/0,
        nested_dict));
    return lp_fbb;
  };

  std::vector<std::uint32_t> keys;
  std::vector<float> weights;
  for (std::uint32_t i = 0; i < 400; ++i) {
    keys.push_back(i * 17 + 1);
    weights.push_back(1.0f);
  }
  flatbuffers::FlatBufferBuilder valid_fi_fbb;
  valid_fi_fbb.Finish(subako_nlp::CreateFeatureIndexerData(
      valid_fi_fbb, subako_nlp::BuildFeatureKeysData(keys, valid_fi_fbb),
      subako_nlp::FeatureWeightsData::FeatureWeightsFloats,
      subako_nlp::CreateFeatureWeightsFloats(valid_fi_fbb,
                                             valid_fi_fbb.CreateVector(weights))
          .Union(),
      subako_nlp::FeatureIndexerHashFunction::XXHASH32));
  const auto* valid_fi = flatbuffers::GetRoot<subako_nlp::FeatureIndexerData>(
      valid_fi_fbb.GetBufferPointer());
  const std::vector<std::uint8_t> valid_keys(valid_fi->keys()->begin(),
                                             valid_fi->keys()->end());
  std::vector<std::uint8_t> corrupted_keys = valid_keys;
  for (std::size_t i = 10; i < corrupted_keys.size(); ++i) {
    corrupted_keys[i] = 0;
  }

  flatbuffers::FlatBufferBuilder ok_node_fbb;
  ok_node_fbb.Finish(CreateJapaneseFeatureExtractorData(
      ok_node_fbb,
      CreateJapaneseFeatureExtractorConfig(
          ok_node_fbb, /*left_context_width=*/2, /*salient_dash_tokens_trie=*/0,
          /*version=*/3),
      subako_nlp::CreateFeatureIndexerData(
          ok_node_fbb, ok_node_fbb.CreateVector(valid_keys),
          subako_nlp::FeatureWeightsData::FeatureWeightsFloats,
          subako_nlp::CreateFeatureWeightsFloats(
              ok_node_fbb, ok_node_fbb.CreateVector(weights))
              .Union(),
          subako_nlp::FeatureIndexerHashFunction::XXHASH32)));

  auto make_accent_fbb = [&](std::uint32_t version,
                             const std::vector<std::uint8_t>& key_bytes) {
    flatbuffers::FlatBufferBuilder accent_fbb;
    accent_fbb.Finish(CreateJapaneseAccentFeatureExtractorData(
        accent_fbb,
        CreateJapaneseAccentFeatureExtractorConfig(accent_fbb, version),
        subako_nlp::CreateFeatureIndexerData(
            accent_fbb, accent_fbb.CreateVector(key_bytes),
            subako_nlp::FeatureWeightsData::FeatureWeightsFloats,
            subako_nlp::CreateFeatureWeightsFloats(
                accent_fbb, accent_fbb.CreateVector(weights))
                .Union(),
            subako_nlp::FeatureIndexerHashFunction::XXHASH32)));
    return accent_fbb;
  };

  const flatbuffers::FlatBufferBuilder ok_lp_fbb =
      make_lp_fbb(BuildValidDictionary());
  const flatbuffers::FlatBufferBuilder ok_accent_fbb =
      make_accent_fbb(/*version=*/2, valid_keys);

  // Valid full and pron-only models pass Validate().
  {
    flatbuffers::FlatBufferBuilder model_fbb;
    model_fbb.Finish(
        CreateJapaneseAnalyzerWithLinearNodeAndAccentScorerData(
            model_fbb,
            subako_nlp::CreateVectorFromFlatBufferBuilder(ok_lp_fbb,
                                                          &model_fbb),
            subako_nlp::CreateVectorFromFlatBufferBuilder(ok_node_fbb,
                                                          &model_fbb),
            subako_nlp::CreateVectorFromFlatBufferBuilder(ok_accent_fbb,
                                                          &model_fbb)),
        JapaneseAnalyzerWithLinearNodeAndAccentScorerDataIdentifier());
    ABSL_ASSERT_OK_AND_ASSIGN(
        const OwnedJapaneseAnalyzerLinearResources res,
        OwnedJapaneseAnalyzerLinearResources::BuildFromRoot(
            model_fbb.GetBufferPointer(), model_fbb.GetSize()));
    ABSL_EXPECT_OK(res.Validate());
  }
  {
    flatbuffers::FlatBufferBuilder model_fbb;
    model_fbb.Finish(CreateJapaneseAnalyzerWithLinearNodeScorerData(
                         model_fbb,
                         subako_nlp::CreateVectorFromFlatBufferBuilder(
                             ok_lp_fbb, &model_fbb),
                         subako_nlp::CreateVectorFromFlatBufferBuilder(
                             ok_node_fbb, &model_fbb)),
                     JapaneseAnalyzerWithLinearNodeScorerDataIdentifier());
    ABSL_ASSERT_OK_AND_ASSIGN(
        const OwnedJapaneseAnalyzerLinearPronOnlyResources res,
        OwnedJapaneseAnalyzerLinearPronOnlyResources::BuildFromRoot(
            model_fbb.GetBufferPointer(), model_fbb.GetSize()));
    ABSL_EXPECT_OK(res.Validate());
  }

  // Corrupted dictionary payload passes O(1) BuildFromRoot() and fails
  // Validate() on both full and pron-only models.
  {
    TextDictionary dict;
    Token& entry = *dict.add_entries();
    entry.set_surface("日");
    entry.add_pron_parts()->set_pron("にち");
    entry.add_tags(Token::TAG_VERBATIM);
    flatbuffers::FlatBufferBuilder bad_dict_fbb;
    bad_dict_fbb.Finish(CompileJapaneseLexicon(bad_dict_fbb, dict).value());
    const auto* bad_dict_root =
        flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(
            bad_dict_fbb.GetBufferPointer());
    const auto* entry_data =
        bad_dict_root->entry_list_trie()->entry_list_data();
    ASSERT_NE(entry_data, nullptr);
    ASSERT_GT(entry_data->size(), 0u);
    const std::size_t entry_data_offset =
        entry_data->data() - bad_dict_fbb.GetBufferPointer();
    bad_dict_fbb.GetBufferPointer()[entry_data_offset] = 0x7F;
    const flatbuffers::FlatBufferBuilder bad_lp_fbb = make_lp_fbb(bad_dict_fbb);

    flatbuffers::FlatBufferBuilder full_fbb;
    full_fbb.Finish(
        CreateJapaneseAnalyzerWithLinearNodeAndAccentScorerData(
            full_fbb,
            subako_nlp::CreateVectorFromFlatBufferBuilder(bad_lp_fbb,
                                                          &full_fbb),
            subako_nlp::CreateVectorFromFlatBufferBuilder(ok_node_fbb,
                                                          &full_fbb),
            subako_nlp::CreateVectorFromFlatBufferBuilder(ok_accent_fbb,
                                                          &full_fbb)),
        JapaneseAnalyzerWithLinearNodeAndAccentScorerDataIdentifier());
    ABSL_ASSERT_OK_AND_ASSIGN(
        const OwnedJapaneseAnalyzerLinearResources full_res,
        OwnedJapaneseAnalyzerLinearResources::BuildFromRoot(
            full_fbb.GetBufferPointer(), full_fbb.GetSize()));
    EXPECT_THAT(full_res.Validate(),
                StatusIs(absl::StatusCode::kInvalidArgument));

    flatbuffers::FlatBufferBuilder pron_fbb;
    pron_fbb.Finish(CreateJapaneseAnalyzerWithLinearNodeScorerData(
                        pron_fbb,
                        subako_nlp::CreateVectorFromFlatBufferBuilder(
                            bad_lp_fbb, &pron_fbb),
                        subako_nlp::CreateVectorFromFlatBufferBuilder(
                            ok_node_fbb, &pron_fbb)),
                    JapaneseAnalyzerWithLinearNodeScorerDataIdentifier());
    ABSL_ASSERT_OK_AND_ASSIGN(
        const OwnedJapaneseAnalyzerLinearPronOnlyResources pron_res,
        OwnedJapaneseAnalyzerLinearPronOnlyResources::BuildFromRoot(
            pron_fbb.GetBufferPointer(), pron_fbb.GetSize()));
    EXPECT_THAT(pron_res.Validate(),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Version-1 accent scorer with corrupted keys skips eager edge-weight cache
  // building in BuildFromRoot(), so Validate() must catch it.
  {
    const flatbuffers::FlatBufferBuilder bad_v1_accent_fbb =
        make_accent_fbb(/*version=*/1, corrupted_keys);
    flatbuffers::FlatBufferBuilder model_fbb;
    model_fbb.Finish(
        CreateJapaneseAnalyzerWithLinearNodeAndAccentScorerData(
            model_fbb,
            subako_nlp::CreateVectorFromFlatBufferBuilder(ok_lp_fbb,
                                                          &model_fbb),
            subako_nlp::CreateVectorFromFlatBufferBuilder(ok_node_fbb,
                                                          &model_fbb),
            subako_nlp::CreateVectorFromFlatBufferBuilder(bad_v1_accent_fbb,
                                                          &model_fbb)),
        JapaneseAnalyzerWithLinearNodeAndAccentScorerDataIdentifier());
    ABSL_ASSERT_OK_AND_ASSIGN(
        const OwnedJapaneseAnalyzerLinearResources res,
        OwnedJapaneseAnalyzerLinearResources::BuildFromRoot(
            model_fbb.GetBufferPointer(), model_fbb.GetSize()));
    EXPECT_THAT(res.Validate(), StatusIs(absl::StatusCode::kInvalidArgument));
  }
}

}  // namespace
}  // namespace mecari
