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

#include "mecari/importers/make_mecab_unidic_model.h"

#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "absl/log/check.h"
#include "absl/status/status_matchers.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "flatbuffers/buffer.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "mecari/filesystem.h"
#include "mecari/importers/dictionary_exclude.h"
#include "mecari/japanese_lattice_populator.h"
#include "mecari/japanese_lattice_populator_resources.h"
#include "mecari/lexicon/japanese_lexicon.h"
#include "mecari/lexicon/japanese_lexicon_data.lite.fbs.h"
#include "mecari/mecab_mozc/japanese_analyzer_mecab.h"
#include "mecari/mecab_mozc/japanese_lattice_mecab.h"
#include "mecari/mecab_mozc/japanese_node_mecab.h"
#include "mecari/mecab_mozc/mecab_context_info.h"
#include "mecari/mecab_mozc/transition_matrix.h"
#include "mecari/mecab_mozc/transition_matrix.lite.fbs.h"
#include "mecari/pron_type.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"
#include "subako_nlp/text_lattice/viterbi_decoder.h"

namespace mecari {
namespace {

using ::testing::ElementsAre;
using ::testing::Pair;

void WriteSyntheticUnidicDir(absl::string_view dir,
                             bool add_bogus_mozc_bonus = false) {
  ABSL_ASSERT_OK(filesystem::RecursivelyCreateDir(dir));

  // 25x25 matrix so UniDic IDs (1..18) and raw Mozc test IDs (19..20) all fit.
  std::string matrix = "25 25\n";
  for (int l = 0; l < 25; ++l) {
    for (int r = 0; r < 25; ++r) {
      int cost = 0;
      // Simulate a bogus negative transition cost when an unremapped Mozc ID
      // (19 or 20) indexes into an unrelated UniDic row/column.
      if (add_bogus_mozc_bonus && (l == 19 || l == 20 || r == 19 || r == 20)) {
        cost = -5800;
      }
      absl::StrAppend(&matrix, l, " ", r, " ", cost, "\n");
    }
  }
  ABSL_ASSERT_OK(
      filesystem::SetContents(absl::StrCat(dir, "/matrix.def"), matrix));

  ABSL_ASSERT_OK(filesystem::SetContents(
      absl::StrCat(dir, "/unk.def"),
      "DEFAULT,1,2,3958,補助記号,一般,*,*,*,*\n"
      "NUMERIC,17,18,10763,名詞,数詞,*,*,*,*\n"
      "KATAKANA,3,4,9859,名詞,普通名詞,一般,*,*,*\n"
      "KATAKANA,7,8,12580,名詞,普通名詞,サ変可能,*,*,*\n"
      "KATAKANA,9,10,13013,名詞,固有名詞,一般,*,*,*\n"
      "KATAKANA,11,12,13173,名詞,固有名詞,人名,一般,*,*\n"
      "KATAKANA,13,14,14691,名詞,固有名詞,地名,一般,*,*\n"
      "KATAKANA,15,16,13557,名詞,固有名詞,組織名,*,*,*\n"
      "KATAKANA,21,22,12715,感動詞,一般,*,*,*,*\n"));
}

std::vector<std::pair<std::string, DictionaryMecabContextInfo>> GetEntries(
    const HamlexJapaneseLexicon& lexicon, absl::string_view surface) {
  std::vector<std::pair<std::string, DictionaryMecabContextInfo>> entries;
  for (const HamlexJapaneseLexicon::Entry& entry : lexicon[surface]) {
    EXPECT_TRUE(entry.mecab_context_info.has_value()) << surface;
    if (!entry.mecab_context_info.has_value()) continue;
    std::string pron;
    for (const auto& part : entry.pronunciation) {
      pron.append(part.pron);
    }
    entries.emplace_back(std::move(pron), *entry.mecab_context_info);
  }
  return entries;
}

std::vector<std::pair<std::string, std::string>> AnalyzeTokens(
    const HamlexJapaneseLexicon& lexicon,
    const TransitionMatrix& transition_matrix, absl::string_view text) {
  JapaneseLatticeMecab lattice;
  CHECK_OK(lattice.SetText(text));
  JapaneseLatticePopulator<JapaneseLatticeMecab> populator(
      JapaneseLatticePopulatorResources{
          .dictionary = &lexicon,
          .pron_type = PronType::kProns,
      },
      &lattice);
  CHECK_OK(populator.PopulateNodes());
  subako_nlp::TextLatticeViterbiDecoder<JapaneseLatticeMecab> decoder(
      JapaneseAnalyzerMecab<JapaneseLatticeMecab>::ScoringFunction(
          &transition_matrix));
  std::vector<std::pair<std::string, std::string>> tokens;
  for (const JapaneseNodeMecab* node : decoder.Decode(lattice)) {
    tokens.emplace_back(std::string(node->surface()), node->concat_pron());
  }
  return tokens;
}

TEST(MakeMecabUnidicModelTest,
     AssignsDefaultAttributesPreservesExplicitAndRemovesDuplicates) {
  const std::string unidic_dir =
      absl::StrCat(::testing::TempDir(), "/unidic_attrs");
  WriteSyntheticUnidicDir(unidic_dir);

  const std::string dict_path = absl::StrCat(unidic_dir, "/dict.ltsv");
  ABSL_ASSERT_OK(filesystem::SetContents(
      dict_path,
      // Attributed UniDic-like entries:
      "surface:真面目\tpron:まじめ_0\tcost:9613\tlid:5\trid:6\n"
      "surface:目\tpron:め_1\tcost:8774\tlid:5\trid:6\n"
      // Unattributed manual entries (regular + special pron):
      "surface:真面\tpron:まとも_0\n"
      "surface:大志生木\tpron:おーじゅーき_3\tkeep:true\n"
      "surface:、\tpron:sil-m\n"
      "surface:、\tpron:とーてん_1\ttags:EMOJI\tkeep:true\n"
      // Explicit cost with lid=0, rid=0 (receives default UniDic lid/rid while
      // preserving explicit cost):
      "surface:W\tpron:うぇーすと_0\tcost:-5000\n"
      "surface:月\tpron:げつよーび_3\tcost:6000\n"
      "surface:。\tpron:sil-m\tcost:1500\n"
      // Unattributed duplicate of an attributed entry (must be deduplicated
      // BEFORE defaults are assigned):
      "surface:真面目\tpron:まじめ_0\n"));

  ABSL_ASSERT_OK_AND_ASSIGN(
      const MakeMecabUnidicModelResult result,
      MakeMecabUnidicModel(unidic_dir, PronType::kProns, dict_path));

  ABSL_ASSERT_OK_AND_ASSIGN(
      const HamlexJapaneseLexicon lexicon,
      HamlexJapaneseLexicon::From(
          flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(
              result.dictionary.GetBufferPointer())));

  // Deduplication happened before defaults: only 1 entry for 真面目 with
  // original attributes.
  const auto majime = GetEntries(lexicon, "真面目");
  ASSERT_EQ(majime.size(), 1);
  EXPECT_EQ(majime[0].first, "まじめ");
  EXPECT_EQ(majime[0].second.lid, 5);
  EXPECT_EQ(majime[0].second.rid, 6);
  EXPECT_EQ(majime[0].second.cost, 9613);

  // Unattributed regular entries get KATAKANA 普通名詞,一般 defaults.
  const auto matomo = GetEntries(lexicon, "真面");
  ASSERT_EQ(matomo.size(), 1);
  EXPECT_EQ(matomo[0].second.lid, 3);
  EXPECT_EQ(matomo[0].second.rid, 4);
  EXPECT_EQ(matomo[0].second.cost, 9859);

  const auto ojiuki = GetEntries(lexicon, "大志生木");
  ASSERT_EQ(ojiuki.size(), 1);
  EXPECT_EQ(ojiuki[0].second.lid, 3);
  EXPECT_EQ(ojiuki[0].second.rid, 4);
  EXPECT_EQ(ojiuki[0].second.cost, 9859);

  // Special-pron entry gets DEFAULT (補助記号) while emoji reading gets regular
  // default.
  const auto comma = GetEntries(lexicon, "、");
  ASSERT_EQ(comma.size(), 2);
  for (const auto& [pron, info] : comma) {
    if (pron == "sil-m") {
      EXPECT_EQ(info.lid, 1);
      EXPECT_EQ(info.rid, 2);
      EXPECT_EQ(info.cost, 3958);
    } else {
      EXPECT_EQ(pron, "とーてん");
      EXPECT_EQ(info.lid, 3);
      EXPECT_EQ(info.rid, 4);
      EXPECT_EQ(info.cost, 9859);
    }
  }

  // Explicit cost-only entries get default UniDic lid/rid while preserving
  // their explicit cost; CaseFoldDictionary merges single-pron ASCII "W" into
  // lowercase "w".
  const auto w_entries = GetEntries(lexicon, "w");
  ASSERT_EQ(w_entries.size(), 1);
  EXPECT_EQ(w_entries[0].second.lid, 3);
  EXPECT_EQ(w_entries[0].second.rid, 4);
  EXPECT_EQ(w_entries[0].second.cost, -5000);

  const auto mon_entries = GetEntries(lexicon, "月");
  ASSERT_EQ(mon_entries.size(), 1);
  EXPECT_EQ(mon_entries[0].second.lid, 3);
  EXPECT_EQ(mon_entries[0].second.rid, 4);
  EXPECT_EQ(mon_entries[0].second.cost, 6000);

  const auto period_entries = GetEntries(lexicon, "。");
  ASSERT_EQ(period_entries.size(), 1);
  EXPECT_EQ(period_entries[0].second.lid, 1);
  EXPECT_EQ(period_entries[0].second.rid, 2);
  EXPECT_EQ(period_entries[0].second.cost, 1500);
}

TEST(MakeMecabUnidicModelTest,
     UnattributedManualEntriesDoNotHijackUnidicCompounds) {
  const std::string unidic_dir =
      absl::StrCat(::testing::TempDir(), "/unidic_viterbi");
  WriteSyntheticUnidicDir(unidic_dir);

  const std::string dict_path = absl::StrCat(unidic_dir, "/dict.ltsv");
  ABSL_ASSERT_OK(filesystem::SetContents(
      dict_path,
      "surface:真面目\tpron:まじめ_0\tcost:9613\tlid:5\trid:6\n"
      "surface:目\tpron:め_1\tcost:8774\tlid:5\trid:6\n"
      "surface:真面\tpron:まとも_0\n"
      "surface:大志生木\tpron:おーじゅーき_3\n"
      "surface:、\tpron:sil-m\n"
      "surface:、\tpron:とーてん_1\ttags:EMOJI\tkeep:true\n"));

  ABSL_ASSERT_OK_AND_ASSIGN(
      const MakeMecabUnidicModelResult result,
      MakeMecabUnidicModel(unidic_dir, PronType::kProns, dict_path));

  ABSL_ASSERT_OK_AND_ASSIGN(
      const HamlexJapaneseLexicon lexicon,
      HamlexJapaneseLexicon::From(
          flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(
              result.dictionary.GetBufferPointer())));
  const TransitionMatrix transition_matrix(
      flatbuffers::GetRoot<TransitionMatrixData>(
          result.transition_matrix.GetBufferPointer()));
  ABSL_ASSERT_OK(transition_matrix.status());

  // Unattributed 真面 must not hijack 真面目 into 真面 + 目.
  EXPECT_THAT(AnalyzeTokens(lexicon, transition_matrix, "真面目"),
              ElementsAre(Pair("真面目", "まじめ")));
  // Standalone manual entries still match cleanly.
  EXPECT_THAT(AnalyzeTokens(lexicon, transition_matrix, "真面"),
              ElementsAre(Pair("真面", "まとも")));
  EXPECT_THAT(AnalyzeTokens(lexicon, transition_matrix, "大志生木"),
              ElementsAre(Pair("大志生木", "おーじゅーき")));
  // Special-pron punctuation beats emoji verbalization.
  EXPECT_THAT(AnalyzeTokens(lexicon, transition_matrix, "、"),
              ElementsAre(Pair("、", "sil-m")));
}

TEST(MakeMecabUnidicModelTest, RemapsMozcEntriesToUnidicPosAndCalibratesCost) {
  const std::string unidic_dir =
      absl::StrCat(::testing::TempDir(), "/unidic_mozc_remap");
  WriteSyntheticUnidicDir(unidic_dir);

  const std::string dict_path = absl::StrCat(unidic_dir, "/dict.ltsv");
  ABSL_ASSERT_OK(filesystem::SetContents(
      dict_path,
      // Person-name Mozc entries with two costs to verify ranking preservation:
      "surface:照\tpron:あきら_1\tpos:名詞,固有名詞,人名,名,*,*,*\tcost:4419\t"
      "lid:19\trid:19\tsummary:mozc:照:あきら\n"
      "surface:照\tpron:てらす_0\tpos:名詞,固有名詞,人名,名,*,*,*\tcost:6167\t"
      "lid:19\trid:19\tsummary:mozc:照:てらす\n"
      // Pipe-separated compound Mozc POS (人名 | 組織):
      "surface:山田組\tpron:やまだぐみ_0\t"
      "pos:名詞,固有名詞,人名,姓,*,*,*|名詞,固有名詞,組織,*,*,*,*\tcost:8000\t"
      "lid:19\trid:20\tsummary:mozc:山田組:やまだぐみ\n"
      // IPADic 7-field POS entry without mozc: summary (e.g. en.ltsv nights):
      "surface:nights\tpron:ないつ_0\tpos:名詞,一般,*,*,*,*,*\tcost:7707\t"
      "lid:20\trid:20\n"
      // Mozc forced negative cost (e.g. iPhone -32767) must preserve cost:
      "surface:iPhone\tpron:あいふぉん_1\tpos:名詞,固有名詞,一般,*,*,*,*\t"
      "cost:-32767\tlid:19\trid:19\tsummary:mozc:iPhone:あいふぉん\n"
      // High raw Mozc cost above unk base must not be lowered:
      "surface:稀語\tpron:きご_1\tpos:名詞,サ変接続,*,*,*,*,*\tcost:20000\t"
      "lid:20\trid:20\tsummary:mozc:稀語:きご\n"
      // Place name (地域), numeric (名詞,数), interjection (感動詞), and
      // INT16_MAX clamping:
      "surface:白楽\tpron:はくらく_2\tpos:名詞,固有名詞,地域,一般,*,*,*\t"
      "cost:6000\tlid:19\trid:19\tsummary:mozc:白楽:はくらく\n"
      "surface:数詞例\tpron:すーしれー_3\tpos:名詞,数,*,*,*,*,*\tcost:5000\t"
      "lid:19\trid:19\tsummary:mozc:数詞例:すーしれー\n"
      "surface:わーい\tpron:わーい_1\tpos:感動詞,*,*,*,*,*,*\tcost:4000\t"
      "lid:19\trid:19\tsummary:mozc:わーい:わーい\n"
      "surface:超稀語\tpron:ちょーきご_1\tpos:名詞,固有名詞,地域,一般,*,*,*\t"
      "cost:35000\tlid:19\trid:19\tsummary:mozc:超稀語:ちょーきご\n"));

  ABSL_ASSERT_OK_AND_ASSIGN(
      const MakeMecabUnidicModelResult result,
      MakeMecabUnidicModel(unidic_dir, PronType::kProns, dict_path));
  ABSL_ASSERT_OK_AND_ASSIGN(
      const HamlexJapaneseLexicon lexicon,
      HamlexJapaneseLexicon::From(
          flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(
              result.dictionary.GetBufferPointer())));

  // Person-name entries remap to 人名 (11, 12, base=13173) and keep ranking.
  const auto teru = GetEntries(lexicon, "照");
  ASSERT_EQ(teru.size(), 2);
  int16_t akira_cost = 0;
  int16_t terasu_cost = 0;
  for (const auto& [pron, info] : teru) {
    EXPECT_EQ(info.lid, 11);
    EXPECT_EQ(info.rid, 12);
    if (pron == "あきら") {
      akira_cost = info.cost;
    } else {
      EXPECT_EQ(pron, "てらす");
      terasu_cost = info.cost;
    }
  }
  EXPECT_EQ(akira_cost, 13173 + 4419 / 8);
  EXPECT_EQ(terasu_cost, 13173 + 6167 / 8);
  EXPECT_LT(akira_cost, terasu_cost);

  // Pipe-separated compound POS uses left lid (人名=11), right rid (組織=16),
  // and average base cost ((13173 + 13557) / 2 = 13365).
  const auto yamadagumi = GetEntries(lexicon, "山田組");
  ASSERT_EQ(yamadagumi.size(), 1);
  EXPECT_EQ(yamadagumi[0].second.lid, 11);
  EXPECT_EQ(yamadagumi[0].second.rid, 16);
  EXPECT_EQ(yamadagumi[0].second.cost, (13173 + 13557) / 2 + 8000 / 8);

  // IPADic 7-field entry without mozc: summary remaps to 普通名詞,一般 (3, 4).
  const auto nights = GetEntries(lexicon, "nights");
  ASSERT_EQ(nights.size(), 1);
  EXPECT_EQ(nights[0].second.lid, 3);
  EXPECT_EQ(nights[0].second.rid, 4);
  EXPECT_EQ(nights[0].second.cost, 9859 + 7707 / 8);

  // Negative forced cost is preserved while lid/rid remap to 固有名詞,一般.
  const auto iphone = GetEntries(lexicon, "iPhone");
  ASSERT_EQ(iphone.size(), 1);
  EXPECT_EQ(iphone[0].second.lid, 9);
  EXPECT_EQ(iphone[0].second.rid, 10);
  EXPECT_EQ(iphone[0].second.cost, -32767);

  // High raw Mozc cost above base + cost/8 is not lowered.
  const auto kigo = GetEntries(lexicon, "稀語");
  ASSERT_EQ(kigo.size(), 1);
  EXPECT_EQ(kigo[0].second.lid, 7);
  EXPECT_EQ(kigo[0].second.rid, 8);
  EXPECT_EQ(kigo[0].second.cost, 20000);

  // Place name (地域) remaps to 地名 (13, 14, base=14691).
  const auto hakuraku = GetEntries(lexicon, "白楽");
  ASSERT_EQ(hakuraku.size(), 1);
  EXPECT_EQ(hakuraku[0].second.lid, 13);
  EXPECT_EQ(hakuraku[0].second.rid, 14);
  EXPECT_EQ(hakuraku[0].second.cost, 14691 + 6000 / 8);

  // Numeric (名詞,数) remaps to NUMERIC (17, 18, base=10763).
  const auto numeric = GetEntries(lexicon, "数詞例");
  ASSERT_EQ(numeric.size(), 1);
  EXPECT_EQ(numeric[0].second.lid, 17);
  EXPECT_EQ(numeric[0].second.rid, 18);
  EXPECT_EQ(numeric[0].second.cost, 10763 + 5000 / 8);

  // Interjection (感動詞) remaps to KATAKANA 感動詞,一般 (21, 22, base=12715).
  const auto interjection = GetEntries(lexicon, "わーい");
  ASSERT_EQ(interjection.size(), 1);
  EXPECT_EQ(interjection[0].second.lid, 21);
  EXPECT_EQ(interjection[0].second.rid, 22);
  EXPECT_EQ(interjection[0].second.cost, 12715 + 4000 / 8);

  // Excessively high calibrated cost clamps to INT16_MAX.
  const auto clamped = GetEntries(lexicon, "超稀語");
  ASSERT_EQ(clamped.size(), 1);
  EXPECT_EQ(clamped[0].second.lid, 13);
  EXPECT_EQ(clamped[0].second.rid, 14);
  EXPECT_EQ(clamped[0].second.cost, std::numeric_limits<int16_t>::max());
}

TEST(MakeMecabUnidicModelTest, DirectUnidicLoadRespectsExcludedEntries) {
  const std::string unidic_dir =
      absl::StrCat(::testing::TempDir(), "/unidic_direct_exclude");
  WriteSyntheticUnidicDir(unidic_dir);
  ABSL_ASSERT_OK(filesystem::SetContents(
      absl::StrCat(unidic_dir, "/lex.csv"),
      "８０１,5,6,5697,名詞,普通名詞,一般,*,*,*,ヤオイ,８０１,８０１,ヤオイ,"
      "８０１,ヤオイ,漢,*,*,*,*,*,*,体,ヤオイ,ヤオイ,ヤオイ,ヤオイ,0,C1,*,1,"
      "1\n"
      "三星,5,6,7861,名詞,固有名詞,一般,*,*,*,ミホシ,三星,三星,ミホシ,三星,"
      "ミホシ,固,*,*,*,*,*,*,固有名,ミホシ,ミホシ,ミホシ,ミホシ,*,*,*,2,2\n"
      "三星,5,6,9579,名詞,固有名詞,人名,姓,*,*,ミツボシ,ミツボシ,三星,"
      "ミツボシ,三星,ミツボシ,固,*,*,*,*,*,*,姓,ミツボシ,ミツボシ,ミツボシ,"
      "ミツボシ,2,*,*,3,3\n"));

  import::DictionaryExcludeList excluded;
  excluded.surfaces.insert("801");
  excluded.surface_prons.emplace("三星", "みほし");

  ABSL_ASSERT_OK_AND_ASSIGN(
      const MakeMecabUnidicModelResult result,
      MakeMecabUnidicModel(unidic_dir, PronType::kReadings,
                           /*dictionary_paths=*/"",
                           /*pron_aligner_data=*/nullptr, &excluded));
  ABSL_ASSERT_OK_AND_ASSIGN(
      const HamlexJapaneseLexicon lexicon,
      HamlexJapaneseLexicon::From(
          flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(
              result.dictionary.GetBufferPointer())));

  EXPECT_TRUE(GetEntries(lexicon, "801").empty());
  const auto mitsuboshi = GetEntries(lexicon, "三星");
  ASSERT_EQ(mitsuboshi.size(), 1);
  EXPECT_EQ(mitsuboshi[0].first, "みつぼし");
}

TEST(MakeMecabUnidicModelTest, RemappedMozcEntriesDoNotHijackUnidicWords) {
  const std::string unidic_dir =
      absl::StrCat(::testing::TempDir(), "/unidic_mozc_viterbi");
  WriteSyntheticUnidicDir(unidic_dir, /*add_bogus_mozc_bonus=*/true);

  const std::string dict_path = absl::StrCat(unidic_dir, "/dict.ltsv");
  ABSL_ASSERT_OK(filesystem::SetContents(
      dict_path,
      // UniDic entries:
      "surface:古木\tpron:こぼく_0\tcost:9155\tlid:5\trid:6\n"
      "surface:会長\tpron:かいちょー_0\tcost:11653\tlid:5\trid:6\n"
      "surface:長\tpron:ちょー_1\tcost:9737\tlid:5\trid:6\n"
      "surface:日向\tpron:にっこー_1\tcost:9943\tlid:5\trid:6\n"
      "surface:寿司\tpron:すし_1\tcost:7112\tlid:5\trid:6\n"
      // Unattributed manual entry:
      "surface:小龍包\tpron:しょーろんぽー_3\n"
      // Mozc entries with raw Mozc IDs (19/20) that would receive bogus -5800
      // transitions and low IPADic costs if not remapped:
      "surface:古\tpron:ひさし_0\tpos:名詞,固有名詞,人名,名,*,*,*\tcost:4811\t"
      "lid:19\trid:19\tsummary:mozc:古:ひさし\n"
      "surface:木\tpron:すなお_1\tpos:名詞,固有名詞,人名,名,*,*,*\tcost:4146\t"
      "lid:19\trid:19\tsummary:mozc:木:すなお\n"
      "surface:会\tpron:あい_1\tpos:名詞,固有名詞,人名,姓,*,*,*\tcost:5688\t"
      "lid:20\trid:20\tsummary:mozc:会:あい\n"
      "surface:日向\tpron:ひむかい_2\tpos:名詞,固有名詞,地域,一般,*,*,*\t"
      "cost:5603\tlid:20\trid:20\tsummary:mozc:日向:ひむかい\n"
      "surface:小龍\tpron:こたき_1\tpos:名詞,固有名詞,人名,姓,*,*,*\t"
      "cost:5430\tlid:20\trid:20\tsummary:mozc:小龍:こたき\n"
      "surface:包\tpron:ぱお_0\tpos:名詞,固有名詞,人名,姓,*,*,*\tcost:6534\t"
      "lid:20\trid:20\tsummary:mozc:包:ぱお\n"));

  ABSL_ASSERT_OK_AND_ASSIGN(
      const MakeMecabUnidicModelResult result,
      MakeMecabUnidicModel(unidic_dir, PronType::kProns, dict_path));
  ABSL_ASSERT_OK_AND_ASSIGN(
      const HamlexJapaneseLexicon lexicon,
      HamlexJapaneseLexicon::From(
          flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(
              result.dictionary.GetBufferPointer())));
  const TransitionMatrix transition_matrix(
      flatbuffers::GetRoot<TransitionMatrixData>(
          result.transition_matrix.GetBufferPointer()));
  ABSL_ASSERT_OK(transition_matrix.status());

  EXPECT_THAT(AnalyzeTokens(lexicon, transition_matrix, "古木会長"),
              ElementsAre(Pair("古木", "こぼく"), Pair("会長", "かいちょー")));
  EXPECT_THAT(AnalyzeTokens(lexicon, transition_matrix, "日向寿司"),
              ElementsAre(Pair("日向", "にっこー"), Pair("寿司", "すし")));
  EXPECT_THAT(AnalyzeTokens(lexicon, transition_matrix, "小龍包"),
              ElementsAre(Pair("小龍包", "しょーろんぽー")));
}

TEST(MakeMecabUnidicModelTest,
     ExplicitCostWithoutContextIdsBeatsSplitAndMozcDuplicate) {
  const std::string unidic_dir =
      absl::StrCat(::testing::TempDir(), "/unidic_explicit_cost_override");
  WriteSyntheticUnidicDir(unidic_dir);

  // Give UniDic rid=6 -> lid=5 a strong negative transition (-4500) so a
  // 2-token split (8483 + 5478 - 4500 = 9461) would beat default cost 9859,
  // while an explicit cost:1000 single token wins cleanly.
  std::string matrix = "25 25\n";
  for (int l = 0; l < 25; ++l) {
    for (int r = 0; r < 25; ++r) {
      const int cost = (l == 6 && r == 5) ? -4500 : 0;
      absl::StrAppend(&matrix, l, " ", r, " ", cost, "\n");
    }
  }
  ABSL_ASSERT_OK(
      filesystem::SetContents(absl::StrCat(unidic_dir, "/matrix.def"), matrix));

  const std::string dict_path = absl::StrCat(unidic_dir, "/dict.ltsv");
  ABSL_ASSERT_OK(filesystem::SetContents(
      dict_path,
      // UniDic components:
      "surface:三田\tpron:さんだ_0\tcost:8483\tlid:5\trid:6\n"
      "surface:三田\tpron:みた_0\tcost:8545\tlid:5\trid:6\n"
      "surface:駅\tpron:えき_1\tcost:5478\tlid:5\trid:6\n"
      "surface:は\tpron:わ_0\tcost:1000\tlid:23\trid:24\n"
      // Curated explicit-cost entries without lid/rid:
      "surface:三田駅\tpron:みたえき_2\tcost:1000\n"
      "surface:三田駅\tpron:さんだえき_3\tcost:1000\n"
      // Higher-cost Mozc duplicate of the same (surface, pron):
      "surface:三田駅\tpron:さんだえき_3\tpos:名詞,固有名詞,地域,一般,*,*,*\t"
      "cost:5498\tlid:19\trid:19\tsummary:mozc:三田駅:さんだえき\n"));

  ABSL_ASSERT_OK_AND_ASSIGN(
      const MakeMecabUnidicModelResult result,
      MakeMecabUnidicModel(unidic_dir, PronType::kProns, dict_path));
  ABSL_ASSERT_OK_AND_ASSIGN(
      const HamlexJapaneseLexicon lexicon,
      HamlexJapaneseLexicon::From(
          flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(
              result.dictionary.GetBufferPointer())));
  const TransitionMatrix transition_matrix(
      flatbuffers::GetRoot<TransitionMatrixData>(
          result.transition_matrix.GetBufferPointer()));
  ABSL_ASSERT_OK(transition_matrix.status());

  // Both curated explicit-cost entries keep cost:1000 and receive default
  // UniDic lid/rid (3, 4), and さんだえき is not dropped despite the Mozc
  // duplicate.
  const auto mita_eki = GetEntries(lexicon, "三田駅");
  bool saw_curated_mita = false;
  bool saw_curated_sanda = false;
  bool saw_mozc_sanda = false;
  for (const auto& [pron, info] : mita_eki) {
    if (pron == "みたえき" && info.lid == 3 && info.rid == 4 &&
        info.cost == 1000) {
      saw_curated_mita = true;
    } else if (pron == "さんだえき" && info.lid == 3 && info.rid == 4 &&
               info.cost == 1000) {
      saw_curated_sanda = true;
    } else if (pron == "さんだえき" && info.lid == 13 && info.rid == 14 &&
               info.cost == 14691 + 5498 / 8) {
      saw_mozc_sanda = true;
    }
  }
  EXPECT_TRUE(saw_curated_mita);
  EXPECT_TRUE(saw_curated_sanda);
  EXPECT_TRUE(saw_mozc_sanda);

  // Viterbi selects single-token 三田駅 instead of splitting into 三田 + 駅.
  const auto tokens = AnalyzeTokens(lexicon, transition_matrix, "三田駅は");
  ASSERT_EQ(tokens.size(), 2);
  EXPECT_EQ(tokens[0].first, "三田駅");
  EXPECT_THAT(tokens[1], Pair("は", "わ"));
}

}  // namespace
}  // namespace mecari
