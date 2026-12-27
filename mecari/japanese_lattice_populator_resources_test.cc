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
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/status/statusor.h"
#include "flatbuffers/buffer.h"
#include "flatbuffers/flatbuffer_builder.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "mecari/corpus.pb.h"
#include "mecari/counter_suffix/suffix_word_map.lite.fbs.h"
#include "mecari/counter_suffix/suffix_word_verbalizer.lite.fbs.h"
#include "mecari/counter_suffix/suffix_word_verbalizer_rules.lite.fbs.h"
#include "mecari/japanese_lattice_populator.lite.fbs.h"
#include "mecari/lexicon/builder/japanese_lexicon_builder.h"
#include "mecari/lexicon/japanese_lexicon.h"
#include "mecari/lexicon/japanese_lexicon_data.lite.fbs.h"
#include "mecari/pron_type.h"
#include "mecari/semiotic/japanese_monetary_data/japanese_monetary_data.lite.fbs.h"
#include "mecari/semiotic/time_zone_data/time_zone_data.lite.fbs.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"
#include "subako_nlp/flatbuffers/flatbuffers_build.h"
#include "subako_nlp/hamlex/builder/trie_builder.h"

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
      OwnedJapaneseLatticePopulatorResources::Build(
          root, {}, HamlexJapaneseLexicon::ValidationMode::kFull));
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

}  // namespace
}  // namespace mecari
