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

#include "mecari/japanese_util.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "absl/container/flat_hash_set.h"
#include "absl/status/status.h"
#include "absl/strings/match.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/str_replace.h"
#include "absl/strings/string_view.h"
#include "mecari/japanese_moras.h"
#include "re2/re2.h"
#include "subako_nlp/unicode/utf8_decode.h"
#include "unicode/uchar.h"
#include "unicode/uscript.h"
#include "unicode/utypes.h"

namespace mecari::japanese_util {
namespace {
using ::subako_nlp::DecodeUtf8;
using ::subako_nlp::UnsafeConsumeFirstUtf8CodePoint;
using ::subako_nlp::UnsafeFirstUtf8CodePoint;
using ::subako_nlp::UnsafeFirstUtf8CodePointSlice;
}  // namespace

void ToHiragana(std::string* str) {
  auto& s = *str;
  for (std::size_t i = 0; i < s.size(); ++i) {
    // Katakana block is from E3 82 A0 (U+30A0) to E3 83 BF (U+30FF).
    // https://en.wikipedia.org/wiki/Katakana_(Unicode_block)
    if (s[i] == '\xE3' && (s[i + 1] == '\x82' || s[i + 1] == '\x83') &&
        s[i + 2] != '\0') {
      // Corresponding Hiragana only exists for Katakana in these ranges:
      if ((s[i + 1] == '\x82' && s[i + 2] >= '\xA1') ||
          (s[i + 1] == '\x83' &&
           (s[i + 2] <= '\xB6' ||
            (/* ヽ and ヾ */ s[i + 2] == '\xBD' || s[i + 2] == '\xBE')))) {
        if (s[i + 2] >= '\xA0') {
          s[i + 1] -= 1;
          s[i + 2] -= '\x20';
        } else {
          s[i + 1] -= 2;
          s[i + 2] += '\x20';
        }
      }
      i += 2;
    }
  }
}

void ToKatakana(std::string* str) {
  auto& s = *str;
  for (std::size_t i = 0; i < s.size(); ++i) {
    // Hiragana block is from E3 81 81 (U+3041) to E3 82 9F (U+309F).
    // https://en.wikipedia.org/wiki/Katakana_(Unicode_block)
    if (s[i] == '\xE3' && (s[i + 1] == '\x81' || s[i + 1] == '\x82') &&
        s[i + 2] != '\0') {
      // Corresponding Katakana only exists for Hiragana in these ranges:
      if (s[i + 1] == '\x81' ||
          (s[i + 1] == '\x82' &&
           (s[i + 2] < '\x97' ||
            (/* ゝ and ゞ*/ s[i + 2] == '\x9D' || s[i + 2] == '\x9E')))) {
        if (s[i + 2] < '\xA0') {
          s[i + 1] += 1;
          s[i + 2] += '\x20';
        } else {
          s[i + 1] += 2;
          s[i + 2] -= '\x20';
        }
      }
      i += 2;
    }
  }
}

std::string KanaToHiraganaReading(absl::string_view kana) {
  // Convert small kana.
  std::string result = absl::StrReplaceAll(
      kana, {
                // Characters used to transcribe Ainu:
                {"ㇰ", "く"},
                {"ㇱ", "し"},
                {"ㇲ", "す"},
                {"ㇳ", "と"},
                {"ㇴ", "ぬ"},
                {"ㇵ", "は"},
                {"ㇶ", "ひ"},
                {"ㇷ", "ふ"},
                {"ㇸ", "へ"},
                {"ㇹ", "ほ"},
                {"ㇺ", "む"},
                {"ㇻ", "ら"},
                {"ㇼ", "り"},
                {"ㇽ", "る"},
                {"ㇾ", "れ"},
                {"ㇿ", "ろ"},
                {"ヵ", "か"},  // This is also used in Japanese, e.g. 一ヵ月
                {"ㇷ゚", "ぷ"},
                {"セ゚", "せ"},
                {"ツ゚", "とぅ"},
                {"ト゚", "とぅ"},
                // ヶ is commonly used as か, not け!
                // See https://en.wiktionary.org/wiki/%E3%83%B6.
                {"ヶ", "か"},
                // Not commonly used:
                {"ゕ", "か"},
                {"ゖ", "け"},
            });
  // Convert remaining Katakana to Hiragana.
  ToHiragana(&result);
  return result;
}

bool IsKana(char32_t c) {
  if (c == U'ー') return true;
  UErrorCode err = UErrorCode::U_ZERO_ERROR;
  const UScriptCode script = uscript_getScript(c, &err);
  return script == UScriptCode::USCRIPT_KATAKANA ||
         script == UScriptCode::USCRIPT_HIRAGANA;
}

bool IsKana(absl::string_view input) {
  if (input.empty()) return false;
  do {
    if (!IsKana(UnsafeConsumeFirstUtf8CodePoint(&input))) return false;
  } while (!input.empty());
  return true;
}

bool IsKanji(char32_t c) {
  // NOLINTNEXTLINE(google3-legacy-icu-errorcode)
  UErrorCode err = UErrorCode::U_ZERO_ERROR;
  return uscript_getScript(c, &err) == UScriptCode::USCRIPT_HAN;
}

bool ContainsNonKanaOrKanjiLetter(absl::string_view text) {
  while (!text.empty()) {
    std::size_t cp_len = 0;
    const char32_t cp = DecodeUtf8(text, &cp_len);
    text.remove_prefix(cp_len);
    if ((U_GET_GC_MASK(cp) & U_GC_L_MASK) == 0) continue;
    // Exempt native Japanese USCRIPT_COMMON letters: ー, 〆, 〼, 〱..〵,
    // and halfwidth ｰ, ﾞ, ﾟ.
    if (cp == U'ー' || cp == U'\u3006' || cp == U'\u303C' ||
        (cp >= U'\u3031' && cp <= U'\u3035') || cp == U'\uFF70' ||
        cp == U'\uFF9E' || cp == U'\uFF9F') {
      continue;
    }
    // NOLINTNEXTLINE(google3-legacy-icu-errorcode)
    UErrorCode err = UErrorCode::U_ZERO_ERROR;
    const UScriptCode script = uscript_getScript(cp, &err);
    if (script != UScriptCode::USCRIPT_KATAKANA &&
        script != UScriptCode::USCRIPT_HIRAGANA &&
        script != UScriptCode::USCRIPT_HAN) {
      return true;
    }
  }
  return false;
}

bool IsHiraganaYoon(char32_t c) {
  return c == U'ー' || c == U'ぁ' || c == U'ぃ' || c == U'ぅ' || c == U'ぇ' ||
         c == U'ぉ' || c == U'ゃ' || c == U'ゅ' || c == U'ょ' || c == U'ゎ';
}

bool StartsWithHiraganaYoon(absl::string_view pron) {
  constexpr std::size_t kKanaUtf8Size = 3;
  return pron.size() >= kKanaUtf8Size &&
         IsHiraganaYoon(UnsafeFirstUtf8CodePoint(pron));
}

absl::Status ValidatePron(absl::string_view pron) {
  std::string error_message;
  if (StartsWithHiraganaYoon(pron)) {
    absl::StrAppend(&error_message, "cannot start with ",
                    UnsafeFirstUtf8CodePointSlice(pron));
  }

  absl::string_view remaining = pron;
  while (!remaining.empty()) {
    std::size_t cp_len;
    const char32_t cp = DecodeUtf8(remaining, &cp_len);
    const auto block = ublock_getCode(cp);
    if (block != UBLOCK_HIRAGANA && cp != U'ー') {
      if (!error_message.empty()) error_message.append("; ");
      absl::StrAppend(
          &error_message, "expected Hiragana, got ",
          u_getPropertyValueName(UCHAR_BLOCK, block, U_SHORT_PROPERTY_NAME),
          " ");
      if (u_isprint(cp))
        absl::StrAppend(&error_message, remaining.substr(0, cp_len));
      else
        absl::StrAppend(&error_message, "U+", static_cast<std::uint32_t>(cp));
      break;
    }
    remaining.remove_prefix(cp_len);
  }

  if (!error_message.empty()) return absl::InvalidArgumentError(error_message);
  return absl::OkStatus();
}

bool IsValidPron(absl::string_view pron) {
  static LazyRE2 kHiraganaRe = {"[\\p{Hiragana}ー]+"};
  static LazyRE2 kNeverAllowed = {"[ゖゕゝゞ]"};
  return !StartsWithHiraganaYoon(pron) && RE2::FullMatch(pron, *kHiraganaRe) &&
         !RE2::PartialMatch(pron, *kNeverAllowed);
}

bool IsNumber(absl::string_view input) {
  static LazyRE2 kNumberRe = {
      "[0-9零〇一二三四五六七八九十百千万億兆参壱弐拾阡萬]+"};
  return RE2::FullMatch(input, *kNumberRe);
}

bool IsDecimal(absl::string_view input) {
  static const LazyRE2 kNumberRE = {R"(\d+(\.\d+)?)"};
  return RE2::FullMatch(input, *kNumberRE);
}

bool IsSpecialSound(absl::string_view input) {
  static LazyRE2 kSpecialSoundRe = {"[ゃゅょーんっ]"};
  return RE2::PartialMatch(input, *kSpecialSoundRe);
}

bool StartsWithGeminatableHiragana(absl::string_view input) {
  if (input.empty()) return false;
  const char32_t cp = UnsafeFirstUtf8CodePoint(input);

  // To extract all of the geminated prons in the dictionary, run:
  /*
   rg -i '^.*?pron:[^\t]*っ([^_\t]).*$' \
      ~/mecari-cache/dic_*.ltsv --no-filename -r '$1' | sort | uniq
  */

  // See https://en.wikipedia.org/wiki/Hiragana_(Unicode_block)
  return (cp >= U'か' && cp <= U'ぢ') || (cp >= U'っ' && cp <= U'も') ||
         cp == U'や' || cp == U'ゆ' || cp == U'よ' ||
         (cp >= U'ら' && cp <= U'ろ') || (cp >= U'わ' && cp <= U'ゑ') ||
         cp == U'ん';
}

unsigned DefaultForeignWordAccentType(absl::string_view pron_hiragana) {
  // Simple rule to predict accent type for foreign words:
  // 1. set atype = N - 2 (atype = accent type, N = number of moras).
  // 2. if N <= 3, atype = 1.
  // 3. if N > 4 && pron is ending with い行 + んぐ (ing), atype = 0.
  // 4. if the word is not ending with "ーん" but the last mora is ん,
  // っ or ー, --atype.
  // 5. if mora specified by atype (accent position) is either ん, ー, or っ,
  // --atype.
  // 6. if atype < 1, atype = 1.
  const auto is_suffix_ing = [](absl::string_view pron) {
    constexpr std::size_t kBeforeSize = 3;  // 1 hiragana
    static const auto* const kBefore =
        new absl::flat_hash_set<absl::string_view>{
            {"い", "き", "し", "ち", "に", "ひ", "み", "り", "ゐ", "ぎ", "じ",
             "ぢ", "び", "ぴ", "ぃ"}};
    constexpr absl::string_view kEnd = "んぐ";
    constexpr std::size_t kSize = kBeforeSize + kEnd.size();
    return pron.size() >= kSize &&
           kBefore->contains(pron.substr(pron.size() - kSize, kBeforeSize)) &&
           absl::EndsWith(pron, kEnd);
  };
  const auto is_non_accent_mora = [](absl::string_view m) {
    return m == "ん" || m == "ー" || m == "っ";
  };

  const std::vector<absl::string_view> mora = SplitIntoMoras(pron_hiragana);
  const std::size_t num_mora = mora.size();
  if (num_mora <= 3) return 1;  // num_mora <= 3 --> type 1.
  if (num_mora > 4 && is_suffix_ing(pron_hiragana)) return 0;
  int accent_position = mora.size() - 3;  // 0-based index.
  if (!absl::EndsWith(pron_hiragana, "ーん") && is_non_accent_mora(mora.back()))
    --accent_position;
  while (accent_position >= 1 && is_non_accent_mora(mora[accent_position]))
    --accent_position;
  return std::max(accent_position, 0) + 1;  // 1-based index.
}

VowelType GetHiraganaVowelType(char32_t cp) {
  switch (cp) {
    // あかさたなはまやらわがざだばぱぁゃゎ
    case U'あ':
    case U'か':
    case U'さ':
    case U'た':
    case U'な':
    case U'は':
    case U'ま':
    case U'や':
    case U'ら':
    case U'わ':
    case U'が':
    case U'ざ':
    case U'だ':
    case U'ば':
    case U'ぱ':
    case U'ぁ':
    case U'ゃ':
    case U'ゎ':
      return VowelType::kA;
    // いきしちにひみりぎじぢびぴぃ
    case U'い':
    case U'き':
    case U'し':
    case U'ち':
    case U'に':
    case U'ひ':
    case U'み':
    case U'り':
    case U'ぎ':
    case U'じ':
    case U'ぢ':
    case U'び':
    case U'ぴ':
    case U'ぃ':
      return VowelType::kI;
    // うくすつぬふむゆるゔぐずづぶぷぅゅ
    case U'う':
    case U'く':
    case U'す':
    case U'つ':
    case U'ぬ':
    case U'ふ':
    case U'む':
    case U'ゆ':
    case U'る':
    case U'ゔ':
    case U'ぐ':
    case U'ず':
    case U'づ':
    case U'ぶ':
    case U'ぷ':
    case U'ぅ':
    case U'ゅ':
      return VowelType::kU;
    // えけせてねへめれげぜでべぺぇ
    case U'え':
    case U'け':
    case U'せ':
    case U'て':
    case U'ね':
    case U'へ':
    case U'め':
    case U'れ':
    case U'げ':
    case U'ぜ':
    case U'で':
    case U'べ':
    case U'ぺ':
    case U'ぇ':
      return VowelType::kE;
    // おこそとのほもよろをごぞどぼぽぉょ
    case U'お':
    case U'こ':
    case U'そ':
    case U'と':
    case U'の':
    case U'ほ':
    case U'も':
    case U'よ':
    case U'ろ':
    case U'を':
    case U'ご':
    case U'ぞ':
    case U'ど':
    case U'ぼ':
    case U'ぽ':
    case U'ぉ':
    case U'ょ':
      return VowelType::kO;
    default:
      return VowelType::kNone;
  }
}

}  // namespace mecari::japanese_util
