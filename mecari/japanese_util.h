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

#ifndef MECARI_JAPANESE_UTIL_H_
#define MECARI_JAPANESE_UTIL_H_

#include <string>

#include "absl/status/status.h"
#include "absl/strings/string_view.h"

namespace mecari::japanese_util {

// Converts all Katakana characters to Hiragana where possible.
void ToHiragana(std::string* str);
inline std::string ToHiragana(absl::string_view katakana) {
  std::string output = std::string(katakana);
  ToHiragana(&output);
  return output;
}

// Converts all Hiragana characters to Katakana where possible.
void ToKatakana(std::string* str);
inline std::string ToKatakana(absl::string_view hiragana) {
  std::string output = std::string(hiragana);
  ToKatakana(&output);
  return output;
}

// Converts a kana sequence to hiragana.
//
// This is similar to converting all katakana to hiragana, except it
// also replace small form kana from the Katakana Phonetic Extensions block,
// and also ゕ and ゖ, with regular Hiragana.
// Note that this replaces ヶ with か rather than け.
std::string KanaToHiraganaReading(absl::string_view kana);

// Returns true if a code point is a kana.
// The following code points are considered kana:
// * U'ー'
// * Primary script: USCRIPT_KATAKANA
// * Primary script: USCRIPT_HIRAGANA
bool IsKana(char32_t c);

// Returns true if the string is not empty and consists entirely of Hiragana
// and/or Katakana.
bool IsKana(absl::string_view input);

// Returns true if a code point is Kanji (Primary script: `USCRIPT_HAN`).
bool IsKanji(char32_t c);

// Returns true if `text` contains any Unicode letter (`U_GC_L_MASK`) that is
// neither Kana, Kanji (`USCRIPT_HAN`), nor a Japanese common-script letter
// (such as ー, 〆, 〼, vertical kana repeat marks, or halfwidth kana marks).
bool ContainsNonKanaOrKanjiLetter(absl::string_view text);

// Returns true if the code point is one of ーぁぃぅぇぉゃゅょゎ.
// These small kana are not allowed to start a pronunciation.
bool IsHiraganaYoon(char32_t c);

// Whether the pron starts with one of ーぁぃぅぇぉゃゅょゎ.
//
// * Includes the prolonged sound mark ー, which isn't actually yōon.
// * Does not include ゐ and ゑ. They are obsolete and small kana for them are
//   not in Unicode.
// * Does not include other small kana that do not indicate yōon, such as
// っゕゖ.
//
// See https://en.wikipedia.org/wiki/Y%C5%8Don
bool StartsWithHiraganaYoon(absl::string_view pron);

// Returns true if `pron` is a valid pron.
// Valid prons are non-empty strings that consist of Hiragana and "ー" and
// do not start with yoon.
bool IsValidPron(absl::string_view pron);

// Same as `IsValidPron` but returns a non-OK status with
// details about why the pron is invalid.
absl::Status ValidatePron(absl::string_view pron);

// NOTE: IsNumber and IsDecimal do not support "," group separators
// because these are stripped by normalization.
// Negative numbers are not supported because "-" is a separate token.

// Whether the input is a Japanese or Arabic number.
// Returns false for negative numbers and decimals.
bool IsNumber(absl::string_view input);

// Whether the input is an Arabic number with an optional decimal part.
// Returns false for negative numbers.
bool IsDecimal(absl::string_view input);

// Whether the `input` contains any of ゃゅょーんっ.
bool IsSpecialSound(absl::string_view input);

// Whether the input starts with a hiragana that can be preceded by っ.
bool StartsWithGeminatableHiragana(absl::string_view input);

// Returns predicted accent type of adopted word given `pron` using a set of
// rules. The pron must be in hiragana.
unsigned DefaultForeignWordAccentType(absl::string_view pron_hiragana);

enum class VowelType {
  kNone,
  // あかさたなはまやらわがざだばぱぁゃゎ
  kA,
  // いきしちにひみりぎじぢびぴぃ
  kI,
  // うくすつぬふむゆるゔぐずづぶぷぅゅ
  kU,
  // えけせてねへめれげぜでべぺぇ
  kE,
  // おこそとのほもよろをごぞどぼぽぉょ
  kO,
};
// Returns the vowel type of a Hiragana code point.
// E.g. GetHiraganaVowelType(U'か') == VowelType::kA
VowelType GetHiraganaVowelType(char32_t cp);

}  // namespace mecari::japanese_util

#endif  // MECARI_JAPANESE_UTIL_H_
