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

#include "mecari/lexicon/japanese_pronunciation_list_data.h"

#include <cstddef>
#include <cstdint>
#include <ostream>
#include <string>
#include <utility>

#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/escaping.h"
#include "absl/strings/string_view.h"
#include "gloop/util/status/ret_check.h"
#include "mecari/lexicon/japanese_pronunciation_codebook.h"
#include "mecari/lexicon/japanese_pronunciation_list_data.lite.fbs.h"
#include "subako_nlp/hamlex/decoders/shrunk_array_element_decoder.h"
#include "subako_nlp/hamlex/trie.h"

namespace mecari {

namespace {

namespace hamlex = ::subako_nlp::hamlex;

}  // namespace

absl::StatusOr<JapanesePronunciationListData>
JapanesePronunciationListData::From(
    const JapanesePronunciationListDataFb* data) {
  if (data == nullptr) {
    return absl::InvalidArgumentError(
        "JapanesePronunciationListDataFb is null.");
  }
  ABSL_ASSIGN_OR_RETURN(hamlex::Trie pronunciation_lists_trie,
                        hamlex::Trie::From(data->trie()));
  if (pronunciation_lists_trie.empty()) {
    return absl::InvalidArgumentError(
        "JapanesePronunciationListDataFb.trie has no keys.");
  }
  ABSL_ASSIGN_OR_RETURN(
      hamlex::ShrunkArrayElementDecoder spelling_to_trie_index,
      hamlex::ShrunkArrayElementDecoder::From(data->spelling_to_trie_index()));
  return JapanesePronunciationListData{
      data,
      std::move(pronunciation_lists_trie),
      std::move(spelling_to_trie_index),
  };
}

absl::Status JapanesePronunciationListData::Validate(
    std::size_t num_spellings) const {
  ABSL_RETURN_IF_ERROR(hamlex::ShrunkArrayElementDecoder::Validate(
      data_->spelling_to_trie_index(), num_spellings));
  const std::size_t trie_size = pronunciation_lists_trie_.size();
  if (num_spellings > 0 && trie_size == 0) {
    return absl::InvalidArgumentError(
        "JapanesePronunciationListData trie is empty for a non-empty lexicon.");
  }
  for (std::size_t id = 0; id < num_spellings; ++id) {
    if (spelling_to_trie_index_[id] >= trie_size) {
      return absl::InvalidArgumentError(
          "JapanesePronunciationListData.spelling_to_trie_index contains an "
          "out-of-range trie index.");
    }
  }
  return absl::OkStatus();
}

std::string JapanesePronunciationListData::GetEncoded(
    uint32_t spelling_index) const {
  return pronunciation_lists_trie_[spelling_to_trie_index_[spelling_index]];
}

absl::Status JapanesePronunciationListData::DecodePart(
    absl::string_view encoded,
    JapanesePronunciationListData::PronunciationPart& pron_part) {
  while (!encoded.empty() &&
         static_cast<uint8_t>(encoded[0]) <= kJapanesePronunciationMaxCode &&
         static_cast<uint8_t>(encoded[0]) !=
             kJapanesePronunciationSpellingSeparator) {
    ABSL_ASSIGN_OR_RETURN(
        const std::string symbol,
        FromJapanesePronunciationSymbolCode(static_cast<uint8_t>(encoded[0])));
    pron_part.pron.append(symbol);
    encoded.remove_prefix(1);
  }
  while (!encoded.empty() && static_cast<uint8_t>(encoded[0]) !=
                                 kJapanesePronunciationSpellingSeparator) {
    const auto c = static_cast<uint8_t>(encoded[0]);
    encoded.remove_prefix(1);
    RET_CHECK_GT(c, kJapanesePronunciationMaxCode);
    pron_part.accents.push_back(static_cast<uint8_t>(c) -
                                (kJapanesePronunciationMaxCode + 1));
  }
  if (!encoded.empty() && static_cast<uint8_t>(encoded[0]) ==
                              kJapanesePronunciationSpellingSeparator) {
    encoded.remove_prefix(1);
    pron_part.spelling = std::string(encoded);
  }
  return absl::OkStatus();
}

std::ostream& operator<<(
    std::ostream& os,
    const JapanesePronunciationListData::PronunciationPart& part) {
  os << "pron: \"" << absl::Utf8SafeCHexEscape(part.pron) << "\"";
  if (part.accents.size() == 1) {
    os << " lex_accent_type: " << static_cast<unsigned>(part.accents[0]);
  } else if (part.accents.size() > 1) {
    os << " lex_accent_type: [";
    auto it = part.accents.begin();
    const auto end = part.accents.end();
    while (true) {
      os << static_cast<unsigned>(*it);
      if (++it == end) break;
      os << ", ";
    }
    os << "]";
  }
  if (!part.spelling.empty()) {
    os << " spelling: \"" << absl::Utf8SafeCHexEscape(part.spelling) << "\"";
  }
  return os;
}

std::ostream& operator<<(
    std::ostream& os,
    const JapanesePronunciationListData::PronunciationPartsIteratorRange&
        pron) {
  const size_t size = pron.size();
  if (size == 1) {
    os << "{ " << (*pron.begin()) << " }";
  } else if (size > 1) {
    os << "[";
    for (const JapanesePronunciationListData::PronunciationPart& part : pron)
      os << " { " << part << " }";
    os << " ]";
  }
  return os;
}

}  // namespace mecari
