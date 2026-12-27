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

#include "mecari/lexicon/japanese_lexicon_data.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>

#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "flatbuffers/base.h"
#include "flatbuffers/buffer.h"
#include "flatbuffers/verifier.h"
#include "gloop/util/coding/elias_fano/coding.h"
#include "gloop/util/coding/elias_fano/options.h"
#include "mecari/lexicon/field_decoders/japanese_mecab_context_info_decoder.h"
#include "mecari/lexicon/japanese_lexicon_data.lite.fbs.h"
#include "mecari/lexicon/japanese_pronunciation_list_data.h"
#include "subako_nlp/hamlex/entry_list_trie.h"
#include "subako_nlp/hamlex/entry_list_trie.lite.fbs.h"
#include "subako_nlp/hamlex/trie.h"
#include "subako_nlp/int_encoding/int_decode.h"

namespace mecari {

namespace {

namespace hamlex = ::subako_nlp::hamlex;

#ifdef __ANDROID__
constexpr std::uintptr_t kRequiredTrieAlignment = 4;
#else
constexpr std::uintptr_t kRequiredTrieAlignment = 8;
#endif

// Validates every entry in a non-reference `entry_list_data` slice after its
// leading fields mask varint has been decoded. Runs in O(remaining.size())
// time with O(1) extra space.
absl::Status ValidateEntryListSlice(std::uint32_t mask,
                                    absl::string_view remaining) {
  constexpr std::uint32_t kTagBit = std::uint32_t{1}
                                    << HamlexJapaneseLexiconData::kTagMaskId;
  constexpr std::uint32_t kMecabBit =
      std::uint32_t{1} << HamlexJapaneseLexiconData::kMecabContextInfoId;
  constexpr std::uint32_t kAllowedMask = kTagBit | kMecabBit;
  while (true) {
    if ((mask & ~kAllowedMask) != 0) {
      return absl::InvalidArgumentError(
          "HamlexJapaneseLexiconDataFb.entry_list_trie.entry_list_data "
          "contains an unsupported field mask.");
    }
    if ((mask & kTagBit) != 0) {
      std::uint32_t tags = 0;
      if (!subako_nlp::DecodeVarint32(&remaining, &tags)) {
        return absl::InvalidArgumentError(
            "HamlexJapaneseLexiconDataFb.entry_list_trie.entry_list_data "
            "contains a malformed tag mask varint.");
      }
    }
    if ((mask & kMecabBit) != 0) {
      std::uint32_t tmp = 0;
      if (!subako_nlp::DecodeVarint32(&remaining, &tmp) ||
          !subako_nlp::DecodeVarint32(&remaining, &tmp) ||
          !subako_nlp::DecodeVarint32(&remaining, &tmp)) {
        return absl::InvalidArgumentError(
            "HamlexJapaneseLexiconDataFb.entry_list_trie.entry_list_data "
            "contains a malformed MeCab context varint.");
      }
    }
    if (remaining.empty()) return absl::OkStatus();
    if (!subako_nlp::DecodeVarint32(&remaining, &mask)) {
      return absl::InvalidArgumentError(
          "HamlexJapaneseLexiconDataFb.entry_list_trie.entry_list_data "
          "contains a malformed fields mask varint.");
    }
  }
}

}  // namespace

absl::StatusOr<HamlexJapaneseLexiconData> HamlexJapaneseLexiconData::From(
    const HamlexJapaneseLexiconDataFb* data, ValidationMode validation) {
  if (data == nullptr) {
    return absl::InvalidArgumentError("HamlexJapaneseLexiconDataFb is null.");
  }
  const auto* entry_list_trie_fb = data->entry_list_trie();
  if (entry_list_trie_fb == nullptr) {
    return absl::InvalidArgumentError(
        "HamlexJapaneseLexiconDataFb is missing entry_list_trie.");
  }
  if (entry_list_trie_fb->trie_data() == nullptr ||
      entry_list_trie_fb->trie_data()->empty()) {
    return absl::InvalidArgumentError(
        "HamlexJapaneseLexiconDataFb.entry_list_trie is missing trie_data.");
  }
  if (reinterpret_cast<std::uintptr_t>(
          entry_list_trie_fb->trie_data()->data()) %
          kRequiredTrieAlignment !=
      0) {
    return absl::InvalidArgumentError(
        "HamlexJapaneseLexiconDataFb.entry_list_trie.trie_data is not "
        "properly aligned.");
  }
  if (entry_list_trie_fb->entry_list_data() == nullptr) {
    return absl::InvalidArgumentError(
        "HamlexJapaneseLexiconDataFb.entry_list_trie is missing "
        "entry_list_data.");
  }
  if (entry_list_trie_fb->entry_list_offsets() == nullptr) {
    return absl::InvalidArgumentError(
        "HamlexJapaneseLexiconDataFb.entry_list_trie is missing "
        "entry_list_offsets.");
  }

  hamlex::Trie entry_list_trie_keys{entry_list_trie_fb->trie_data()};
  const absl::Span<const char> offsets_span(
      reinterpret_cast<const char*>(
          entry_list_trie_fb->entry_list_offsets()->data()),
      entry_list_trie_fb->entry_list_offsets()->size());
  const absl::StatusOr<elias_fano::Options> offsets_opts =
      elias_fano::Options::Decode(offsets_span);
  if (!offsets_opts.ok()) {
    return absl::InvalidArgumentError(
        absl::StrCat("HamlexJapaneseLexiconDataFb.entry_list_trie has invalid "
                     "entry_list_offsets: ",
                     offsets_opts.status().message()));
  }
  if (offsets_opts->version() != elias_fano::Options::VERSION3) {
    return absl::InvalidArgumentError(
        "HamlexJapaneseLexiconDataFb.entry_list_trie.entry_list_offsets has "
        "unsupported Elias-Fano version.");
  }
  if ((offsets_opts->index() & ~std::size_t{elias_fano::Options::ALL}) != 0) {
    return absl::InvalidArgumentError(
        "HamlexJapaneseLexiconDataFb.entry_list_trie.entry_list_offsets has "
        "unknown Elias-Fano index flags.");
  }
  if (static_cast<std::size_t>(offsets_opts->size()) <=
      entry_list_trie_keys.size()) {
    return absl::InvalidArgumentError(
        "HamlexJapaneseLexiconDataFb.entry_list_trie.entry_list_offsets has "
        "fewer entries than required for trie keys.");
  }
  if (offsets_opts->max_value() >
      entry_list_trie_fb->entry_list_data()->size()) {
    return absl::InvalidArgumentError(
        "HamlexJapaneseLexiconDataFb.entry_list_trie.entry_list_offsets "
        "exceeds entry_list_data size.");
  }
  constexpr std::uint64_t kDenseEntryBytes =
      sizeof(std::uint32_t) +
      (elias_fano::Options::kD1 / elias_fano::Options::kD2) *
          sizeof(std::uint16_t);
  const std::uint64_t min_bytes =
      std::uint64_t{elias_fano::Options::EncodingLength(*offsets_opts)} +
      (offsets_opts->bits() + 1 + 7) / 8 +
      (std::uint64_t{offsets_opts->size()} * offsets_opts->width() + 7) / 8 +
      (std::uint64_t{offsets_opts->one_dense_size()} +
       offsets_opts->zero_dense_size()) *
          kDenseEntryBytes;
  if (offsets_span.size() < min_bytes ||
      offsets_span.size() <
          elias_fano::Encoder::MinEncodingBytes(*offsets_opts)) {
    return absl::InvalidArgumentError(
        "HamlexJapaneseLexiconDataFb.entry_list_trie.entry_list_offsets is "
        "truncated.");
  }
  if (validation == ValidationMode::kFull) {
    if (const absl::Status status = elias_fano::Validate(offsets_span);
        !status.ok()) {
      return absl::InvalidArgumentError(absl::StrCat(
          "HamlexJapaneseLexiconDataFb.entry_list_trie has invalid "
          "entry_list_offsets: ",
          status.message()));
    }
    const absl::StatusOr<elias_fano::Decoder> offsets_decoder =
        elias_fano::Decoder::Make(offsets_span);
    if (!offsets_decoder.ok()) {
      return absl::InvalidArgumentError(absl::StrCat(
          "HamlexJapaneseLexiconDataFb.entry_list_trie has invalid "
          "entry_list_offsets: ",
          offsets_decoder.status().message()));
    }
    const absl::string_view entry_list_data(
        reinterpret_cast<const char*>(
            entry_list_trie_fb->entry_list_data()->data()),
        entry_list_trie_fb->entry_list_data()->size());
    const std::size_t num_slices = offsets_opts->size() - 1;
    auto it = offsets_decoder->begin();
    std::uint64_t prev_offset = *it;
    for (std::size_t i = 0; i < num_slices; ++i) {
      ++it;
      const std::uint64_t next_offset = *it;
      absl::string_view slice =
          entry_list_data.substr(prev_offset, next_offset - prev_offset);
      prev_offset = next_offset;
      if (slice.empty()) continue;
      std::uint32_t first_value = 0;
      if (!subako_nlp::DecodeVarint32(&slice, &first_value)) {
        return absl::InvalidArgumentError(
            "HamlexJapaneseLexiconDataFb.entry_list_trie.entry_list_data "
            "contains a malformed varint.");
      }
      if (slice.empty()) {
        if (first_value >= num_slices || first_value == i) {
          return absl::InvalidArgumentError(
              "HamlexJapaneseLexiconDataFb.entry_list_trie.entry_list_data "
              "contains an invalid deduplicating reference.");
        }
        auto ref_it = offsets_decoder->IteratorAt(first_value);
        const std::uint64_t ref_begin = *ref_it;
        const std::uint64_t ref_end = *(++ref_it);
        absl::string_view ref_slice =
            entry_list_data.substr(ref_begin, ref_end - ref_begin);
        std::uint32_t ref_first_value = 0;
        // A deduplicating reference must target a non-reference slice (so data
        // remains after its leading fields mask varint); the target slice
        // itself is fully validated in its own loop iteration.
        if (ref_slice.empty() ||
            !subako_nlp::DecodeVarint32(&ref_slice, &ref_first_value) ||
            ref_slice.empty()) {
          return absl::InvalidArgumentError(
              "HamlexJapaneseLexiconDataFb.entry_list_trie.entry_list_data "
              "contains a deduplicating reference to an invalid or chained "
              "slice.");
        }
      } else {
        ABSL_RETURN_IF_ERROR(ValidateEntryListSlice(first_value, slice));
      }
    }
  }
  std::optional<JapanesePronunciationListData> pronunciations_opt;
  if (data->pronunciation_data() != nullptr) {
    ABSL_ASSIGN_OR_RETURN(
        JapanesePronunciationListData pronunciations,
        JapanesePronunciationListData::From(data->pronunciation_data()));
    if (validation == ValidationMode::kFull) {
      ABSL_RETURN_IF_ERROR(
          pronunciations.ValidateSpellingIndices(entry_list_trie_keys.size()));
    }
    pronunciations_opt.emplace(std::move(pronunciations));
  } else if (!entry_list_trie_keys.empty()) {
    return absl::InvalidArgumentError(
        "HamlexJapaneseLexiconDataFb is missing pronunciation_data for a "
        "non-empty lexicon.");
  }
  ABSL_ASSIGN_OR_RETURN(auto entry_list_trie_values,
                        hamlex::EntryListMapValueDecoder<FieldsDecoder>::From(
                            *entry_list_trie_fb,
                            FieldsDecoder{JapaneseDictionaryTagMaskDecoder{},
                                          JapaneseMecabContextInfoDecoder{}}));
  return HamlexJapaneseLexiconData{
      hamlex::EntryListTrie<FieldsDecoder>{std::move(entry_list_trie_keys),
                                           std::move(entry_list_trie_values)},
      std::move(pronunciations_opt)};
}

absl::StatusOr<HamlexJapaneseLexiconData> HamlexJapaneseLexiconData::From(
    absl::string_view data, ValidationMode validation) {
  if (data.empty()) return absl::InvalidArgumentError("buffer is empty");
  if (data.size() >= FLATBUFFERS_MAX_BUFFER_SIZE) {
    return absl::InvalidArgumentError(
        "HamlexJapaneseLexiconDataFb buffer exceeds maximum FlatBuffer size.");
  }
  const std::uint8_t* raw_data =
      reinterpret_cast<const std::uint8_t*>(data.data());
  if (reinterpret_cast<std::uintptr_t>(raw_data) %
          alignof(flatbuffers::uoffset_t) !=
      0) {
    return absl::InvalidArgumentError(
        "HamlexJapaneseLexiconDataFb buffer is not properly aligned.");
  }
  flatbuffers::Verifier verifier(raw_data, data.size());
  if (!verifier.VerifyBuffer<HamlexJapaneseLexiconDataFb>(nullptr)) {
    return absl::InvalidArgumentError(
        "Invalid HamlexJapaneseLexiconDataFb FlatBuffer.");
  }
  return From(flatbuffers::GetRoot<HamlexJapaneseLexiconDataFb>(raw_data),
              validation);
}

}  // namespace mecari
