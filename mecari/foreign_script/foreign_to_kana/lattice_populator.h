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

#ifndef MECARI_FOREIGN_SCRIPT_FOREIGN_TO_KANA_LATTICE_POPULATOR_H_
#define MECARI_FOREIGN_SCRIPT_FOREIGN_TO_KANA_LATTICE_POPULATOR_H_

#include <cstddef>
#include <cstdint>

#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "absl/strings/match.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "gloop/util/gtl/unique_array.h"
#include "gloop/util/status/ret_check.h"
#include "mecari/foreign_script/foreign_to_kana/vocabulary/g2p_vocabulary.h"
#include "subako_nlp/unicode/grapheme_clusters.h"

namespace mecari::foreign_to_kana {

constexpr bool IsValidInitialRomajiChar(char c) {
  // Long vowels are not allowed at the beginning of the word.
  return c != '-';
}

constexpr bool IsValidFinalRomajiChar(char c) {
  constexpr auto kVowelMask = []() -> uint32_t {
    uint32_t mask = 0;
    // A pronunciation has to end with a vowel, ん, or っ.
    // In our representation, the final ん is always represented as "n."
    for (char c : {'a', 'i', 'u', 'e', 'o'}) {
      mask |= (1U << (c - 'a'));
    }
    return mask;
  }();
  // `c == '\''` case is handled in the main loop.
  if (c == '-' || c == '.') return true;
  const uint32_t val = static_cast<uint8_t>(c) - 'a';
  return val <= 25 && ((kVowelMask >> val) & 1);
}

template <typename LatticeT>
absl::Status PopulateLattice(
    LatticeT& lattice, absl::string_view text,
    absl::Span<const absl::string_view> grapheme_clusters,
    const G2PVocabulary& vocabulary) {
  RET_CHECK(!text.empty());
  RET_CHECK(!grapheme_clusters.empty());
  ABSL_RETURN_IF_ERROR(lattice.SetText(text));

  ABSL_ASSIGN_OR_RETURN(
      const gtl::UniqueArray<bool> boundaries,
      subako_nlp::GetGraphemeClusterBoundariesSet(text, grapheme_clusters));
  for (size_t begin_byte = 0; begin_byte < text.size(); ++begin_byte) {
    if (!boundaries[begin_byte]) continue;
    const int begin_cp = lattice.text().utf8_to_code_point_index(begin_byte);
    const absl::string_view remaining = text.substr(begin_byte);
    for (const auto [key, id] : vocabulary.PrefixSearch(remaining)) {
      if (key.empty()) continue;
      const size_t end_byte = begin_byte + key.size();
      if (end_byte <= text.size() && boundaries[end_byte]) {
        const int end_cp = lattice.text().utf8_to_code_point_index(end_byte);
        G2PVocabulary::EntriesRange entries = vocabulary.GetRomaji(id);
        for (const G2PVocabulary::Entry& entry : entries) {
          if (begin_cp == 0 && !IsValidInitialRomajiChar(entry.romaji[0])) {
            continue;
          }
          // Small tsu is only allowed at the end of the word.
          if (absl::StrContains(entry.romaji, '\'')) {
            if (end_cp != lattice.size()) continue;
            if (entry.romaji.back() != '\'') continue;
          } else if (end_cp == lattice.size() &&
                     !IsValidFinalRomajiChar(entry.romaji.back())) {
            continue;
          }

          auto* node = lattice.Insert(begin_cp, end_cp);
          ABSL_RETURN_IF_ERROR(node->set_romaji(entry.romaji));
          node->grapheme_trie_id = id;
        }
      }
    }
  }
  const uint32_t num_graphemes = vocabulary.num_spellings();
  lattice.bos_node()->grapheme_trie_id = num_graphemes;
  lattice.eos_node()->grapheme_trie_id = num_graphemes;

  return absl::OkStatus();
}

}  // namespace mecari::foreign_to_kana

#endif  // MECARI_FOREIGN_SCRIPT_FOREIGN_TO_KANA_LATTICE_POPULATOR_H_
