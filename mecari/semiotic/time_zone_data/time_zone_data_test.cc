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

#include "mecari/semiotic/time_zone_data/time_zone_data.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "absl/container/inlined_vector.h"
#include "absl/log/check.h"
#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "flatbuffers/buffer.h"
#include "flatbuffers/flatbuffer_builder.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "mecari/filesystem.h"
#include "mecari/japanese_pron_and_lex_accent.h"
#include "mecari/semiotic/time_zone_data/time_zone_data.lite.fbs.h"
#include "mecari/testing/get_runfiles_dir.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"
#include "subako_nlp/hamlex/builder/trie_builder.h"

namespace mecari {
namespace {

const TimeZoneDataBuffer& GetDataBuffer() {
  static std::string* const kData = []() {
    auto* data = new std::string();
    CHECK_OK(
        filesystem::GetContents(::mecari::testing::GetDataDependencyFilepath(
                                    "mecari/mecari/semiotic/time_zone_data/"
                                    "time_zone_data_ja_jp.bin"),
                                data, /*is_binary=*/true));
    return data;
  }();
  return *flatbuffers::GetRoot<TimeZoneDataBuffer>(kData->data());
}

const TimeZoneData& GetData() {
  static const auto* const kData = new TimeZoneData(&GetDataBuffer());
  return *kData;
}

std::string to_string(const TimeZoneDataBufferEntry* entry) {
  if (entry == nullptr || entry->verbalization() == nullptr ||
      entry->verbalization()->empty())
    return "";
  std::ostringstream os;
  os << entry->verbalization()->Get(0)->str();
  for (std::size_t i = 1; i < entry->verbalization()->size(); ++i) {
    os << " " << entry->verbalization()->Get(i)->str();
  }
  return os.str();
}

TEST(TimeZoneData, MatchingSymbolPrefix) {
  auto match = GetData().MatchPrefix("JST ");
  ASSERT_TRUE(match.has_value());
  EXPECT_EQ(match->matched, "JST");
  EXPECT_EQ(match->symbol, "JST");
  EXPECT_EQ(to_string(match->entry), "にほん_2 ひょーじゅんじ_3");
}

TEST(TimeZoneData, UtcOffset) {
  auto match = GetData().MatchPrefix("UTC+2");
  ASSERT_TRUE(match.has_value());
  EXPECT_EQ(match->matched, "UTC+2");
  EXPECT_EQ(match->symbol, "UTC");
  ASSERT_TRUE(match->utc_offset.has_value());
  EXPECT_EQ(match->utc_offset->surface, "+2");
  EXPECT_EQ(match->utc_offset->positive, true);
  EXPECT_EQ(match->utc_offset->utc_hour, 2);
  EXPECT_EQ(match->utc_offset->utc_minute, std::nullopt);
}

TEST(TimeZoneData, UtcOffsetWithMinutes) {
  auto match = GetData().MatchPrefix("UTC+2:45");
  ASSERT_TRUE(match.has_value());
  EXPECT_EQ(match->matched, "UTC+2:45");
  EXPECT_EQ(match->symbol, "UTC");
  ASSERT_TRUE(match->utc_offset.has_value());
  EXPECT_EQ(match->utc_offset->surface, "+2:45");
  EXPECT_EQ(match->utc_offset->positive, true);
  EXPECT_EQ(match->utc_offset->utc_hour, 2);
  EXPECT_EQ(match->utc_offset->utc_minute, std::make_optional(45));
}

TEST(TimeZoneData, UtcOffsetWithZ) {
  auto match = GetData().MatchPrefix("UTC+2:45.Z");
  ASSERT_TRUE(match.has_value());
  EXPECT_EQ(match->matched, "UTC+2:45.Z");
  EXPECT_EQ(match->symbol, "UTC");
  ASSERT_TRUE(match->utc_offset.has_value());
  EXPECT_EQ(match->utc_offset->surface, "+2:45");
  EXPECT_EQ(match->utc_offset->positive, true);
  EXPECT_EQ(match->utc_offset->utc_hour, 2);
  EXPECT_EQ(match->utc_offset->utc_minute, std::make_optional(45));
}

TEST(TimeZoneData, Spelling) {
  std::optional<TimeZoneData::Match> match = GetData().MatchPrefix("JST ");
  ASSERT_TRUE(match.has_value());
  ASSERT_EQ(match->matched, "JST");
  absl::InlinedVector<PronAndLexAccent, 4> verbalization =
      TimeZoneData::GetJapaneseVerbalization(match->entry);
  ASSERT_EQ(verbalization.size(), 2);
  EXPECT_EQ(verbalization[0].spelling, "日本");
  EXPECT_EQ(verbalization[1].spelling, "標準時");
}

TEST(TimeZoneData, FromValidatesNullAndAlignment) {
  EXPECT_THAT(TimeZoneData::From(nullptr),
              absl_testing::StatusIs(absl::StatusCode::kInvalidArgument));
  {
    flatbuffers::FlatBufferBuilder empty_fbb;
    empty_fbb.Finish(CreateTimeZoneDataBuffer(empty_fbb));
    const auto* empty_root =
        flatbuffers::GetRoot<TimeZoneDataBuffer>(empty_fbb.GetBufferPointer());
    EXPECT_THAT(TimeZoneData::From(empty_root),
                absl_testing::StatusIs(absl::StatusCode::kInvalidArgument));
  }
  ABSL_ASSERT_OK_AND_ASSIGN(const TimeZoneData valid,
                            TimeZoneData::From(&GetDataBuffer()));
  EXPECT_TRUE(valid.MatchPrefix("JST ").has_value());

  std::string raw;
  ABSL_ASSERT_OK(
      filesystem::GetContents(::mecari::testing::GetDataDependencyFilepath(
                                  "mecari/mecari/semiotic/time_zone_data/"
                                  "time_zone_data_ja_jp.bin"),
                              &raw, /*is_binary=*/true));
#ifndef __ANDROID__
  std::vector<uint64_t> storage((raw.size() + 4 + 7) / 8, 0);
  char* unaligned_base = reinterpret_cast<char*>(storage.data()) + 4;
  std::copy(raw.begin(), raw.end(), unaligned_base);
  const auto* misaligned =
      flatbuffers::GetRoot<TimeZoneDataBuffer>(unaligned_base);
  EXPECT_THAT(TimeZoneData::From(misaligned),
              absl_testing::StatusIs(absl::StatusCode::kInvalidArgument));
#endif

  // Corrupt Marisa trie bytes are rejected safely instead of aborting.
  {
    flatbuffers::FlatBufferBuilder bad_fbb;
    bad_fbb.ForceVectorAlignment(16, sizeof(uint8_t), 8);
    const auto bad_trie = bad_fbb.CreateVector(std::vector<uint8_t>(16, 0xAB));
    const auto tz_vec = bad_fbb.CreateVector(
        std::vector<flatbuffers::Offset<TimeZoneDataBufferEntry>>{});
    bad_fbb.Finish(CreateTimeZoneDataBuffer(bad_fbb, tz_vec, bad_trie));
    const auto* bad_root =
        flatbuffers::GetRoot<TimeZoneDataBuffer>(bad_fbb.GetBufferPointer());
    EXPECT_THAT(TimeZoneData::From(bad_root),
                absl_testing::StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Malformed accent suffix, empty pron before '_', out-of-range accent (> 31),
  // and oversized strings (> UINT16_MAX) are rejected by From().
  subako_nlp::hamlex::TrieBuilder trie_builder;
  trie_builder.Add("JST");
  const auto valid_trie = std::move(trie_builder).Build();
  for (const std::string& bad_pron :
       {std::string("にほん_bad"), std::string("_0"), std::string("にほん_32"),
        std::string(70000, 'a')}) {
    flatbuffers::FlatBufferBuilder fbb;
    const auto entry = CreateTimeZoneDataBufferEntry(
        fbb, fbb.CreateVectorOfStrings(std::vector<std::string>{bad_pron}),
        fbb.CreateVectorOfStrings(std::vector<std::string>{"日本"}));
    const auto tz_vec = fbb.CreateVector(
        std::vector<flatbuffers::Offset<TimeZoneDataBufferEntry>>{entry});
    const auto trie_vec = valid_trie.ToFlatBuffer(fbb);
    fbb.Finish(CreateTimeZoneDataBuffer(fbb, tz_vec, trie_vec));
    EXPECT_THAT(TimeZoneData::From(flatbuffers::GetRoot<TimeZoneDataBuffer>(
                    fbb.GetBufferPointer())),
                absl_testing::StatusIs(absl::StatusCode::kInvalidArgument))
        << "bad_pron=" << bad_pron.substr(0, 32);
  }
}

}  // namespace
}  // namespace mecari
