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

#include "mecari/foreign_script/foreign_to_kana/vocabulary/g2p_vocabulary.h"

#include <cstddef>
#include <cstdint>
#include <utility>

#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "gloop/util/coding/elias_fano/coding.h"
#include "mecari/foreign_script/foreign_to_kana/vocabulary/g2p_vocabulary.lite.fbs.h"
#include "subako_nlp/hamlex/list_offsets.h"
#include "subako_nlp/hamlex/trie.h"
#include "subako_nlp/int_encoding/int_decode.h"

namespace mecari::foreign_to_kana {

G2PVocabulary::G2PVocabulary(subako_nlp::hamlex::Trie&& trie,
                             subako_nlp::hamlex::ListOffsets&& list_offsets,
                             const G2PVocabularyFb* fb)
    : trie_(std::move(trie)), list_offsets_(std::move(list_offsets)), fb_(fb) {}

absl::StatusOr<G2PVocabulary> G2PVocabulary::From(const G2PVocabularyFb* fb) {
  if (fb == nullptr) {
    return absl::InvalidArgumentError("Null G2PVocabularyFb");
  }
  if (fb->trie_data() == nullptr) {
    return absl::InvalidArgumentError("Null trie_data in G2PVocabularyFb");
  }
  if (fb->offsets() == nullptr) {
    return absl::InvalidArgumentError("Null offsets in G2PVocabularyFb");
  }
  if (fb->encoded_romaji_data() == nullptr) {
    return absl::InvalidArgumentError(
        "Null encoded_romaji_data in G2PVocabularyFb");
  }
  if (fb->romaji_table() == nullptr) {
    return absl::InvalidArgumentError("Null romaji_table in G2PVocabularyFb");
  }
  ABSL_ASSIGN_OR_RETURN(auto list_offsets,
                        subako_nlp::hamlex::ListOffsets::From(fb->offsets()));
  ABSL_ASSIGN_OR_RETURN(auto trie,
                        subako_nlp::hamlex::Trie::From(fb->trie_data()));
  if (trie.contains("")) {
    return absl::InvalidArgumentError(
        "G2PVocabularyFb trie_data must not contain an empty grapheme key");
  }
  if (static_cast<std::size_t>(list_offsets.size()) <= trie.size()) {
    return absl::InvalidArgumentError(
        "G2PVocabularyFb offsets has fewer entries than required for trie");
  }
  if (list_offsets.max_value() > fb->encoded_romaji_data()->size()) {
    return absl::InvalidArgumentError(
        "G2PVocabularyFb offsets exceed encoded_romaji_data size");
  }
  return G2PVocabulary(std::move(trie), std::move(list_offsets), fb);
}

absl::Status G2PVocabulary::Validate() const {
  if (fb_ == nullptr || fb_->offsets() == nullptr ||
      fb_->encoded_romaji_data() == nullptr || fb_->romaji_table() == nullptr) {
    return absl::InvalidArgumentError("G2PVocabularyFb has null fields");
  }
  ABSL_RETURN_IF_ERROR(
      subako_nlp::hamlex::ListOffsets::Validate(fb_->offsets()));
  const auto* romaji_table = fb_->romaji_table();
  const std::uint32_t romaji_table_size = romaji_table->size();
  for (std::uint32_t i = 0; i < romaji_table_size; ++i) {
    if (romaji_table->Get(i) == nullptr || romaji_table->Get(i)->empty()) {
      return absl::InvalidArgumentError(
          "G2PVocabularyFb romaji_table contains null or empty string");
    }
  }
  const absl::string_view encoded_data(
      reinterpret_cast<const char*>(fb_->encoded_romaji_data()->data()),
      fb_->encoded_romaji_data()->size());
  const absl::Span<const char> offsets_span(
      reinterpret_cast<const char*>(fb_->offsets()->data()),
      fb_->offsets()->size());
  ABSL_ASSIGN_OR_RETURN(const elias_fano::Decoder offsets_decoder,
                        elias_fano::Decoder::Make(offsets_span));
  const std::size_t num_keys = trie_.size();
  if (static_cast<std::size_t>(offsets_decoder.size()) <= num_keys) {
    return absl::InvalidArgumentError(
        "G2PVocabularyFb offsets has fewer entries than required for trie");
  }
  auto it = offsets_decoder.begin();
  std::uint64_t prev_offset = *it;
  for (std::size_t id = 0; id < num_keys; ++id) {
    ++it;
    const std::uint64_t next_offset = *it;
    if (prev_offset > encoded_data.size() || next_offset < prev_offset ||
        next_offset - prev_offset > encoded_data.size() - prev_offset) {
      return absl::InvalidArgumentError(
          "G2PVocabularyFb offset span out of bounds");
    }
    absl::string_view slice =
        encoded_data.substr(prev_offset, next_offset - prev_offset);
    prev_offset = next_offset;
    while (!slice.empty()) {
      std::uint32_t r_id = 0;
      if (!subako_nlp::DecodeVarint32(&slice, &r_id)) {
        return absl::InvalidArgumentError(
            "G2PVocabularyFb encoded_romaji_data contains malformed varint");
      }
      if (r_id >= romaji_table_size) {
        return absl::InvalidArgumentError(
            "G2PVocabularyFb encoded_romaji_data romaji ID out of range");
      }
    }
  }
  return absl::OkStatus();
}

G2PVocabulary::EntriesRange G2PVocabulary::Lookup(
    absl::string_view span) const {
  return GetRomaji(trie_[span]);
}

G2PVocabulary::EntriesRange G2PVocabulary::GetRomaji(
    subako_nlp::hamlex::Trie::Id id) const {
  if (id == subako_nlp::hamlex::Trie::kInvalidId || id >= trie_.size() ||
      fb_ == nullptr || fb_->encoded_romaji_data() == nullptr) {
    return EntriesRange({}, nullptr);
  }
  const subako_nlp::hamlex::ListOffsets::Span span = list_offsets_.Get(id);
  const std::size_t encoded_size = fb_->encoded_romaji_data()->size();
  if (span.begin > encoded_size || span.size > encoded_size - span.begin) {
    return EntriesRange({}, nullptr);
  }
  return EntriesRange(
      absl::string_view(reinterpret_cast<const char*>(
                            fb_->encoded_romaji_data()->data() + span.begin),
                        span.size),
      fb_);
}

}  // namespace mecari::foreign_to_kana
