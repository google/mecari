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

#include "absl/status/status.h"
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

  // Runs O(1) structural checks (null pointers, alignment, FlatBuffer bounds,
  // Marisa trie header/depth/section invariants, non-empty pronunciation trie,
  // `ShrunkArray` decode-key/header invariants, and Elias-Fano header bounds)
  // without scanning payload entries. Call `Validate()` for full linear
  // validation of untrusted models.
  //
  // `data` must not be nullptr and must outlive this
  // `HamlexJapaneseLexiconData`.
  //
  // Complexity: O(1) in lexicon size.
  static absl::StatusOr<HamlexJapaneseLexiconData> From(
      const HamlexJapaneseLexiconDataFb* data);

  // `data` must contain a `HamlexJapaneseLexiconDataFb` flatbuffer with the
  // correct identifier. `data` must outlive this `HamlexJapaneseLexiconData`.
  //
  // Complexity: O(1) in lexicon size (`flatbuffers::Verifier` checks `[ubyte]`
  // vector bounds in O(1) without scanning payload bytes). Call `Validate()`
  // for full linear validation of untrusted models.
  static absl::StatusOr<HamlexJapaneseLexiconData> From(absl::string_view data);

  // Validates payload invariants thoroughly: runs `elias_fano::Validate()` on
  // `entry_list_offsets`, scans every `entry_list_data` slice and deduplicating
  // reference, validates `ShrunkArray` buffer/descriptor/lexicon-3 bounds for
  // `spelling_to_trie_index`, and verifies every spelling's pronunciation trie
  // index.
  //
  // Complexity: O(entry_list_offsets bytes + entry_list_data bytes +
  // num_spellings) time, O(1) extra space. Does not scan internal Marisa
  // bitvector bits/cache entries or check per-spelling entry-count parity with
  // `pronunciation_data`.
  absl::Status Validate() const;

  const subako_nlp::hamlex::EntryListTrie<FieldsDecoder>& entries() const {
    return entry_list_trie_;
  }

  // Requires the lexicon to contain at least one entry.
  const JapanesePronunciationListData& pronunciations() const {
    return pronunciations_.value();
  }

 private:
  HamlexJapaneseLexiconData(
      const HamlexJapaneseLexiconDataFb* data,
      subako_nlp::hamlex::EntryListTrie<FieldsDecoder>&& entry_list_trie,
      std::optional<JapanesePronunciationListData>&& pronunciations)
      : data_(data),
        entry_list_trie_(std::move(entry_list_trie)),
        pronunciations_(std::move(pronunciations)) {}

  const HamlexJapaneseLexiconDataFb* data_;
  subako_nlp::hamlex::EntryListTrie<FieldsDecoder> entry_list_trie_;
  std::optional<JapanesePronunciationListData> pronunciations_;
};

}  // namespace mecari

#endif  // MECARI_LEXICON_JAPANESE_LEXICON_DATA_H_
