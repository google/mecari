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

#include "mecari/lexicon/japanese_lexicon.h"

#include <memory>
#include <optional>
#include <ostream>
#include <string>
#include <utility>
#include <variant>

#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/escaping.h"
#include "absl/strings/string_view.h"
#include "flatbuffers/detached_buffer.h"
#include "mecari/lexicon/japanese_dictionary_tag.h"
#include "mecari/lexicon/japanese_lexicon_data.h"
#include "mecari/lexicon/japanese_lexicon_data.lite.fbs.h"
#include "mecari/lexicon/japanese_pronunciation_list_data.h"
#include "mecari/mecab_mozc/mecab_context_info.h"
#include "subako_nlp/hamlex/entry_list_decoder.h"

namespace mecari {
namespace hamlex = ::subako_nlp::hamlex;

namespace {
using FieldsDecoder = HamlexJapaneseLexiconData::FieldsDecoder;

class EntryBuilderVisitor {
 public:
  explicit EntryBuilderVisitor(HamlexJapaneseLexicon::Entry* out) : out_(out) {}

  void operator()(HamlexJapaneseLexiconData::TagsMask tags) const {
    out_->tags = tags.value;
  }

  void operator()(DictionaryMecabContextInfo mecab_context_info) const {
    out_->mecab_context_info = mecab_context_info;
  }

 private:
  HamlexJapaneseLexicon::Entry* out_;
};
}  // namespace

absl::StatusOr<HamlexJapaneseLexicon> HamlexJapaneseLexicon::From(
    const HamlexJapaneseLexiconDataFb* fb, ValidationMode validation) {
  if (fb == nullptr) {
    return absl::InvalidArgumentError("HamlexJapaneseLexiconDataFb is null.");
  }
  ABSL_ASSIGN_OR_RETURN(auto data,
                        HamlexJapaneseLexiconData::From(fb, validation));
  return HamlexJapaneseLexicon{std::move(data)};
}

// `data` must contain a `HamlexJapaneseLexiconDataFb` flatbuffer with the
// correct identifier.
absl::StatusOr<HamlexJapaneseLexicon> HamlexJapaneseLexicon::From(
    std::string&& data, ValidationMode validation) {
  return From(std::make_unique<std::string>(std::move(data)), validation);
}

// `data` must contain a `HamlexJapaneseLexiconDataFb` flatbuffer with the
// correct identifier.
absl::StatusOr<HamlexJapaneseLexicon> HamlexJapaneseLexicon::From(
    std::unique_ptr<std::string> data, ValidationMode validation) {
  if (data == nullptr) {
    return absl::InvalidArgumentError("Lexicon buffer is null.");
  }
  ABSL_ASSIGN_OR_RETURN(auto lex_data,
                        HamlexJapaneseLexiconData::From(*data, validation));
  return HamlexJapaneseLexicon{std::move(lex_data), std::move(data)};
}

// `data` must contain a `HamlexJapaneseLexiconDataFb` with the correct
// identifier.
absl::StatusOr<HamlexJapaneseLexicon> HamlexJapaneseLexicon::From(
    flatbuffers::DetachedBuffer&& data, ValidationMode validation) {
  ABSL_ASSIGN_OR_RETURN(
      auto lex_data,
      HamlexJapaneseLexiconData::From(
          absl::string_view(reinterpret_cast<const char*>(data.data()),
                            data.size()),
          validation));
  return HamlexJapaneseLexicon{std::move(lex_data), std::move(data)};
}

bool HamlexJapaneseLexicon::Contains(absl::string_view spelling,
                                     absl::string_view pron) const {
  std::optional<hamlex::EntryListDecoder<FieldsDecoder>> entries =
      data_.entries()[spelling];
  if (!entries.has_value()) return false;
  const JapanesePronunciationListData::PronunciationsIteratorRange
      pronunciations = data_.pronunciations()[entries->id()];
  for (JapanesePronunciationListData::PronunciationPartsIteratorRange&&
           entry_pron_parts : pronunciations) {
    JapanesePronunciationListData::PronunciationPartsIterator it =
        entry_pron_parts.begin();
    if ((*it).pron != pron) continue;
    ++it;
    if (it == entry_pron_parts.end()) return true;
  }
  return false;
}

absl::Status HamlexJapaneseLexicon::DecodeEntry(
    hamlex::EntryListDecoder<
        HamlexJapaneseLexiconData::FieldsDecoder>::Iterator& entries_iterator,
    const JapanesePronunciationListData::PronunciationsIterator&
        pronunciations_iterator,
    Entry& out) {
  out.pronunciation = *pronunciations_iterator;
  EntryBuilderVisitor visitor{&out};
  for (absl::StatusOr<FieldsDecoder::value_type>& field : *entries_iterator) {
    ABSL_RETURN_IF_ERROR(field.status());
    std::visit(visitor, *field);
  }
  return absl::OkStatus();
}

std::ostream& operator<<(std::ostream& os,
                         const HamlexJapaneseLexicon::Entry& entry) {
  bool space_before = false;
  if (!entry.pronunciation.empty()) {
    os << "pron_parts " << entry.pronunciation;
    space_before = true;
  }
  if (entry.tags != 0) {
    if (space_before) os << " ";
    os << "tags: [" << mecari::JapaneseDictionaryTagsString(entry.tags) << "]";
    space_before = true;
  }
  if (entry.mecab_context_info.has_value()) {
    if (space_before) os << " ";
    os << *entry.mecab_context_info;
  }
  return os;
}

std::ostream& operator<<(std::ostream& os,
                         const HamlexJapaneseLexicon::Entries& entries) {
  os << "spelling: \"" << absl::Utf8SafeCHexEscape(entries.spelling)
     << "\" entries: [";
  auto it = entries.entries.begin();
  const auto end = entries.entries.end();
  if (it != end) {
    while (true) {
      os << " { " << *it << " }";
      if (++it == end) break;
      os << ",";
    }
  }
  return os << "]";
}

std::ostream& operator<<(
    std::ostream& os,
    const HamlexJapaneseLexicon::QueryResults& query_results) {
  auto it = query_results.begin();
  const auto end = query_results.end();
  if (it != end) {
    while (true) {
      os << *it;
      if (++it == end) break;
      os << "\n";
    }
  }
  return os;
}

}  // namespace mecari
