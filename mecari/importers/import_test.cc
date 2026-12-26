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

#include "mecari/importers/import.h"

#include <cstddef>
#include <cstdint>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

#include "absl/algorithm/container.h"
#include "absl/log/check.h"
#include "absl/status/status_matchers.h"
#include "absl/strings/string_view.h"
#include "flatbuffers/buffer.h"
#include "flatbuffers/flatbuffer_builder.h"
#include "flatbuffers/vector.h"
#include "gloop/util/coding/elias_fano/coding.h"
#include "gloop/util/coding/elias_fano/options.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "mecari/corpus.pb.h"
#include "mecari/importers/dictionary_exclude.h"
#include "mecari/pron_converter/pron_aligner_data.h"
#include "mecari/pron_converter/pron_aligner_data.lite.fbs.h"
#include "mecari/pron_type.h"
#include "mecari/testing/get_runfiles_dir.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"

namespace mecari::import {
namespace {

using ::testing::Pair;
using ::testing::UnorderedElementsAre;

constexpr absl::string_view kUnidicExcludeTsvPath =
    "mecari/mecari/importers/unidic_exclude.tsv";

DictionaryExcludeList LoadCheckedInUnidicExcludeList() {
  const std::string path =
      ::mecari::testing::GetDataDependencyFilepath(kUnidicExcludeTsvPath);
  const auto exclude_list =
      LoadDictionaryExcludeList(path, /*allow_surface_only=*/true);
  CHECK_OK(exclude_list);
  return *exclude_list;
}

flatbuffers::FlatBufferBuilder MakeTestPronAlignerDataBuffer() {
  const std::vector<std::pair<absl::string_view, absl::string_view>> kPairs = {
      {"い", "い"}, {"う", "う"}, {"ゆ", "ゆ"}, {"ー", "ー"},
      {"あ", "あ"}, {"こ", "こ"}, {"み", "み"}, {"よ", "よ"},
      {"ろ", "ろ"}, {"ふ", "ふ"}, {"ふ", "う"}, {"ふ", "ー"},
  };
  std::vector<uint64_t> fps;
  fps.reserve(kPairs.size());
  for (const auto& [surface, pron] : kPairs) {
    fps.push_back(
        japanese_pron_aligner::PronAlignerData::Fingerprint(surface, pron));
  }
  absl::c_sort(fps);

  elias_fano::Encoder2 encoder(static_cast<elias_fano::Options::Index>(
      elias_fano::Options::ZEROS | elias_fano::Options::ONES));
  for (const uint64_t fp : fps) {
    CHECK(encoder.Append(fp));
  }
  const absl::string_view encoded_fps = encoder.Finalize();

  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceVectorAlignment(encoded_fps.size(), sizeof(uint8_t), 8);
  const flatbuffers::Offset<flatbuffers::Vector<uint8_t>> fb_fps =
      fbb.CreateVector(reinterpret_cast<const uint8_t*>(encoded_fps.data()),
                       encoded_fps.size());
  const flatbuffers::Offset<flatbuffers::Vector<uint16_t>> fb_costs =
      fbb.CreateVector<uint16_t>(fps.size(), [](std::size_t) { return 0; });
  fbb.Finish(
      japanese_pron_aligner::CreatePronAlignerDataFbs(fbb, fb_fps, fb_costs));
  return fbb;
}

TEST(ImportTest, InitializeTokenTenjiSayIu) {
  const flatbuffers::FlatBufferBuilder fbb = MakeTestPronAlignerDataBuffer();
  ABSL_ASSERT_OK_AND_ASSIGN(
      const japanese_pron_aligner::PronAlignerData aligner_data,
      japanese_pron_aligner::PronAlignerData::FromFlatBuffer(
          {fbb.GetBufferPointer(), fbb.GetSize()}));

  auto get_pron = [&](absl::string_view surface, absl::string_view reading,
                      absl::string_view pron, PronType pron_type) {
    Token token;
    EXPECT_TRUE(InitializeToken(surface, reading, pron, pron_type, &token,
                                &aligner_data));
    return token.pron_parts(0).pron();
  };

  EXPECT_EQ(get_pron("言う", "ユウ", "ユー", PronType::kTenji), "いう");
  EXPECT_EQ(get_pron("言う", "ユー", "ユー", PronType::kTenji), "いう");
  EXPECT_EQ(get_pron("言う", "イウ", "イウ", PronType::kTenji), "いう");
  EXPECT_EQ(get_pron("言う", "イウ", "ユー", PronType::kTenji), "いう");
  EXPECT_EQ(get_pron("言う", "ユウ", "", PronType::kTenji), "いう");
  EXPECT_EQ(get_pron("言う", "ユウ", "ユウ", PronType::kTenji), "いう");
  EXPECT_EQ(get_pron("云う", "ユウ", "ユー", PronType::kTenji), "いう");
  EXPECT_EQ(get_pron("いう", "ユウ", "ユー", PronType::kTenji), "いう");
  EXPECT_EQ(get_pron("ゆう", "ユウ", "ユー", PronType::kTenji), "ゆー");

  // Non-Tenji modes are unchanged.
  EXPECT_EQ(get_pron("言う", "ユウ", "ユー", PronType::kProns), "ゆー");
  EXPECT_EQ(get_pron("言う", "ユウ", "ユー", PronType::kReadings), "ゆう");
}

TEST(ImportTest, LoadUnidicDictionarySkipsCorruptedVolitionalEntries) {
  const flatbuffers::FlatBufferBuilder fbb = MakeTestPronAlignerDataBuffer();
  ABSL_ASSERT_OK_AND_ASSIGN(
      const japanese_pron_aligner::PronAlignerData aligner_data,
      japanese_pron_aligner::PronAlignerData::FromFlatBuffer(
          {fbb.GetBufferPointer(), fbb.GetSize()}));

  const std::string csv_path = ::testing::TempDir() + "/unidic_corrupted.csv";
  {
    std::ofstream out(csv_path);
    ASSERT_TRUE(out.is_open());
    // Three corrupted UniDic 意志推量形 entries (よふ/こふ/ろふ) plus an
    // archaic よふ entry (orth=よふ, lemma=様, pron=ヨー) excluded in kProns
    // while kept as literal よふ in kReadings and kTenji.
    out << "よふ,10825,11493,14070,動詞,非自立可能,*,*,上一段-マ行,意志推量形,"
           "ミル,見る,よふ,ミヨー,覯,ミル,和,*,*,*,*,*,*,用,ミヨフ,ミル,"
           "ミヨウ,ミル,1,C1,M1@1,10148501652644454,36920\n"
        << "こふ,6614,6733,13902,動詞,一般,*,*,五段-カ行,意志推量形,アク,明く,"
           "こふ,アコー,翌,アク,和,*,*,*,*,*,*,用,アコフ,アク,アコウ,アク,0,"
           "C4,M1@1,121504792715878,442\n"
        << "ろふ,13975,14728,11148,動詞,非自立可能,*,*,五段-ラ行,意志推量形,"
           "アル,有る,ろふ,アロー,存,アル,和,*,*,*,*,*,*,用,アロフ,アル,"
           "アロウ,アル,1,C3,M1@1,334260393353830,1216\n"
        << "よふ,18387,20592,7849,形状詞,助動詞語幹,*,*,*,*,ヨウ,様,よふ,ヨー,"
           "よふ,ヨー,漢,*,*,*,*,*,*,助動,ヨフ,ヨフ,ヨウ,ヨウ,1,C3,*,"
           "10720797052248576,39002\n"
        // UniDic letter-sequence NISA reading is excluded across all pron
        // types.
        << "ＮＩＳＡ,16667,18212,5697,名詞,普通名詞,一般,*,*,*,"
           "エヌアイエスエー,ＮＩＳＡ,ＮＩＳＡ,エヌアイエスエー,ＮＩＳＡ,"
           "エヌアイエスエー,記号,*,*,*,*,*,*,体,エヌアイエスエー,"
           "エヌアイエスエー,エヌアイエスエー,エヌアイエスエー,7,C1,*,"
           "25200815132254720,91680\n";
  }

  const DictionaryExcludeList excluded_entries =
      LoadCheckedInUnidicExcludeList();
  for (const PronType pron_type :
       {PronType::kProns, PronType::kReadings, PronType::kTenji}) {
    TextDictionary dict;
    ABSL_ASSERT_OK(LoadUnidicDictionary(csv_path, pron_type, &dict,
                                        &aligner_data, &excluded_entries));
    if (pron_type == PronType::kProns) {
      EXPECT_EQ(dict.entries_size(), 0);
    } else {
      ASSERT_EQ(dict.entries_size(), 1);
      EXPECT_EQ(dict.entries(0).surface(), "よふ");
      EXPECT_EQ(dict.entries(0).pron_parts(0).pron(), "よふ");
    }
  }
}

TEST(ImportTest, LoadUnidicDictionaryPreservesLinkingNoBeforeMikoto) {
  const flatbuffers::FlatBufferBuilder fbb = MakeTestPronAlignerDataBuffer();
  ABSL_ASSERT_OK_AND_ASSIGN(
      const japanese_pron_aligner::PronAlignerData aligner_data,
      japanese_pron_aligner::PronAlignerData::FromFlatBuffer(
          {fbb.GetBufferPointer(), fbb.GetSize()}));

  const std::string csv_path =
      ::testing::TempDir() + "/unidic_kuninotokotachi.csv";
  {
    std::ofstream out(csv_path);
    ASSERT_TRUE(out.is_open());
    out << "国常立,15124,15917,11045,名詞,固有名詞,人名,一般,*,*,"
           "クニノトコタチ,クニノトコタチ,国常立,クニノトコタチノ,国常立,"
           "クニノトコタチノ,固,*,*,*,*,*,*,人名,クニノトコタチノ,"
           "クニノトコタチノ,クニノトコタチノ,クニノトコタチノ,0,*,*,"
           "48765823216656896,177409\n";
  }

  for (const PronType pron_type :
       {PronType::kProns, PronType::kReadings, PronType::kTenji}) {
    TextDictionary dict;
    ABSL_ASSERT_OK(
        LoadUnidicDictionary(csv_path, pron_type, &dict, &aligner_data));
    SCOPED_TRACE(static_cast<int>(pron_type));
    ASSERT_EQ(dict.entries_size(), 1);
    EXPECT_EQ(dict.entries(0).surface(), "国常立");
    // In 国常立尊, the stem supplies の and 尊 supplies みこと.
    EXPECT_EQ(dict.entries(0).pron_parts(0).pron(), "くにのとこたちの");
  }
}

TEST(ImportTest, LoadUnidicDictionarySkipsNoisyNameAndNounReadings) {
  const flatbuffers::FlatBufferBuilder fbb = MakeTestPronAlignerDataBuffer();
  ABSL_ASSERT_OK_AND_ASSIGN(
      const japanese_pron_aligner::PronAlignerData aligner_data,
      japanese_pron_aligner::PronAlignerData::FromFlatBuffer(
          {fbb.GetBufferPointer(), fbb.GetSize()}));

  const std::string csv_path =
      ::testing::TempDir() + "/unidic_noisy_readings.csv";
  {
    std::ofstream out(csv_path);
    ASSERT_TRUE(out.is_open());
    out << "権守,15189,15978,10929,名詞,固有名詞,人名,姓,*,*,ゴンモリ,"
           "ゴンモリ,権守,ゴンモリ,権守,ゴンモリ,固,*,*,*,*,*,*,姓,"
           "ゴンモリ,ゴンモリ,ゴンモリ,ゴンモリ,1,*,*,22077102597743104,"
           "80316\n"
        << "三星,15075,15868,7861,名詞,固有名詞,一般,*,*,*,ミホシ,三星,三星,"
           "ミホシ,三星,ミホシ,固,*,*,*,*,*,*,固有名,ミホシ,ミホシ,ミホシ,"
           "ミホシ,*,*,*,93218528571826688,339127\n"
        << "三星,15078,15871,7859,名詞,固有名詞,一般,*,*,*,サムスン,サムスン,"
           "三星,サムスン,三星,サムスン,固,*,*,*,*,*,*,固有名,サムスン,"
           "サムスン,サムスン,サムスン,1,*,*,26987246683038208,98179\n"
        << "三星,15190,15979,9579,名詞,固有名詞,人名,姓,*,*,ミツボシ,"
           "ミツボシ,三星,ミツボシ,三星,ミツボシ,固,*,*,*,*,*,*,姓,"
           "ミツボシ,ミツボシ,ミツボシ,ミツボシ,2,*,*,19996826597990912,"
           "72748\n"
        << "秋月,15158,15949,12180,名詞,固有名詞,人名,名,*,*,シュウゲツ,"
           "シュウゲツ,秋月,シューゲツ,秋月,シューゲツ,固,*,*,*,*,*,*,名,"
           "シュウゲツ,シュウゲツ,シュウゲツ,シュウゲツ,1,*,*,"
           "22423723705508352,81577\n"
        << "秋月,16570,17918,12177,名詞,普通名詞,一般,*,*,*,シュウゲツ,秋月,"
           "秋月,シューゲツ,秋月,シューゲツ,漢,*,*,*,*,*,*,体,シュウゲツ,"
           "シュウゲツ,シュウゲツ,シュウゲツ,1,C1,*,19085606336471552,69433\n"
        << "秋月,15190,15979,8804,名詞,固有名詞,人名,姓,*,*,アキヅキ,"
           "アキヅキ,秋月,アキズキ,秋月,アキズキ,固,*,*,*,*,*,*,姓,"
           "アキヅキ,アキヅキ,アキヅキ,アキヅキ,2,*,*,19738441365463552,"
           "71808\n"
        << "美里,15158,15949,11851,名詞,固有名詞,人名,名,*,*,ミリ,ミリ,美里,"
           "ミリ,美里,ミリ,固,*,*,*,*,*,*,名,ミリ,ミリ,ミリ,ミリ,1,*,*,"
           "20092759021068800,73097\n"
        << "美里,15157,15948,10762,名詞,固有名詞,人名,名,*,*,ミサト,ミサト,"
           "美里,ミサト,美里,ミサト,固,*,*,*,*,*,*,名,ミサト,ミサト,ミサト,"
           "ミサト,0,*,*,19949822543012352,72577\n"
        << "徳郎,15157,15948,12308,名詞,固有名詞,人名,名,*,*,ヨシオ,ヨシオ,"
           "徳郎,ヨシオ,徳郎,ヨシオ,固,*,*,*,*,*,*,名,ヨシオ,ヨシオ,ヨシオ,"
           "ヨシオ,0,*,*,10796388745093632,39277\n";
  }

  const DictionaryExcludeList excluded_entries =
      LoadCheckedInUnidicExcludeList();
  for (const PronType pron_type :
       {PronType::kProns, PronType::kReadings, PronType::kTenji}) {
    TextDictionary dict;
    ABSL_ASSERT_OK(LoadUnidicDictionary(csv_path, pron_type, &dict,
                                        &aligner_data, &excluded_entries));
    std::vector<std::pair<std::string, std::string>> entries;
    entries.reserve(dict.entries_size());
    for (const Token& token : dict.entries()) {
      ASSERT_EQ(token.pron_parts_size(), 1);
      entries.emplace_back(token.surface(), token.pron_parts(0).pron());
    }
    const std::string expected_akizuki =
        pron_type == PronType::kProns ? "あきずき" : "あきづき";
    EXPECT_THAT(entries, UnorderedElementsAre(Pair("三星", "さむすん"),
                                              Pair("三星", "みつぼし"),
                                              Pair("秋月", expected_akizuki),
                                              Pair("美里", "みさと")));
  }
}

TEST(ImportTest, LoadUnidicDictionaryAppliesCustomExcludeList) {
  const flatbuffers::FlatBufferBuilder fbb = MakeTestPronAlignerDataBuffer();
  ABSL_ASSERT_OK_AND_ASSIGN(
      const japanese_pron_aligner::PronAlignerData aligner_data,
      japanese_pron_aligner::PronAlignerData::FromFlatBuffer(
          {fbb.GetBufferPointer(), fbb.GetSize()}));

  const std::string csv_path =
      ::testing::TempDir() + "/unidic_custom_exclude.csv";
  {
    std::ofstream out(csv_path);
    ASSERT_TRUE(out.is_open());
    out << "８０１,16667,18212,5697,名詞,普通名詞,一般,*,*,*,ヤオイ,８０１,"
           "８０１,ヤオイ,８０１,ヤオイ,漢,*,*,*,*,*,*,体,ヤオイ,ヤオイ,"
           "ヤオイ,ヤオイ,0,C1,*,1,1\n"
        << "三星,15075,15868,7861,名詞,固有名詞,一般,*,*,*,ミホシ,三星,三星,"
           "ミホシ,三星,ミホシ,固,*,*,*,*,*,*,固有名,ミホシ,ミホシ,ミホシ,"
           "ミホシ,*,*,*,93218528571826688,339127\n"
        << "三星,15190,15979,9579,名詞,固有名詞,人名,姓,*,*,ミツボシ,"
           "ミツボシ,三星,ミツボシ,三星,ミツボシ,固,*,*,*,*,*,*,姓,"
           "ミツボシ,ミツボシ,ミツボシ,ミツボシ,2,*,*,19996826597990912,"
           "72748\n";
  }

  // Without an exclude list, all three rows are loaded.
  {
    TextDictionary dict;
    ABSL_ASSERT_OK(
        LoadUnidicDictionary(csv_path, PronType::kProns, &dict, &aligner_data));
    EXPECT_EQ(dict.entries_size(), 3);
  }

  // Surface-only exclusion removes normalized "801"; (surface, pron) exclusion
  // removes only ("三星", "みほし") while keeping ("三星", "みつぼし").
  DictionaryExcludeList excluded_entries;
  excluded_entries.surfaces.insert("801");
  excluded_entries.surface_prons.emplace("三星", "みほし");
  {
    TextDictionary dict;
    ABSL_ASSERT_OK(LoadUnidicDictionary(csv_path, PronType::kProns, &dict,
                                        &aligner_data, &excluded_entries));
    ASSERT_EQ(dict.entries_size(), 1);
    EXPECT_EQ(dict.entries(0).surface(), "三星");
    EXPECT_EQ(dict.entries(0).pron_parts(0).pron(), "みつぼし");
  }
}

}  // namespace
}  // namespace mecari::import
