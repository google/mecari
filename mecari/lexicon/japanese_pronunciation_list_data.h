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

#ifndef MECARI_LEXICON_JAPANESE_PRONUNCIATION_LIST_DATA_H_
#define MECARI_LEXICON_JAPANESE_PRONUNCIATION_LIST_DATA_H_

#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <iterator>
#include <ostream>
#include <string>
#include <utility>

#include "absl/algorithm/container.h"
#include "absl/container/inlined_vector.h"
#include "absl/log/check.h"
#include "absl/log/log.h"
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "mecari/lexicon/japanese_pronunciation_codebook.h"
#include "mecari/lexicon/japanese_pronunciation_list_data.lite.fbs.h"
#include "subako_nlp/hamlex/decoders/shrunk_array_element_decoder.h"
#include "subako_nlp/hamlex/trie.h"

namespace mecari {

// A list of pronunciations for entries of a given spelling in the Japanese
// lexicon.
class JapanesePronunciationListData {
 public:
  // Runs O(1) structural checks (null pointers, trie alignment and Marisa
  // header/sections, non-empty trie, and `ShrunkArray` decode-key/header
  // bounds) and maps the trie and `ShrunkArray` index without scanning entries.
  // Call `Validate(num_spellings)` for full linear validation of untrusted
  // inputs. `data` must outlive the returned object.
  //
  // Complexity: O(num_trie_levels) time (typically <= 5) for Marisa trie
  // validation plus O(1) `ShrunkArray` header validation.
  static absl::StatusOr<JapanesePronunciationListData> From(
      const JapanesePronunciationListDataFb* data);

  // Pronunciations consist of multiple part.
  // Each part indicates a potential pitch accent phrase boundary.
  // A pitch accent phrase can only begin at a pronunciation part.
  struct PronunciationPart {
    // Pronunciation in Hiragana.
    std::string pron;

    // A set of lexical pitch accents (usually only one or two elements).
    // The final (predicted) accent may be different from any of these.
    // These accents provide a hint to the accent prediction module.
    absl::InlinedVector<uint8_t, 4> accents;

    // An optional spelling for this pronunciation.
    // For example, for the word is "10" the spelling may be "十".
    std::string spelling;

    void clear() {
      pron.clear();
      accents.clear();
      spelling.clear();
    }
  };

  // Iterates over parts of a pronunciation.
  class PronunciationPartsIterator {
   public:
    using iterator_category = std::input_iterator_tag;
    using value_type = PronunciationPart;
    using pointer = value_type*;
    using reference = value_type&;
    using difference_type = void;

    // Begin iterator
    explicit PronunciationPartsIterator(absl::string_view encoded)
        : encoded_(encoded), end_(FindEnd()) {}

    // End iterator
    PronunciationPartsIterator() = default;

    PronunciationPart operator*() const {
      DCHECK(!AtEnd()) << "dereferencing past-the-end iterator";
      PronunciationPart result;
      const absl::Status status = DecodePart(encoded_.substr(0, end_), result);
      if (!status.ok()) {
        LOG(ERROR) << status;
        result.clear();
      }
      return result;
    }

    PronunciationPartsIterator& operator++() {
      DCHECK(!AtEnd()) << "incrementing past-the-end iterator";
      if (end_ == absl::string_view::npos) {
        encoded_ = {};
      } else {
        encoded_.remove_prefix(end_ + 1);
        end_ = FindEnd();
      }
      return *this;
    }

    [[maybe_unused]] bool operator==(
        const PronunciationPartsIterator& other) const {
      return encoded_.size() == other.encoded_.size();
    }
    [[maybe_unused]] bool operator!=(
        const PronunciationPartsIterator& other) const {
      return !(*this == other);
    }

    bool AtEnd() const { return encoded_.empty(); }

   private:
    absl::string_view::size_type FindEnd() {
      return encoded_.find(
          static_cast<char>(kJapanesePronunciationPartSeparator));
    }

    absl::string_view encoded_;
    absl::string_view::size_type end_;
  };

  class PronunciationPartsIteratorRange {
   public:
    using iterator = PronunciationPartsIterator;
    using const_iterator = PronunciationPartsIterator;
    using value_type = PronunciationPart;

    explicit PronunciationPartsIteratorRange(absl::string_view encoded)
        : encoded_(std::move(encoded)), begin_(encoded), end_() {}

    // Empty range.
    PronunciationPartsIteratorRange() = default;

    // Result must outlive this `PronunciationsPartsIteratorRange`.
    PronunciationPartsIterator begin() const { return begin_; }
    PronunciationPartsIterator end() const { return end_; }

    size_t size() const {
      return encoded_.empty()
                 ? 0
                 : absl::c_count(
                       encoded_,
                       static_cast<char>(kJapanesePronunciationPartSeparator)) +
                       1;
    }
    bool empty() const { return encoded_.empty(); }

   private:
    absl::string_view encoded_;
    PronunciationPartsIterator begin_;
    PronunciationPartsIterator end_;
  };

  class PronunciationsIteratorRange;

  // Iterates over pronunciations of a spelling.
  class PronunciationsIterator {
   public:
    using iterator_category = std::input_iterator_tag;
    using value_type = PronunciationPartsIteratorRange;
    using pointer = value_type*;
    using reference = value_type&;
    using difference_type = void;

    // End iterator
    PronunciationsIterator() = default;

    PronunciationPartsIteratorRange operator*() const {
      DCHECK(!AtEnd()) << "dereferencing past-the-end iterator";
      return PronunciationPartsIteratorRange{encoded_.substr(0, end_)};
    }

    PronunciationsIterator& operator++() {
      DCHECK(!AtEnd()) << "incrementing past-the-end iterator";
      if (end_ == absl::string_view::npos) {
        encoded_ = {};
      } else {
        encoded_.remove_prefix(end_ + 1);
        end_ = FindEnd();
      }
      return *this;
    }

    [[maybe_unused]] bool operator==(
        const PronunciationsIterator& other) const {
      return encoded_.size() == other.encoded_.size();
    }
    [[maybe_unused]] bool operator!=(
        const PronunciationsIterator& other) const {
      return !(*this == other);
    }

    bool AtEnd() const { return encoded_.empty(); }

   private:
    // Begin iterator
    explicit PronunciationsIterator(absl::string_view encoded)
        : encoded_(encoded), end_(FindEnd()) {}

    absl::string_view::size_type FindEnd() {
      return encoded_.find(
          static_cast<char>(kJapanesePronunciationEntrySeparator));
    }

    absl::string_view encoded_;
    absl::string_view::size_type end_;

    friend class PronunciationsIteratorRange;
  };

  class PronunciationsIteratorRange {
   public:
    using iterator = PronunciationsIterator;
    using const_iterator = PronunciationsIterator;
    using value_type = PronunciationPartsIteratorRange;

    explicit PronunciationsIteratorRange(std::string&& encoded)
        : encoded_(std::move(encoded)), begin_(encoded_), end_() {}

    PronunciationsIteratorRange(const PronunciationsIteratorRange&) = delete;
    PronunciationsIteratorRange(PronunciationsIteratorRange&& other) noexcept
        : encoded_(std::move(other.encoded_)),
          begin_(std::move(other.begin_)),
          end_() {
      begin_.encoded_ = encoded_;
    }
    PronunciationsIteratorRange& operator=(const PronunciationsIteratorRange&) =
        delete;
    PronunciationsIteratorRange& operator=(
        PronunciationsIteratorRange&& other) noexcept {
      encoded_ = std::move(other.encoded_);
      begin_ = std::move(other.begin_);
      begin_.encoded_ = encoded_;
      return *this;
    }

    // Empty range.
    PronunciationsIteratorRange() = default;

    // Result must outlive this `PronunciationsIteratorRange`.
    PronunciationsIterator begin() const { return begin_; }
    PronunciationsIterator end() const { return end_; }

    size_t size() const {
      return empty()
                 ? 0
                 : absl::c_count(encoded_,
                                 static_cast<char>(
                                     kJapanesePronunciationEntrySeparator)) +
                       1;
    }
    bool empty() const { return encoded_.empty(); }

   private:
    std::string encoded_;
    PronunciationsIterator begin_;
    PronunciationsIterator end_;
  };

  PronunciationsIteratorRange operator[](uint32_t spelling_index) const {
    return PronunciationsIteratorRange{GetEncoded(spelling_index)};
  }

  // Validates `ShrunkArray` buffer/descriptor/lexicon-3 bounds and verifies
  // that all spelling indices in `[0, num_spellings)` map to valid keys in the
  // pronunciation trie.
  //
  // Complexity: O(num_spellings) time, O(1) extra space.
  absl::Status Validate(std::size_t num_spellings) const;

 private:
  std::string GetEncoded(uint32_t spelling_index) const;
  static absl::Status DecodePart(absl::string_view encoded,
                                 PronunciationPart& pron_part);

  explicit JapanesePronunciationListData(
      const JapanesePronunciationListDataFb* data,
      subako_nlp::hamlex::Trie&& pronunciation_lists_trie,
      subako_nlp::hamlex::ShrunkArrayElementDecoder&& spelling_to_trie_index)
      : data_(data),
        pronunciation_lists_trie_(std::move(pronunciation_lists_trie)),
        spelling_to_trie_index_(std::move(spelling_to_trie_index)) {}

  const JapanesePronunciationListDataFb* data_;
  subako_nlp::hamlex::Trie pronunciation_lists_trie_;
  subako_nlp::hamlex::ShrunkArrayElementDecoder spelling_to_trie_index_;
};

std::ostream& operator<<(
    std::ostream& os,
    const JapanesePronunciationListData::PronunciationPart& part);
std::ostream& operator<<(
    std::ostream& os,
    const JapanesePronunciationListData::PronunciationPartsIteratorRange& pron);

}  // namespace mecari

#endif  // MECARI_LEXICON_JAPANESE_PRONUNCIATION_LIST_DATA_H_
