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

#ifndef MECARI_PITCH_ACCENT_JAPANESE_ACCENT_LABEL_H_
#define MECARI_PITCH_ACCENT_JAPANESE_ACCENT_LABEL_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

#include "absl/strings/str_cat.h"

namespace mecari {

// Pitch accent phrase start + mora index.
struct JapaneseAccentLabel {
  bool phrase_start;
  std::uint8_t type;

  bool operator==(const JapaneseAccentLabel& other) const {
    return phrase_start == other.phrase_start && type == other.type;
  }
};

inline void PrintAccentDebugString(std::string* out,
                                   JapaneseAccentLabel accent) {
  constexpr char kAccentBeginGroup = '^';
  constexpr char kAccentContinueGroup = '>';
  *out += accent.phrase_start ? kAccentBeginGroup : kAccentContinueGroup;
  absl::StrAppend(out, accent.type);
}

// Returns true if (phrase_start, down_pitch_mora) fits in the byte encoding
// used for optional accent labels (`EncodeAccentLabel(...) + 1` must be in
// `[1, 255]`, since `0` is reserved for unset).
constexpr bool IsValidEncodedAccentLabel(bool phrase_start,
                                         std::size_t down_pitch_mora) {
  return down_pitch_mora < 127 || (down_pitch_mora == 127 && !phrase_start);
}

// Encodes accent information in a byte.
inline std::uint8_t EncodeAccentLabel(bool phrase_start,
                                      std::uint8_t down_pitch_mora) {
  return static_cast<std::uint8_t>((down_pitch_mora << 1) | phrase_start);
}

// Requires non-null accent, index == encoded_accent - 1.
inline bool DecodeAccentPhraseStart(std::uint8_t index) {
  return static_cast<bool>(index & 1);
}

// Requires non-null accent, index == encoded_accent - 1.
inline std::uint8_t DecodeAccentDownPitch(std::uint8_t index) {
  return static_cast<std::uint8_t>(index >> 1);
}

// Decodes accent information from a byte.
inline JapaneseAccentLabel DecodeAccentLabel(std::uint8_t index) {
  return JapaneseAccentLabel{DecodeAccentPhraseStart(index),
                             DecodeAccentDownPitch(index)};
}

// Decodes optional accent information from a byte.
inline std::optional<JapaneseAccentLabel> DecodeOptionalAccentLabel(
    std::uint8_t encoded) {
  if (encoded == 0) return std::nullopt;
  return DecodeAccentLabel(encoded - 1);
}

}  // namespace mecari

#endif  // MECARI_PITCH_ACCENT_JAPANESE_ACCENT_LABEL_H_
