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

#ifndef MECARI_FOREIGN_SCRIPT_FOREIGN_TO_KANA_VOCABULARY_G2P_VOCABULARY_H_
#define MECARI_FOREIGN_SCRIPT_FOREIGN_TO_KANA_VOCABULARY_G2P_VOCABULARY_H_

#include <cstdint>
#include <cstring>

#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "gloop/util/gtl/extend/debug_printing.h"
#include "gloop/util/gtl/extend/equality.h"
#include "gloop/util/gtl/extend/extend.h"
#include "mecari/foreign_script/foreign_to_kana/vocabulary/g2p_vocabulary.lite.fbs.h"
#include "subako_nlp/hamlex/list_offsets.h"
#include "subako_nlp/hamlex/trie.h"
#include "subako_nlp/int_encoding/int_decode.h"

namespace mecari::foreign_to_kana {

// C++ wrapper for the G2PVocabularyFb FlatBuffer.
// Provides lookup and prefix search capabilities.
class G2PVocabulary {
 public:
  // Creates a G2PVocabulary from a loaded FlatBuffer.
  // `fb` must outlive the G2PVocabulary instance.
  //
  // Complexity: O(1) in vocabulary size; call `Validate()` for full linear
  // validation of untrusted payloads.
  static absl::StatusOr<G2PVocabulary> From(const G2PVocabularyFb* fb);

  // Validates Elias-Fano offsets, `romaji_table` string entries, and all
  // encoded romaji varint IDs.
  //
  // Complexity: O(offsets bytes + encoded_romaji_data bytes +
  // romaji_table size) time, O(1) extra space.
  absl::Status Validate() const;

  G2PVocabulary(G2PVocabulary&&) = default;
  G2PVocabulary& operator=(G2PVocabulary&&) = default;

  // An entry for a grapheme span in the vocabulary.
  struct Entry : public gtl::Extend<Entry>::With<gtl::EqualityExtension,
                                                 gtl::DebugPrintingExtension> {
    absl::string_view romaji;
  };

  class EntriesIterator {
   public:
    EntriesIterator(absl::string_view encoded, const G2PVocabularyFb* fb)
        : encoded_(encoded), fb_(fb), is_end_(encoded.empty()) {
      if (!is_end_) {
        Decode();
      }
    }

    bool operator==(const EntriesIterator& other) const {
      if (is_end_ && other.is_end_) return true;
      if (is_end_ != other.is_end_) return false;
      return encoded_.size() == other.encoded_.size();
    }
    bool operator!=(const EntriesIterator& other) const {
      return !(*this == other);
    }

    EntriesIterator& operator++() {
      if (encoded_.empty()) {
        is_end_ = true;
      } else {
        Decode();
      }
      return *this;
    }

    const Entry& operator*() const { return current_; }
    const Entry* operator->() const { return &current_; }

   private:
    void Decode() {
      uint32_t r_id = 0;
      if (fb_ == nullptr || fb_->romaji_table() == nullptr ||
          !subako_nlp::DecodeVarint32(&encoded_, &r_id) ||
          r_id >= fb_->romaji_table()->size() ||
          fb_->romaji_table()->Get(r_id) == nullptr ||
          fb_->romaji_table()->Get(r_id)->empty()) {
        is_end_ = true;
        encoded_ = {};
        return;
      }
      current_.romaji = fb_->romaji_table()->Get(r_id)->string_view();
    }

    absl::string_view encoded_;
    const G2PVocabularyFb* fb_;
    Entry current_;
    bool is_end_;
  };

  class EntriesRange {
   public:
    EntriesRange(absl::string_view encoded, const G2PVocabularyFb* fb)
        : encoded_(encoded), fb_(fb) {}

    EntriesIterator begin() const { return EntriesIterator(encoded_, fb_); }
    EntriesIterator end() const { return EntriesIterator({}, nullptr); }

   private:
    absl::string_view encoded_;
    const G2PVocabularyFb* fb_;
  };

  // Returns the list of candidate Romaji for an exact match of `span`.
  EntriesRange Lookup(absl::string_view span) const;

  // Returns all keys in the vocabulary that are prefixes of `query`.
  // Useful for lattice population.
  subako_nlp::hamlex::Trie::SearchResults PrefixSearch(
      absl::string_view query) const {
    return trie_.PrefixSearch(query);
  }

  // Decodes the Romaji + EM emission list for a given Trie ID.
  EntriesRange GetRomaji(subako_nlp::hamlex::Trie::Id id) const;

  uint32_t num_spellings() const { return trie_.size(); }
  uint32_t num_unique_romaji_values() const {
    return fb_->romaji_table()->size();
  }
  absl::string_view GetRomajiString(uint32_t id) const {
    if (fb_ == nullptr || fb_->romaji_table() == nullptr ||
        id >= fb_->romaji_table()->size() ||
        fb_->romaji_table()->Get(id) == nullptr) {
      return {};
    }
    return fb_->romaji_table()->Get(id)->string_view();
  }

 private:
  G2PVocabulary(subako_nlp::hamlex::Trie&& trie,
                subako_nlp::hamlex::ListOffsets&& list_offsets,
                const G2PVocabularyFb* fb);

  subako_nlp::hamlex::Trie trie_;
  subako_nlp::hamlex::ListOffsets list_offsets_;
  const G2PVocabularyFb* fb_;  // not owned
};

}  // namespace mecari::foreign_to_kana

#endif  // MECARI_FOREIGN_SCRIPT_FOREIGN_TO_KANA_VOCABULARY_G2P_VOCABULARY_H_
