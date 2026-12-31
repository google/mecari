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

#ifndef MECARI_SEMIOTIC_TIME_ZONE_DATA_TIME_ZONE_DATA_H_
#define MECARI_SEMIOTIC_TIME_ZONE_DATA_TIME_ZONE_DATA_H_

#include <functional>
#include <optional>
#include <ostream>

#include "absl/container/inlined_vector.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "flatbuffers/buffer.h"
#include "flatbuffers/flatbuffers.h"
#include "flatbuffers/vector.h"
#include "mecari/japanese_pron_and_lex_accent.h"
#include "mecari/semiotic/time_zone_data/time_zone_data.lite.fbs.h"

// Forward-declare marisa because the header has code that depends on exceptions
// being enabled.
namespace marisa {
class Trie;
}  // namespace marisa

namespace mecari {

class TimeZoneData {
 public:
  // Validates required fields, trie alignment and Marisa structure, that
  // `time_zones()` covers all trie key IDs, and all `verbalization()` and
  // `spelling()` strings (lengths and accent suffixes). Note that
  // `MapMarisaTrie` does not validate internal Marisa rank tables or
  // bitvectors; lookups bounds-check returned IDs against `time_zones()`.
  //
  // Complexity: O(num_trie_levels + time_zones->size() + unique string bytes)
  // time, O(unique entries + vectors + strings) extra space for pointer
  // memoization.
  static absl::StatusOr<TimeZoneData> From(const TimeZoneDataBuffer* data);

  // Prefer `From()` unless `data` has already been validated.
  explicit TimeZoneData(const TimeZoneDataBuffer* data);

  TimeZoneData(TimeZoneData&& other) noexcept
      : time_zones_(other.time_zones_), trie_(other.trie_) {
    other.trie_ = nullptr;
  }

  ~TimeZoneData();

  static absl::InlinedVector<PronAndLexAccent, 4> GetJapaneseVerbalization(
      const TimeZoneDataBufferEntry* entry);

  struct UtcOffset {
    absl::string_view surface;
    bool positive;
    unsigned int utc_hour;                   // between 0 and 14;
    std::optional<unsigned int> utc_minute;  // 0, 30, or 45
  };

  struct Match {
    absl::string_view matched;
    absl::string_view symbol;
    const TimeZoneDataBufferEntry* entry;
    std::optional<UtcOffset> utc_offset;
  };

  std::optional<Match> MatchPrefix(absl::string_view str) const;

 private:
  TimeZoneData(const flatbuffers::Vector<
                   flatbuffers::Offset<TimeZoneDataBufferEntry>>* time_zones,
               marisa::Trie* trie)
      : time_zones_(time_zones), trie_(trie) {}

  std::optional<Match> LongestSymbolPrefix(absl::string_view str) const;
  std::optional<UtcOffset> MatchUtcOffset(absl::string_view str) const;

  const flatbuffers::Vector<flatbuffers::Offset<TimeZoneDataBufferEntry>>*
      time_zones_ = nullptr;

  // Not unique_ptrs to allow for move constructor with forward-declaration.
  marisa::Trie* trie_ = nullptr;
};

}  // namespace mecari

#endif  // MECARI_SEMIOTIC_TIME_ZONE_DATA_TIME_ZONE_DATA_H_
