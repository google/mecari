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

#ifndef MECARI_LEXICON_JAPANESE_LEXICON_EXPORT_H_
#define MECARI_LEXICON_JAPANESE_LEXICON_EXPORT_H_

#include "mecari/corpus.pb.h"
#include "mecari/lexicon/japanese_lexicon.h"

namespace mecari {

// Exports all entries from a compiled `HamlexJapaneseLexicon` back into a
// `TextDictionary` proto (preserving spellings, multi-part pronunciations,
// lexical pitch accents, part spellings, tags, and MeCab context info if
// present).
TextDictionary ExportJapaneseLexiconToTextDictionary(
    const HamlexJapaneseLexicon& lexicon);

}  // namespace mecari

#endif  // MECARI_LEXICON_JAPANESE_LEXICON_EXPORT_H_
