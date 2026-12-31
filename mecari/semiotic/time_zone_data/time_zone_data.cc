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
#include <limits>
#include <memory>
#include <optional>
#include <utility>

#include "absl/container/flat_hash_set.h"
#include "absl/container/inlined_vector.h"
#include "absl/log/log.h"
#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/ascii.h"
#include "absl/strings/escaping.h"
#include "absl/strings/numbers.h"
#include "absl/strings/string_view.h"
#include "absl/strings/strip.h"
#include "absl/types/span.h"
#include "flatbuffers/buffer.h"
#include "flatbuffers/string.h"
#include "flatbuffers/vector.h"
#include "marisa/agent.h"
#include "marisa/trie.h"
#include "mecari/japanese_pron_and_lex_accent.h"
#include "mecari/semiotic/time_zone_data/time_zone_data.lite.fbs.h"
#include "subako_nlp/hamlex/marisa_trie_map.h"

namespace mecari {

namespace {

// Implementation of `str->string_view()` for Abseil string views.
absl::string_view FbStrView(const flatbuffers::String* str) {
  if (str == nullptr) return {};
  return absl::string_view(str->c_str(), str->size());
}

// Matches `LexicalAccentTypes::kMaxValue` in `base_japanese_node.h`.
constexpr std::uint32_t kMaxLexicalAccent = 31;
constexpr std::size_t kMaxSubNodeTextLen =
    std::numeric_limits<std::uint16_t>::max();

absl::Status ValidateTimeZoneEntry(const TimeZoneDataBufferEntry* entry,
                                   absl::flat_hash_set<const void*>& seen) {
  if (entry == nullptr) {
    return absl::InvalidArgumentError(
        "TimeZoneDataBuffer.time_zones contains null entry.");
  }
  if (!seen.insert(entry).second) return absl::OkStatus();
  if (entry->verbalization() != nullptr &&
      seen.insert(entry->verbalization()).second) {
    for (const flatbuffers::String* part_str : *entry->verbalization()) {
      if (part_str == nullptr) {
        return absl::InvalidArgumentError(
            "TimeZoneDataBufferEntry.verbalization contains null string.");
      }
      if (!seen.insert(part_str).second) continue;
      const absl::string_view part = FbStrView(part_str);
      if (part.size() > kMaxSubNodeTextLen) {
        return absl::InvalidArgumentError(
            "TimeZoneDataBufferEntry.verbalization exceeds maximum length.");
      }
      const auto underscore_pos = part.find('_');
      if (underscore_pos != absl::string_view::npos) {
        std::uint32_t lex_accent = 0;
        if (underscore_pos == 0 ||
            !absl::SimpleAtoi(part.substr(underscore_pos + 1), &lex_accent) ||
            lex_accent > kMaxLexicalAccent) {
          return absl::InvalidArgumentError(
              "TimeZoneDataBufferEntry.verbalization has invalid accent.");
        }
      }
    }
  }
  if (entry->spelling() != nullptr && seen.insert(entry->spelling()).second) {
    for (const flatbuffers::String* spelling_str : *entry->spelling()) {
      if (spelling_str == nullptr) {
        return absl::InvalidArgumentError(
            "TimeZoneDataBufferEntry.spelling contains null string.");
      }
      if (!seen.insert(spelling_str).second) continue;
      if (spelling_str->size() > kMaxSubNodeTextLen) {
        return absl::InvalidArgumentError(
            "TimeZoneDataBufferEntry.spelling exceeds maximum length.");
      }
    }
  }
  return absl::OkStatus();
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
  ABSL_ASSIGN_OR_RETURN(marisa::Trie mapped_trie,
                        subako_nlp::hamlex::MapMarisaTrie(absl::MakeSpan(
                            data->trie()->data(), data->trie()->size())));
  if (data->time_zones()->size() < mapped_trie.size()) {
    return absl::InvalidArgumentError(
        "TimeZoneDataBuffer.time_zones has fewer entries than trie.");
  }
  absl::flat_hash_set<const void*> seen;
  for (const TimeZoneDataBufferEntry* entry : *data->time_zones()) {
    ABSL_RETURN_IF_ERROR(ValidateTimeZoneEntry(entry, seen));
  }
  auto trie_ptr = std::make_unique<marisa::Trie>(std::move(mapped_trie));
  return TimeZoneData(data->time_zones(), trie_ptr.release());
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
        LOG(WARNING) << "Invalid accent in: "
                     << absl::Utf8SafeCHexEscape(part.substr(0, 128));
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
  std::uint32_t max_len_id = 0;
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
  if (max_len == 0 || max_len_id >= time_zones_->size()) return std::nullopt;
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
