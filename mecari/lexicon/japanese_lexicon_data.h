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

#ifndef MECARI_LEXICON_JAPANESE_LEXICON_DATA_H_
#define MECARI_LEXICON_JAPANESE_LEXICON_DATA_H_

#include <cstdint>
#include <optional>
#include <utility>

#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "mecari/lexicon/field_decoders/japanese_mecab_context_info_decoder.h"
#include "mecari/lexicon/japanese_dictionary_tag.h"
#include "mecari/lexicon/japanese_lexicon_data.lite.fbs.h"
#include "mecari/lexicon/japanese_pronunciation_list_data.h"
#include "subako_nlp/hamlex/decoders/varint32_decoder.h"
#include "subako_nlp/hamlex/entry_list_trie.h"
#include "subako_nlp/hamlex/field_decoder.h"
#include "subako_nlp/hamlex/field_id.h"

namespace mecari {

// Hamlex-backed Japanese lexicon data.
class HamlexJapaneseLexiconData {
 public:
  // FieldId 0 and 1 are reserved for future use.
  static constexpr subako_nlp::hamlex::FieldId kTagMaskId = 2;
  static constexpr subako_nlp::hamlex::FieldId kMecabContextInfoId = 3;

  struct TagsMask {
    uint32_t value;
  };
  using JapaneseDictionaryTagMaskDecoder =
      subako_nlp::hamlex::DecoderTypeAlias<subako_nlp::hamlex::Varint32Decoder,
                                           TagsMask>;

  using FieldsDecoder = subako_nlp::hamlex::FieldsDecoder<
      subako_nlp::hamlex::FieldDecoder<kTagMaskId,
                                       JapaneseDictionaryTagMaskDecoder>,
      subako_nlp::hamlex::FieldDecoder<kMecabContextInfoId,
                                       JapaneseMecabContextInfoDecoder>>;

  // Controls how thoroughly `From()` validates the serialized lexicon payload.
  enum class ValidationMode {
    // Runs O(1) structural checks: null pointers, alignment, FlatBuffer bounds,
    // non-empty tries, and Elias-Fano header bounds (version, index flags,
    // count, min bytes, max offset). Suitable for trusted models at startup.
    kBasic,
    // Runs `kBasic` checks plus linear payload scans over `entry_list_offsets`
    // (`elias_fano::Validate`), every `entry_list_data` slice and deduplicating
    // reference, and every `spelling_to_trie_index` entry.
    // O(entry_list_offsets bytes + entry_list_data bytes + num_spellings) time,
    // O(1) extra space. Does not validate internal Marisa bitvector/cache
    // invariants, `ShrunkArray` buffer bounds, or per-spelling entry-count
    // parity with `pronunciation_data`.
    kFull,
  };

  // `data` must not be nullptr and must outlive this
  // `HamlexJapaneseLexiconData`.
  //
  // Complexity: O(1) in lexicon size for `ValidationMode::kBasic` (maps Marisa
  // trie metadata and validates FlatBuffer/Elias-Fano headers without scanning
  // entries); O(entry_list_offsets bytes + entry_list_data bytes +
  // num_spellings) time with O(1) extra space for `ValidationMode::kFull`.
  static absl::StatusOr<HamlexJapaneseLexiconData> From(
      const HamlexJapaneseLexiconDataFb* data,
      ValidationMode validation = ValidationMode::kBasic);

  // `data` must contain a `HamlexJapaneseLexiconDataFb` flatbuffer with the
  // correct identifier.
  //
  // `data` must outlive this `HamlexJapaneseLexiconData`.
  //
  // Complexity: O(1) in lexicon size for `ValidationMode::kBasic`
  // (`flatbuffers::Verifier` checks `[ubyte]` vector bounds in O(1) without
  // scanning payload bytes); linear in payload bytes and spellings for
  // `ValidationMode::kFull`.
  static absl::StatusOr<HamlexJapaneseLexiconData> From(
      absl::string_view data,
      ValidationMode validation = ValidationMode::kBasic);

  const subako_nlp::hamlex::EntryListTrie<FieldsDecoder>& entries() const {
    return entry_list_trie_;
  }

  // Requires the lexicon to contain at least one entry.
  const JapanesePronunciationListData& pronunciations() const {
    return pronunciations_.value();
  }

 private:
  HamlexJapaneseLexiconData(
      subako_nlp::hamlex::EntryListTrie<FieldsDecoder>&& entry_list_trie,
      std::optional<JapanesePronunciationListData>&& pronunciations)
      : entry_list_trie_(std::move(entry_list_trie)),
        pronunciations_(std::move(pronunciations)) {}

  subako_nlp::hamlex::EntryListTrie<FieldsDecoder> entry_list_trie_;
  std::optional<JapanesePronunciationListData> pronunciations_;
};

}  // namespace mecari

#endif  // MECARI_LEXICON_JAPANESE_LEXICON_DATA_H_
