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

#include "mecari/pron_converter/convert_to_tenji_reading.h"

#include <string>
#include <utility>

#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/match.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "mecari/japanese_util.h"
#include "mecari/pron_converter/pron_aligner.h"
#include "mecari/pron_converter/pron_aligner_data.h"
#include "mecari/pron_converter/pron_exceptions.h"
#include "subako_nlp/unicode/utf8_decode.h"

namespace mecari {

absl::StatusOr<std::string> ConvertToTenjiReading(absl::string_view reading,
                                                  absl::string_view pron) {
  std::string result;
  if (reading.empty()) {
    return std::string(pron);
  } else if (pron.empty()) {
    return std::string(reading);
  } else if (reading.size() != pron.size()) {
    return std::string(reading);
  }

  const absl::string_view original_reading = reading;

  japanese_util::VowelType prev_vowel_type = japanese_util::VowelType::kNone;
  while (!reading.empty()) {
    char32_t r, p;
    absl::string_view r_utf8, p_utf8;
    ABSL_RETURN_IF_ERROR(
        subako_nlp::ConsumeFirstUtf8CodePoint(&reading, &r_utf8, &r));
    ABSL_RETURN_IF_ERROR(
        subako_nlp::ConsumeFirstUtf8CodePoint(&pron, &p_utf8, &p));
    if (pron.size() != reading.size()) {
      result.clear();
      return std::string(original_reading);
    }

    // Only certain types of long vowels are represented as "ー" in Tenji.
    // Particles は and へ (but not を) are represented as prons in Tenji.
    if ((r == U'う' && p == U'ー' &&
         (prev_vowel_type == japanese_util::VowelType::kO ||
          prev_vowel_type == japanese_util::VowelType::kU)) ||
        (r == U'は' && p == U'わ') || (r == U'へ' && p == U'え')) {
      absl::StrAppend(&result, p_utf8);
    } else {
      absl::StrAppend(&result, r_utf8);
    }
    prev_vowel_type = japanese_util::GetHiraganaVowelType(r);
  }
  return result;
}

bool HasArchaicWiWe(absl::string_view surface) {
  return absl::StrContains(surface, "ゐ") || absl::StrContains(surface, "ゑ") ||
         absl::StrContains(surface, "ヰ") || absl::StrContains(surface, "ヱ");
}

void PreserveArchaicWiWe(
    const japanese_pron_aligner::PronAlignerData& pron_aligner_data,
    absl::string_view surface, std::string& pron) {
  if (!HasArchaicWiWe(surface)) {
    return;
  }
  japanese_pron_aligner::PronAlignment alignment =
      japanese_pron_aligner::GetPronAlignment(surface, pron, pron_aligner_data);
  japanese_pron_converter::RewriteAlignmentWithExceptions(
      &alignment, /*keep_as_is=*/nullptr,
      japanese_pron_converter::PronExceptionMode::kForTenji);
  std::string result;
  for (const auto& [part_surface, part_pron] : alignment) {
    if ((part_surface == "ゐ" || part_surface == "ヰ") && part_pron == "い") {
      absl::StrAppend(&result, "ゐ");
    } else if (((part_surface == "ゑ" || part_surface == "ヱ") &&
                part_pron == "え")) {
      absl::StrAppend(&result, "ゑ");
    } else {
      absl::StrAppend(&result, part_pron);
    }
  }
  pron = std::move(result);
}

}  // namespace mecari
