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

#include "mecari/semiotic/japanese_monetary_verbalization.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>

#include "absl/algorithm/container.h"
#include "absl/container/inlined_vector.h"
#include "absl/status/status.h"
#include "absl/status/status_builder.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/ascii.h"
#include "absl/strings/escaping.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "flatbuffers/string.h"
#include "mecari/japanese_pron_and_lex_accent.h"
#include "mecari/pron_type.h"
#include "mecari/semiotic/japanese_ascii_verbalization.h"
#include "mecari/semiotic/japanese_monetary_data/japanese_monetary_data.h"
#include "mecari/semiotic/japanese_monetary_data/japanese_monetary_data.lite.fbs.h"
#include "mecari/semiotic/japanese_number_factorization.h"
#include "mecari/semiotic/japanese_number_verbalization.h"

namespace mecari {

namespace {

using Verbalization =
    absl::InlinedVector<PronAndLexAccent, kMonetaryVerbalizationInlineParts>;

constexpr std::size_t kUnitPronInlineSize = 4;

// We don't have the data for unit spellings so we only set some common ones.
void SetUnitSpelling(
    const CurrencyInfo& info,
    absl::InlinedVector<PronAndLexAccent, kUnitPronInlineSize>& result) {
  if (info.iso4217_code()->string_view() == "JPY") {
    if (result.size() == 1) {
      if (result[0].pron == "にほんえん") {
        result[0].spelling = "日本円";
      } else if (result[0].pron == "えん") {
        result[0].spelling = "円";
      }
    }
  } else if (result.size() == 1) {
    if (result[0].pron == "どる") {
      result[0].spelling = "ドル";
    } else if (result[0].pron == "ぽんど") {
      result[0].spelling = "ポンド";
    } else if (result[0].pron == "ゆーろ") {
      result[0].spelling = "ユーロ";
    }
  }
}

// We don't have the data for subunit spellings so we only set some common ones.
void SetSubunitSpelling(
    const CurrencyInfo& info,
    absl::InlinedVector<PronAndLexAccent, kUnitPronInlineSize>& result) {
  if (info.iso4217_code()->string_view() == "JPY") {
    if (result.size() == 1) result[0].spelling = "銭";
  } else if (result.size() == 1) {
    if (result[0].pron == "せんと") {
      result[0].spelling = "セント";
    } else if (result[0].pron == "ぺんす") {
      result[0].spelling = "ペンス";
    }
  }
}

absl::StatusOr<absl::InlinedVector<PronAndLexAccent, kUnitPronInlineSize>>
VerbalizeUnit(const CurrencyInfo& info, bool use_country) {
  const flatbuffers::String* pron = nullptr;
  if (use_country) {
    pron = info.unit_pron_with_country();
    if (pron == nullptr) pron = info.unit_pron_without_country();
  } else {
    pron = info.unit_pron_without_country();
    if (pron == nullptr) pron = info.unit_pron_with_country();
  }
  if (pron != nullptr) {
    absl::InlinedVector<PronAndLexAccent, kUnitPronInlineSize> result =
        JapaneseMonetaryData::GetVerbalization(pron);
    SetUnitSpelling(info, result);
    return result;
  }

  // If both pronunciations are missing, fall back to verbalizing the code
  // letter-by-letter.
  absl::InlinedVector<PronAndLexAccent, kUnitPronInlineSize> result;
  absl::string_view iso_code(info.iso4217_code()->c_str(),
                             info.iso4217_code()->size());
  if (absl::c_all_of(iso_code, absl::ascii_isalpha)) {
    for (char c : iso_code) result.push_back(*VerbalizeAsciiLetter(c));
    return result;
  }

  return absl::StatusBuilder(absl::StatusCode::kInternal)
         << "Missing unit verbalization for currency " << iso_code;
}

absl::InlinedVector<PronAndLexAccent, 4> GetSubunitPron(
    const CurrencyInfo& info, bool use_country) {
  if (use_country) {
    if (info.subunit_pron_with_country() != nullptr)
      return JapaneseMonetaryData::GetVerbalization(
          info.subunit_pron_with_country());
    return JapaneseMonetaryData::GetVerbalization(
        info.subunit_pron_without_country());
  } else {
    if (info.subunit_pron_without_country() != nullptr)
      return JapaneseMonetaryData::GetVerbalization(
          info.subunit_pron_without_country());
    return JapaneseMonetaryData::GetVerbalization(
        info.subunit_pron_with_country());
  }
}

absl::InlinedVector<PronAndLexAccent, 4> VerbalizeSubunit(
    const CurrencyInfo& info, bool use_country) {
  absl::InlinedVector<PronAndLexAccent, 4> result =
      GetSubunitPron(info, use_country);
  SetSubunitSpelling(info, result);
  return result;
}

// A limited sandhi application.
// We do not use the full suffix word verbalizer here because then
// we'd need to produce a surface known to the suffix word map.
void ApplyUnitSandhi(PronAndLexAccent* last_num, absl::string_view first_unit) {
  if (first_unit == "えん" && last_num->pron == "よん") {
    last_num->pron = "よ";
  } else if (first_unit == "ぽんど" &&
             (last_num->pron == "じゅー" || last_num->pron == "じゅう")) {
    last_num->pron = "じゅっ";
  }
}

void ApplySubunitSandhi(const Digits& digits, PronAndLexAccent* last_num,
                        absl::InlinedVector<PronAndLexAccent, 4>* subunit) {
  const absl::string_view first_subunit = subunit->front().pron;
  if (digits.size() == 1 && digits[0] == 1 && first_subunit == "ぺんす") {
    // One penny is "ぺにー", not "ぺんす".
    subunit->front().pron = "ぺにー";
    subunit->front().spelling = "ペニー";
  } else if ((first_subunit == "せん" || first_subunit == "せんと")) {
    // Cents and sens (Yen subunits) have sokuon on 1, 8, and 10.
    if (last_num->pron == "いち")
      last_num->pron = "いっ";
    else if (last_num->pron == "はち")
      last_num->pron = "はっ";
    else if (last_num->pron == "じゅー" || last_num->pron == "じゅう")
      last_num->pron = "じゅっ";
  }
}

template <std::size_t N>
void Append(const absl::InlinedVector<PronAndLexAccent, N>& verbalization,
            Verbalization* out) {
  for (const auto& part : verbalization) out->push_back(part);
}

absl::Status AppendCardinal(DigitsSpan digits, PronType pron_type,
                            Verbalization* out) {
  ABSL_ASSIGN_OR_RETURN(
      const auto verbalization,
      VerbalizeCardinalFromDigits(digits, /*zero_rei=*/false, pron_type));
  Append(verbalization, out);
  return absl::OkStatus();
}

absl::Status AppendUnit(const CurrencyInfo& currency_info,
                        const bool prefer_country_pron, Verbalization* out) {
  absl::InlinedVector<PronAndLexAccent, kUnitPronInlineSize> words;
  ABSL_ASSIGN_OR_RETURN(words,
                        VerbalizeUnit(currency_info, prefer_country_pron));

  if (!out->empty()) ApplyUnitSandhi(&out->back(), words[0].pron);

  Append(words, out);
  return absl::OkStatus();
}

absl::Status AppendUnitWithAmount(DigitsSpan digits,
                                  const CurrencyInfo& currency_info,
                                  const bool prefer_country_pron,
                                  PronType pron_type, Verbalization* out) {
  ABSL_RETURN_IF_ERROR(AppendCardinal(digits, pron_type, out));
  ABSL_RETURN_IF_ERROR(AppendUnit(currency_info, prefer_country_pron, out));
  return absl::OkStatus();
}

absl::Status AppendSubunitWithAmount(const Digits& digits,
                                     const CurrencyInfo& currency_info,
                                     const bool prefer_country_pron,
                                     PronType pron_type, Verbalization* out) {
  ABSL_RETURN_IF_ERROR(AppendCardinal(digits, pron_type, out));
  auto subunit = VerbalizeSubunit(currency_info, prefer_country_pron);
  if (!out->empty()) ApplySubunitSandhi(digits, &out->back(), &subunit);
  Append(subunit, out);

  return absl::OkStatus();
}

bool HasCountrySubunit(const CurrencyInfo& info) {
  return info.subunit_pron_with_country() != nullptr;
}

}  // namespace

std::optional<Digits> GetAsSubunits(const CurrencyInfo& info,
                                    const Digits& frac_part_digits) {
  constexpr auto decimal_frac_part_to_int =
      [](const Digits& input, std::size_t num_digits) -> std::optional<Digits> {
    auto digits = RemoveZeroesTail(input);
    if (digits.size() > num_digits) return std::nullopt;
    auto result = Digits(digits.begin(), digits.end());
    while (result.size() < num_digits) result.push_back(0);
    result.erase(result.begin(), absl::c_find_if(result, [](std::uint8_t d) {
                   return d != 0;
                 }));
    return result;
  };

  switch (info.subunit_type()) {
    case CurrencySubunitsType::HUNDRED:
      return decimal_frac_part_to_int(frac_part_digits, 2);
    case CurrencySubunitsType::THOUSAND:
      return decimal_frac_part_to_int(frac_part_digits, 3);
    case CurrencySubunitsType::FIVE:
      // Currently not supported, always verbalized as decimal.
      return std::nullopt;
    default:
      return std::nullopt;
  }
}

// iso4217_code must be uppercase.
absl::StatusOr<
    absl::InlinedVector<PronAndLexAccent, kMonetaryVerbalizationInlineParts>>
VerbalizeMonetaryFromIso4217Code(
    const JapaneseMonetaryData& monetary_data,
    CurrencyUnitCountryVerbalizationType country_verbalization_type,
    absl::string_view iso4217_code, absl::string_view int_part,
    absl::string_view frac_part, absl::string_view quantity,
    bool allow_subunits, bool allow_non_country_standalone_subunits,
    PronType pron_type) {
  const auto* currency_info = monetary_data.FindByIso4217Code(iso4217_code);
  if (currency_info == nullptr)
    return absl::InvalidArgumentError(absl::StrCat(
        "Unknown ISO 4217 code: ", absl::Utf8SafeCHexEscape(iso4217_code)));
  Digits int_part_digits;
  if (!int_part.empty()) {
    ABSL_ASSIGN_OR_RETURN(int_part_digits, ParseArabicCardinal(int_part));
  }
  ABSL_ASSIGN_OR_RETURN(auto frac_part_digits,
                        ParseDecimalFractionalPart(frac_part, ToArabicDigit));
  return VerbalizeMonetary(
      *currency_info, country_verbalization_type, std::move(int_part_digits),
      std::move(frac_part_digits), quantity, allow_subunits,
      allow_non_country_standalone_subunits, pron_type);
}

absl::StatusOr<
    absl::InlinedVector<PronAndLexAccent, kMonetaryVerbalizationInlineParts>>
VerbalizeMonetary(
    const CurrencyInfo& currency_info,
    CurrencyUnitCountryVerbalizationType country_verbalization_type,
    DigitsSpan int_part, Digits frac_part, absl::string_view quantity,
    bool allow_subunits, bool allow_non_country_standalone_subunits,
    PronType pron_type) {
  absl::InlinedVector<PronAndLexAccent, kMonetaryVerbalizationInlineParts>
      result;
  const bool zero_frac_part = IsEmptyOrAllZero(frac_part);
  const bool zero_int_part = IsEmptyOrAllZero(int_part);
  const bool prefer_country_pron =
      country_verbalization_type ==
      CurrencyUnitCountryVerbalizationType::WITH_COUNTRY;

  if (currency_info.subunit_pron_with_country() == nullptr &&
      currency_info.subunit_pron_without_country() == nullptr) {
    // We're missing subunit pronunciation, so we cannot verbalize with subunit.
    allow_subunits = false;
  }

  // Subunit verbalization (e.g. 20 cents) can happen when there is no
  // quantity and the subunits can be converted appropriately.
  std::optional<Digits> subunits;
  if (allow_subunits && !zero_frac_part && quantity.empty())
    subunits = GetAsSubunits(currency_info, frac_part);
  if (subunits.has_value()) {
    // `quantity.empty()` is implied here.

    if (zero_int_part) {
      // This condition ensures that we don't verbalize only the subunit if a
      // `WITH_COUNTRY` verbalization was requested but we do not have a
      // country-indicating subunit pronunciation.
      //
      // This behaviour can be overridden by setting
      // `allow_non_country_standalone_subunits` to true.
      const bool can_verbalize_as_subunit_only =
          prefer_country_pron ? (HasCountrySubunit(currency_info) ||
                                 allow_non_country_standalone_subunits)
                              : true;
      if (can_verbalize_as_subunit_only) {
        ABSL_RETURN_IF_ERROR(AppendSubunitWithAmount(
            *subunits, currency_info, prefer_country_pron, pron_type, &result));
        return result;
      }
      subunits = std::nullopt;
    } else {
      ABSL_RETURN_IF_ERROR(AppendUnitWithAmount(
          int_part, currency_info, prefer_country_pron, pron_type, &result));
      ABSL_RETURN_IF_ERROR(AppendSubunitWithAmount(
          *subunits, currency_info, prefer_country_pron, pron_type, &result));
      return result;
    }
  }

  // Verbalize as decimal.
  ABSL_ASSIGN_OR_RETURN(
      auto amount_verbalization,
      VerbalizeDecimalFromDigits(int_part, frac_part, quantity,
                                 /*omit_nil_frac_part=*/true,
                                 /*omit_trailing_frac_part_zeroes=*/true,
                                 pron_type));
  Append(amount_verbalization, &result);
  ABSL_RETURN_IF_ERROR(AppendUnit(currency_info, prefer_country_pron, &result));
  return result;
}

}  // namespace mecari
