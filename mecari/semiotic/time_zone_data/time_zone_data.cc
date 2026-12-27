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

#include <cstddef>
#include <cstdint>
#include <optional>

#include "absl/container/inlined_vector.h"
#include "absl/log/log.h"
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/ascii.h"
#include "absl/strings/numbers.h"
#include "absl/strings/string_view.h"
#include "absl/strings/strip.h"
#include "flatbuffers/buffer.h"
#include "flatbuffers/string.h"
#include "flatbuffers/vector.h"
#include "marisa/agent.h"
#include "marisa/trie.h"
#include "mecari/japanese_pron_and_lex_accent.h"
#include "mecari/semiotic/time_zone_data/time_zone_data.lite.fbs.h"

namespace mecari {

namespace {

#ifdef __ANDROID__
constexpr std::uintptr_t kRequiredTrieAlignment = 4;
#else
constexpr std::uintptr_t kRequiredTrieAlignment = 8;
#endif

// Implementation of `str->string_view()` for Abseil string views.
absl::string_view FbStrView(const flatbuffers::String* str) {
  if (str == nullptr) return {};
  return absl::string_view(str->c_str(), str->size());
}

}  // namespace

absl::StatusOr<TimeZoneData> TimeZoneData::From(
    const TimeZoneDataBuffer* data) {
  if (data == nullptr) {
    return absl::InvalidArgumentError("TimeZoneDataBuffer is null.");
  }
  if (data->trie() == nullptr || data->trie()->empty() ||
      data->time_zones() == nullptr) {
    return absl::InvalidArgumentError(
        "TimeZoneDataBuffer is missing required fields.");
  }
  if (reinterpret_cast<std::uintptr_t>(data->trie()->data()) %
          kRequiredTrieAlignment !=
      0) {
    return absl::InvalidArgumentError(
        "TimeZoneDataBuffer.trie is not properly aligned.");
  }
  TimeZoneData result(data);
  if (data->time_zones()->size() < result.trie_->size()) {
    return absl::InvalidArgumentError(
        "TimeZoneDataBuffer.time_zones has fewer entries than trie.");
  }
  return result;
}

TimeZoneData::TimeZoneData(const TimeZoneDataBuffer* data) {
  if (data != nullptr) {
    trie_ = new marisa::Trie;
    trie_->map(reinterpret_cast<const char*>(data->trie()->data()),
               data->trie()->size());
    time_zones_ = data->time_zones();
  } else {
    trie_ = nullptr;
    time_zones_ = nullptr;
  }
}

TimeZoneData::~TimeZoneData() { delete trie_; }

absl::InlinedVector<PronAndLexAccent, 4> TimeZoneData::GetJapaneseVerbalization(
    const TimeZoneDataBufferEntry* entry) {
  absl::InlinedVector<PronAndLexAccent, 4> result;
  if (entry == nullptr || entry->verbalization() == nullptr) return result;
  const flatbuffers::Vector<flatbuffers::Offset<flatbuffers::String>>*
      spelling_parts = entry->spelling();
  for (size_t i = 0; i < entry->verbalization()->size(); ++i) {
    const absl::string_view part = FbStrView((*entry->verbalization())[i]);
    absl::string_view spelling_part;
    if (spelling_parts != nullptr && i < spelling_parts->size()) {
      spelling_part = FbStrView((*spelling_parts)[i]);
    }
    const auto underscore_pos = part.find('_');
    if (underscore_pos == absl::string_view::npos) {
      result.push_back(
          PronAndLexAccent{part, PronAndLexAccent::kNoAccent, spelling_part});
    } else {
      std::uint32_t lex_accent;
      if (absl::SimpleAtoi(part.substr(underscore_pos + 1), &lex_accent) &&
          lex_accent < 0xFF) {
        result.push_back(PronAndLexAccent{part.substr(0, underscore_pos),
                                          static_cast<std::uint8_t>(lex_accent),
                                          spelling_part});
      } else {
        LOG(DFATAL) << "Invalid accent in: " << part;
      }
    }
  }
  return result;
}

std::optional<TimeZoneData::Match> TimeZoneData::MatchPrefix(
    absl::string_view str) const {
  auto match = LongestSymbolPrefix(str);
  if (!match.has_value()) return match;

  match->matched = match->symbol;

  absl::string_view remaining = str;
  remaining.remove_prefix(match->symbol.size());
  remaining = absl::StripLeadingAsciiWhitespace(remaining);
  if (remaining.empty()) return match;
  if (absl::ascii_isalnum(remaining[0])) return std::nullopt;

  const auto update_matched = [&]() {
    match->matched = str.substr(0, remaining.data() - str.data());
  };

  if (match->symbol == "UTC" || match->symbol == "GMT") {
    if (auto utc_offset = MatchUtcOffset(remaining); utc_offset.has_value()) {
      remaining.remove_prefix(utc_offset->surface.size());
      update_matched();
      match->utc_offset = utc_offset;
    }
  }

  if (remaining.empty()) return match;

  absl::string_view z_suf = remaining;
  if ((absl::ConsumePrefix(&z_suf, ".Z") || absl::ConsumePrefix(&z_suf, "Z")) &&
      (z_suf.empty() || !absl::ascii_isalnum(z_suf[0]))) {
    remaining = z_suf;
    update_matched();
  }

  return match;
}

std::optional<TimeZoneData::Match> TimeZoneData::LongestSymbolPrefix(
    absl::string_view str) const {
  std::size_t max_len = 0;
  std::uint32_t max_len_id;
  {
    marisa::Agent agent;
    agent.set_query(str.data(), str.size());
    while (trie_->common_prefix_search(agent)) {
      if (agent.key().length() > max_len) {
        max_len_id = agent.key().id();
        max_len = agent.key().length();
      }
    }
  }
  if (max_len == 0) return std::nullopt;
  return TimeZoneData::Match{"", str.substr(0, max_len),
                             time_zones_->Get(max_len_id)};
}

std::optional<TimeZoneData::UtcOffset> TimeZoneData::MatchUtcOffset(
    absl::string_view str) const {
  UtcOffset result;
  if (str[0] == '+') {
    result.positive = true;
  } else if (str[0] == '-') {
    result.positive = false;
  } else {
    return std::nullopt;
  }
  absl::string_view remaining = str;
  remaining.remove_prefix(1);
  if (remaining.empty() || !absl::ascii_isdigit(remaining[0]))
    return std::nullopt;

  // UTC hour: between 0 and 14, with an optional leading zero.
  if (remaining.size() > 1 && absl::ascii_isdigit(remaining[1])) {
    result.utc_hour = (remaining[0] - '0') * 10 + (remaining[1] - '0');
    if (result.utc_hour > 14) return std::nullopt;
    remaining.remove_prefix(2);
  } else {
    result.utc_hour = remaining[0] - '0';
    remaining.remove_prefix(1);
  }
  if (!remaining.empty() && absl::ascii_isdigit(remaining[0]))
    return std::nullopt;

  // UTC minute: 00, 30, or 45.
  if (absl::ConsumePrefix(&remaining, ":00")) {
    result.utc_minute = 0;
  } else if (absl::ConsumePrefix(&remaining, ":30")) {
    result.utc_minute = 30;
  } else if (absl::ConsumePrefix(&remaining, ":45")) {
    result.utc_minute = 45;
  }
  if (!remaining.empty() && absl::ascii_isdigit(remaining[0]))
    return std::nullopt;

  result.surface = str.substr(0, remaining.data() - str.data());
  return result;
}

}  // namespace mecari
