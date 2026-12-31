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

#ifndef MECARI_LEXICON_JAPANESE_LEXICON_H_
#define MECARI_LEXICON_JAPANESE_LEXICON_H_

#include <cstddef>
#include <iosfwd>
#include <iterator>
#include <memory>
#include <optional>
#include <ostream>
#include <string>
#include <utility>
#include <variant>

#include "absl/log/check.h"
#include "absl/log/log.h"
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "flatbuffers/detached_buffer.h"
#include "mecari/lexicon/japanese_dictionary_tag.h"
#include "mecari/lexicon/japanese_lexicon_data.h"
#include "mecari/lexicon/japanese_lexicon_data.lite.fbs.h"
#include "mecari/lexicon/japanese_pronunciation_list_data.h"
#include "mecari/mecab_mozc/mecab_context_info.h"
#include "subako_nlp/hamlex/entry_list_decoder.h"
#include "subako_nlp/hamlex/entry_list_trie.h"
#include "subako_nlp/hamlex/trie.h"

namespace mecari {

// Japanese lexicon, powered by Hamlex core.
class HamlexJapaneseLexicon {
  using Storage =
      std::variant<std::unique_ptr<std::string>, flatbuffers::DetachedBuffer>;

  using SearchResults = subako_nlp::hamlex::EntryListTrie<
      HamlexJapaneseLexiconData::FieldsDecoder>::SearchResults;

 public:
  struct Entry {
    JapanesePronunciationListData::PronunciationPartsIteratorRange
        pronunciation;
    mecari::JapaneseDictionaryTagMaskType tags;
    std::optional<mecari::DictionaryMecabContextInfo> mecab_context_info;

    void clear() {
      pronunciation = {};
      tags = 0;
      mecab_context_info = {};
    }
  };

  // Iterator over a list of entries.
  //
  // Can only be used once.
  class EntriesIterator {
   public:
    using iterator_category = std::input_iterator_tag;
    using value_type = const Entry&;
    using pointer = const Entry*;
    using reference = const Entry&;
    using difference_type = void;

    // non-end iterator
    EntriesIterator(subako_nlp::hamlex::EntryListDecoder<
                        HamlexJapaneseLexiconData::FieldsDecoder>::Iterator&&
                        entries_iterator,
                    JapanesePronunciationListData::PronunciationsIterator&&
                        pronunciations_iterator)
        : entries_iterator_(std::move(entries_iterator)),
          pronunciations_iterator_(std::move(pronunciations_iterator)) {
      if (!AtEnd()) {
        value_.emplace();
        Decode();
      }
    }

    // end iterator
    EntriesIterator() : entries_iterator_(), pronunciations_iterator_() {}

    const Entry& operator*() const {
      DCHECK(!AtEnd()) << "dereferencing past-the-end iterator";
      return value_.value();
    }

    EntriesIterator& operator++() {
      DCHECK(!AtEnd()) << "incrementing past-the-end iterator";
      ++entries_iterator_;
      ++pronunciations_iterator_;
      if (AtEnd()) {
        value_ = std::nullopt;
      } else {
        value_->clear();
        Decode();
      }
      return *this;
    }

    bool operator==(const EntriesIterator& other) const {
      if (AtEnd() && other.AtEnd()) return true;
      if (AtEnd() != other.AtEnd()) return false;
      return entries_iterator_ == other.entries_iterator_ &&
             pronunciations_iterator_ == other.pronunciations_iterator_;
    }
    bool operator!=(const EntriesIterator& other) const {
      return !(*this == other);
    }

    bool AtEnd() const {
      return entries_iterator_.AtEnd() || pronunciations_iterator_.AtEnd();
    }

   private:
    void Decode() {
      const absl::Status status =
          DecodeEntry(entries_iterator_, pronunciations_iterator_, *value_);
      if (!status.ok()) {
        LOG(ERROR) << status;
        value_->clear();
      }
    }

    subako_nlp::hamlex::EntryListDecoder<
        HamlexJapaneseLexiconData::FieldsDecoder>::Iterator entries_iterator_;
    JapanesePronunciationListData::PronunciationsIterator
        pronunciations_iterator_;
    std::optional<Entry> value_;
  };

  // Iterates over entries.
  //
  // Can only be used once.
  class EntriesIteratorRange {
   public:
    using iterator = EntriesIterator;
    using const_iterator = EntriesIterator;
    using value_type = const Entry&;

    EntriesIteratorRange(
        subako_nlp::hamlex::EntryListDecoder<
            HamlexJapaneseLexiconData::FieldsDecoder>&& decoder,
        JapanesePronunciationListData::PronunciationsIteratorRange&& prons)
        : decoder_(std::move(decoder)), prons_(std::move(prons)) {}

    // Empty range.
    EntriesIteratorRange() = default;

    // Result must outlive this `EntriesIteratorRange`.
    EntriesIterator begin() const {
      return EntriesIterator{decoder_.begin(), prons_.begin()};
    }

    EntriesIterator end() const { return EntriesIterator{}; }

    // Reflects `prons_` only; if encoded entry counts disagree or `Decode()`
    // returned an empty decoder, `size()` is an upper bound and `empty()` may
    // be false even when iteration yields no elements.
    bool empty() const { return prons_.empty(); }
    size_t size() const { return prons_.size(); }

   private:
    subako_nlp::hamlex::EntryListDecoder<
        HamlexJapaneseLexiconData::FieldsDecoder>
        decoder_;
    JapanesePronunciationListData::PronunciationsIteratorRange prons_;
  };

  struct Entries {
    std::string spelling;
    EntriesIteratorRange entries;
  };

  class QueryResults;

  struct Iterator {
   public:
    using iterator_category = std::input_iterator_tag;
    using value_type = Entries;
    using pointer = value_type*;
    using reference = value_type&;
    using difference_type = int;

    Entries operator*() {
      auto [spelling, entry_list_decoder] = *iterator;
      const subako_nlp::hamlex::Trie::Id id = entry_list_decoder.id();
      if (id >= lexicon->size() ||
          entry_list_decoder.begin() == entry_list_decoder.end()) {
        return Entries{std::string(spelling), EntriesIteratorRange{}};
      }
      return Entries{std::string(spelling),
                     EntriesIteratorRange{std::move(entry_list_decoder),
                                          lexicon->data_.pronunciations()[id]}};
    }

    Iterator& operator++() {
      ++iterator;
      return *this;
    }

    class ValueProxy {
     public:
      explicit ValueProxy(Entries&& value) : value_(std::move(value)) {}
      value_type& operator*() { return value_; }

     private:
      Entries value_;
    };

    ValueProxy operator++(int) {
      ValueProxy result{*(*this)};
      ++(*this);
      return result;
    }

    [[maybe_unused]] bool operator==(const Iterator& other) const {
      return iterator == other.iterator;
    }
    [[maybe_unused]] bool operator!=(const Iterator& other) const {
      return !(*this == other);
    }

    // This class can only be constructed via aggregate initialization
    // because `iterator` is non-copyable.

    const HamlexJapaneseLexicon* lexicon;
    SearchResults::iterator iterator;
  };

  class QueryResults {
   public:
    using value_type = typename Iterator::value_type;
    using iterator = Iterator;
    using const_iterator = Iterator;

    Iterator begin() const { return Iterator{lexicon_, results_.begin()}; }
    Iterator end() const { return Iterator{lexicon_, results_.end()}; }
    bool empty() const { return results_.empty(); }
    std::size_t size() const { return results_.size(); }

   private:
    // `lexicon` must not be null and must outlive this object.
    QueryResults(const HamlexJapaneseLexicon* lexicon, SearchResults&& results)
        : lexicon_(lexicon), results_(std::move(results)) {}

    const HamlexJapaneseLexicon* lexicon_;
    SearchResults results_;
    friend class HamlexJapaneseLexicon;
  };

  // `fb` must not be null and must outlive the result.
  //
  // Complexity: O(1) in lexicon size. Call `Validate()` for full linear
  // validation of untrusted models.
  static absl::StatusOr<HamlexJapaneseLexicon> From(
      const HamlexJapaneseLexiconDataFb* fb);

  // `data` must contain a `HamlexJapaneseLexiconDataFb` flatbuffer with the
  // correct identifier.
  //
  // Complexity: O(1) in lexicon size (`flatbuffers::Verifier` checks `[ubyte]`
  // vector bounds in O(1)). Call `Validate()` for full linear validation of
  // untrusted models.
  static absl::StatusOr<HamlexJapaneseLexicon> From(std::string&& data);

  // `data` must contain a `HamlexJapaneseLexiconDataFb` flatbuffer with the
  // correct identifier.
  //
  // Complexity: O(1) in lexicon size. Call `Validate()` for full linear
  // validation of untrusted models.
  static absl::StatusOr<HamlexJapaneseLexicon> From(
      std::unique_ptr<std::string> data);

  // `data` must contain a `HamlexJapaneseLexiconDataFb` with the correct
  // identifier.
  //
  // Complexity: O(1) in lexicon size. Call `Validate()` for full linear
  // validation of untrusted models.
  static absl::StatusOr<HamlexJapaneseLexicon> From(
      flatbuffers::DetachedBuffer&& data);

  explicit HamlexJapaneseLexicon(
      HamlexJapaneseLexiconData&& data,
      std::optional<Storage>&& storage = std::nullopt)
      : data_(std::move(data)), storage_(std::move(storage)) {}

  // Runs full linear validation of the lexicon payload (Elias-Fano offsets,
  // entry-list slices, `ShrunkArray` bounds, and spelling-to-pronunciation
  // indices).
  //
  // Complexity: O(entry_list_offsets bytes + entry_list_data bytes +
  // num_spellings) time, O(1) extra space.
  absl::Status Validate() const { return data_.Validate(); }

  // Search for spellings that are prefixes of the given query.
  QueryResults PrefixSearch(absl::string_view query) const {
    return QueryResults{this, data_.entries().PrefixSearch(query)};
  }

  // Search for spellings that begin with the given `query`.
  // If an empty string is passed, the result is the entire lexicon.
  QueryResults PredictiveSearch(absl::string_view query) const {
    return QueryResults{this, data_.entries().PredictiveSearch(query)};
  }

  // Search for the given spelling.
  EntriesIteratorRange operator[](absl::string_view spelling) const {
    std::optional<subako_nlp::hamlex::EntryListDecoder<
        HamlexJapaneseLexiconData::FieldsDecoder>>
        entries = data_.entries()[spelling];
    if (!entries.has_value()) {
      return EntriesIteratorRange{};
    }
    const subako_nlp::hamlex::Trie::Id id = entries->id();
    if (id >= size() || entries->begin() == entries->end()) {
      return EntriesIteratorRange{};
    }
    return EntriesIteratorRange{*std::move(entries),
                                data_.pronunciations()[id]};
  }

  // Whethere the lexicon contains an entry for the spelling with a single pron
  // part that equals `pron`.
  bool Contains(absl::string_view spelling, absl::string_view pron) const;

  // The number of spellings in the lexicon.
  std::size_t size() const { return data_.entries().size(); }

 private:
  static absl::Status DecodeEntry(
      subako_nlp::hamlex::EntryListDecoder<
          HamlexJapaneseLexiconData::FieldsDecoder>::Iterator& entries_iterator,
      const JapanesePronunciationListData::PronunciationsIterator&
          pronunciations_iterator,
      Entry& out);

  HamlexJapaneseLexiconData data_;

  std::optional<Storage> storage_;

  friend struct Iterator;
};

std::ostream& operator<<(std::ostream& os,
                         const HamlexJapaneseLexicon::Entry& entry);
std::ostream& operator<<(std::ostream& os,
                         const HamlexJapaneseLexicon::Entries& entries);
std::ostream& operator<<(
    std::ostream& os, const HamlexJapaneseLexicon::QueryResults& query_results);

}  // namespace mecari

#endif  // MECARI_LEXICON_JAPANESE_LEXICON_H_
