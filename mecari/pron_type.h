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

#ifndef MECARI_PRON_TYPE_H_
#define MECARI_PRON_TYPE_H_

#include <string>

#include "absl/strings/string_view.h"
#include "mecari/japanese_lattice_populator.lite.fbs.h"

namespace mecari {

// Defines the type of pronunciations used for Mecari nodes.
//
// Overview with examples:
//
// Text              | `kReadings` | `kProns`   | `kTenji`
// ------------------|-------------|------------|----------------
// 東京　　　　　　　　　|　とうきょう　　|　とーきょー　| とーきょー
// 平成　　　　　　　　　|　へいせい　　　|　へーせー　　| へいせい
// は（ｐａｒｔｉｃｌｅ）|　は　　　　　　|　わ　　　　　| わ
// へ（ｐａｒｔｉｃｌｅ）|　へ　　　　　　|　え　　　　　| え
// を（ｐａｒｔｉｃｌｅ）|　を　　　　　　|　お　　　　　| を
enum class PronType {
  // Pronunciations as used in text-to-speech:
  // 1. Full vowel elongation (東京 = とーきょー, 平成 = へーせー)
  // 2. Particles are as-pronounced: は → わ、へ → え, を → お.
  kProns,

  // Readings as used in ruby annotations:
  // 1. No vowel elongation (東京 = とうきょう, 平成 = へいせい)
  // 2. Particles are as-written: は → は、へ → ヘ, を → を.
  kReadings,

  // Pronunciations corresponding to Tenji (Japanese Braille)
  // 1. Partial vowel elongation (東京 = とーきょー, 平成 = へいせい)
  // 2. Particle are as-pronounced except for を: は → わ、へ → え, を → を.
  kTenji,
};

inline bool AbslParseFlag(absl::string_view str, PronType* out,
                          std::string* error) {
  if (str == "prons") {
    *out = PronType::kProns;
  } else if (str == "readings") {
    *out = PronType::kReadings;
  } else if (str == "tenji") {
    *out = PronType::kTenji;
  } else {
    *error = "Invalid boundary type";
    return false;
  }
  return true;
}

inline std::string AbslUnparseFlag(PronType pron_type) {
  switch (pron_type) {
    case PronType::kProns:
      return "prons";
    case PronType::kReadings:
      return "readings";
    case PronType::kTenji:
      return "tenji";
  }
}

inline JapaneseOutputType PronTypeToJapaneseOutputType(PronType pron_type) {
  switch (pron_type) {
    case PronType::kProns:
      return JapaneseOutputType::HIRAGANA_PRONUNCIATION;
    case PronType::kReadings:
      return JapaneseOutputType::HIRAGANA_READING;
    case PronType::kTenji:
      return JapaneseOutputType::HIRAGANA_FOR_TENJI;
  }
}

inline PronType JapaneseOutputTypeToPronType(JapaneseOutputType output_type) {
  switch (output_type) {
    case JapaneseOutputType::HIRAGANA_PRONUNCIATION:
      return PronType::kProns;
    case JapaneseOutputType::HIRAGANA_READING:
      return PronType::kReadings;
    case JapaneseOutputType::HIRAGANA_FOR_TENJI:
      return PronType::kTenji;
  }
}

}  // namespace mecari

#endif  // MECARI_PRON_TYPE_H_
