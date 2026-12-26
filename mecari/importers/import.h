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

#ifndef MECARI_IMPORTERS_IMPORT_H_
#define MECARI_IMPORTERS_IMPORT_H_

#include <string>

#include "absl/status/status.h"
#include "absl/strings/string_view.h"
#include "mecari/corpus.pb.h"
#include "mecari/importers/dictionary_exclude.h"
#include "mecari/model.pb.h"
#include "mecari/pron_converter/pron_aligner_data.h"
#include "mecari/pron_type.h"

namespace mecari::import {

// TODO: Write tests once the spec is finalized.

// Normalizes a corpus token by applying the following transformations:
// 1. Token and pron surfaces are NF(K)C-normalized via
// `japanese_util::NormalizeString`.
// 2. Empty prons are set to "*" or converted from surface kana.
absl::Status NormalizeToken(Token* token);

// Initializes token for dictionary import.
//
// 1. Surface is normalized via `japanese_util::NormalizeString`.
// 2. Katakana in `reading` and  `pron` is converted to hiragana.
// 3. The pronunciation is converted heuristically into the given `pron_type`.
//    This conversion depends on the `pron_type` argument and
//    the optional `pron` argument.
// `pron_aligner_data` must be non-null when `pron_type != PronType::kReadings`.
bool InitializeToken(
    absl::string_view surface, absl::string_view reading,
    absl::string_view pron, PronType pron_type, Token* token,
    const japanese_pron_aligner::PronAlignerData* pron_aligner_data = nullptr);

// Parses the pron_accent representation (e.g., Mozc) and returns pron
// part. e.g., これ_0 => これ
std::string RemoveAccentAnnotation(absl::string_view pron);

// Removes mozc accent annotation, e.g. これ_0 => これ.
void RemoveMozcAccentAnnotation(std::string* pron);

// Returns a concatenation of the pron parts' prons.
std::string ConcatProns(const Token& token);

// Returns the unique key for token.
std::string GetTokenKey(const Token& token);

// Dictionary and Corpus import functions.
absl::Status LoadUnidicDictionary(
    absl::string_view filename, PronType pron_type,
    TextDictionary* text_dictionary,
    const japanese_pron_aligner::PronAlignerData* pron_aligner_data = nullptr,
    const DictionaryExcludeList* excluded_entries = nullptr);

absl::Status LoadBCCWJCorpus(
    absl::string_view filename, const TextDictionary& unidic_dictionary,
    TrainingCorpus* training_corpus, bool singleton_noun_only = false,
    PronType pron_type = PronType::kProns,
    const japanese_pron_aligner::PronAlignerData* pron_aligner_data = nullptr);

absl::Status LoadNeologdDictionary(
    absl::string_view filename, PronType pron_type,
    TextDictionary* text_dictionary,
    const japanese_pron_aligner::PronAlignerData* pron_aligner_data = nullptr);

// Replaces the pron prefix of all entries that start with 言う{いう} with ゆー.
void ReplaceSayIuWithYuu(TextDictionary& dictionary);

}  // namespace mecari::import
#endif  // MECARI_IMPORTERS_IMPORT_H_
