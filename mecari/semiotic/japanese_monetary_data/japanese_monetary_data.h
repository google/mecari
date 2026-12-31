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

#ifndef MECARI_SEMIOTIC_JAPANESE_MONETARY_DATA_JAPANESE_MONETARY_DATA_H_
#define MECARI_SEMIOTIC_JAPANESE_MONETARY_DATA_JAPANESE_MONETARY_DATA_H_

#include <cstddef>
#include <functional>
#include <iosfwd>
#include <optional>
#include <ostream>

#include "absl/container/inlined_vector.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "flatbuffers/flatbuffers.h"
#include "flatbuffers/string.h"
#include "mecari/japanese_pron_and_lex_accent.h"
#include "mecari/semiotic/japanese_monetary_data/japanese_monetary_data.lite.fbs.h"

// Forward-declare marisa because the header has code that depends on exceptions
// being enabled.
namespace marisa {
class Trie;
}  // namespace marisa

namespace mecari {

class JapaneseMonetaryData {
 public:
  struct SymbolInfo {
    absl::string_view symbol;
    const CurrencyInfo& currency_info;
    CurrencyUnitCountryVerbalizationType verbalization_type;
  };

  // Validates required fields, trie alignment and Marisa structure, vector
  // lengths against trie key counts, all `currency_info_index` values against
  // `currencies()`, and each currency's ISO code and optional pronunciation
  // strings (lengths and accent suffixes). Note that `MapMarisaTrie` does not
  // validate internal Marisa rank tables or bitvectors; lookups bounds-check
  // returned IDs against `symbols()` and `reverse_symbols()`.
  //
  // Complexity: O(symbols->size() + reverse_symbols->size() +
  // currencies->size() + unique pronunciation string bytes) time, O(unique
  // currencies + strings) extra space for pointer memoization.
  static absl::StatusOr<JapaneseMonetaryData> From(
      const JapaneseMonetaryDataBuffer* data);

  // Prefer `From()` unless `data` has already been validated.
  explicit JapaneseMonetaryData(const JapaneseMonetaryDataBuffer* data);

  JapaneseMonetaryData(JapaneseMonetaryData&& other) noexcept
      : data_(other.data_),
        max_symbol_len_(other.max_symbol_len_),
        symbols_trie_(other.symbols_trie_),
        reverse_symbols_trie_(other.reverse_symbols_trie_) {
    other.symbols_trie_ = nullptr;
    other.reverse_symbols_trie_ = nullptr;
  }

  ~JapaneseMonetaryData();

  // Finds a currency by its symbol. Returns `nullptr` if not found.
  std::optional<SymbolInfo> FindBySymbol(absl::string_view symbol) const;

  // `code` must be uppercase. Returns `nullptr` if not found.
  const CurrencyInfo* FindByIso4217Code(absl::string_view code) const;

  static absl::InlinedVector<PronAndLexAccent, 4> GetVerbalization(
      const flatbuffers::String* pron_str);

  std::optional<JapaneseMonetaryData::SymbolInfo> LongestSymbolPrefix(
      absl::string_view str) const;

  std::optional<JapaneseMonetaryData::SymbolInfo> LongestSymbolSuffix(
      absl::string_view str) const;

 private:
  JapaneseMonetaryData(const JapaneseMonetaryDataBuffer* data,
                       marisa::Trie* symbols_trie,
                       marisa::Trie* reverse_symbols_trie)
      : data_(data),
        max_symbol_len_(data != nullptr ? data->max_symbol_len() : 0),
        symbols_trie_(symbols_trie),
        reverse_symbols_trie_(reverse_symbols_trie) {}

  const JapaneseMonetaryDataBuffer* data_ = nullptr;
  const std::size_t max_symbol_len_ = 0;

  // Not unique_ptrs to allow for move constructor with forward-declaration.
  marisa::Trie* symbols_trie_ = nullptr;
  marisa::Trie* reverse_symbols_trie_ = nullptr;
};

std::ostream& operator<<(std::ostream& out, const CurrencyInfo& info);

}  // namespace mecari

#endif  // MECARI_SEMIOTIC_JAPANESE_MONETARY_DATA_JAPANESE_MONETARY_DATA_H_
