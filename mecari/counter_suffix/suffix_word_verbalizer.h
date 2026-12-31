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

#ifndef MECARI_COUNTER_SUFFIX_SUFFIX_WORD_VERBALIZER_H_
#define MECARI_COUNTER_SUFFIX_SUFFIX_WORD_VERBALIZER_H_

#include <cstddef>
#include <optional>
#include <string>

#include "absl/container/flat_hash_map.h"
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "flatbuffers/buffer.h"
#include "flatbuffers/flatbuffers.h"
#include "flatbuffers/vector.h"
#include "gloop/util/status/status.h"
#include "mecari/counter_suffix/suffix_word_map.lite.fbs.h"
#include "mecari/counter_suffix/suffix_word_verbalizer.lite.fbs.h"
#include "mecari/counter_suffix/suffix_word_verbalizer_rules.h"
#include "mecari/counter_suffix/suffix_word_verbalizer_rules.lite.fbs.h"

// Background of this module:
// Pronunciations of Japanese numbers and counter suffixes change depending
// on the combinations of numbers and counter suffix.
// Example: 8本 (はち ほん => はっ ぽん)
//
// This module implements the logic introduced in the following site:
// http://www.bl.mmtr.or.jp/~idu230/his/kyouzai/kabetu/josusi.htm
//
// === Basic Algorithm to obtain pronunciation-changes of numbers and suffix ===
//
// Input: number, number_reading_last_word, suffix, suffix_reading, and
// suffix_feature
//  `number`: raw number string e.g., "8"
//  `suffix`: raw suffix string e.g., "本"
//  `number_reading_last_word`: default reading of "8", e.g., "はち".
//  `suffix_reading`: default reading of "本", e.g., "ほん"
//
// Output: new_number_reading_last_word, new_suffix_reading.
//
// Step 1: Get a suffix category from the tuple.
//         [suffix, suffix_reading]
//         This step corresponds to specifying the row of the table in
//         http://www.bl.mmtr.or.jp/~idu230/his/kyouzai/kabetu/josusi.htm
//
// suffix_category = GetSuffixCategory(suffix, suffix_reading);
//
// Currently, GetSuffixCategory is implemented in a simple decision list.
//
// We assume that suffixes having the same `suffix_category` behave in
// the same manner and have the same rewrite pattern.
//
// Step 2: Obtain a rule for `suffix_category` from a predefined table.
//
//   rule = number_rewrite_rules[suffix_category].
//
// Step 3: Rewrite number reading and suffix reading. A rule have a list of
//         tuple.  [number_reading_pattern, number_output, suffix_output].
// e.g.,
//    rule = [ [ "いち$", "いっ", "UNVOICED" ]
//             [ "さん$, "さん", "VOICED" ]
//             [ "よん$, "よっ", "VOICED" ]
//             [ "(じゅう|じゅー)$, "じゅっ", "*" ],
//
// A number reading which matches `number_reading_pattern` is rewritten into
// `number_output`. suffix_output is either "UNVOICED", "VOICED",
// "*" or any literal.
//
// *: Keep the original sound (は => は).
// VOICED: Change the first character to VOICED_SOUND. (は => ば).
// UNVOICED: Change the first character to UNVOICED_SOUND. (は => ぱ).
// てすと: Change the suffix reading to "てすと"

namespace mecari {
namespace counter_suffix {

class SuffixWordVerbalizer {
 public:
  // The given `data` must outlive this object.
  explicit SuffixWordVerbalizer(const SuffixWordVerbalizerData* data) {
    status_ = Init(data);
  }
  SuffixWordVerbalizer(SuffixWordVerbalizer&&) noexcept = default;

  absl::Status status() const { return status_; }

  // Returns the validation status computed during construction.
  absl::Status Validate() const;

  // Verbalize number and suffix sequence:
  //
  // Input:
  //  `number`: raw number string e.g., "8"
  //  `suffix`: raw suffix string e.g., "本"
  //  `number_reading_last_word`: reading of the last number word,
  //     e.g. for "18" this should be "はち";
  //  `suffix_reading`: default reading of "本", e.g. "ほん"
  //  `code_point_before`: The code point before the number.
  //
  // Output:
  //  `output_number_reading_last_word`: modified reading of "8". e.g., "はっ"
  //  `output_suffix_reading`: modified reading of "本". e.g., "ぽん"
  //
  // Returns `true` if readings of the number or the suffix have been modified.
  absl::StatusOr<bool> Verbalize(absl::string_view number,
                                 absl::string_view suffix,
                                 absl::string_view number_reading_last_word,
                                 absl::string_view suffix_reading,
                                 std::size_t num_decimal_fraction_digits,
                                 absl::string_view code_point_before,
                                 std::string* out_number_reading_last_word,
                                 std::string* out_suffix_reading,
                                 std::string* diagnostics = nullptr) const;

  // Same as above but modifies `number_reading_last_word` and `suffix_reading`
  // in-place.
  absl::StatusOr<bool> Verbalize(absl::string_view number,
                                 absl::string_view suffix,
                                 std::string* number_reading_last_word,
                                 std::string* suffix_reading,
                                 std::size_t num_decimal_fraction_digits,
                                 absl::string_view code_point_before,
                                 std::string* diagnostics = nullptr) const;

  bool IsCounterSuffix(absl::string_view suffix,
                       absl::string_view suffix_reading) const;

  // Gets the type of the counter suffix as a string.
  // For exception-type counter suffixes, returns the suffix itself.
  // For counter suffixes with a defined UniDic category, returns that category.
  // Otherwise, returns the general category.
  absl::StatusOr<std::optional<absl::string_view>> GetCounterSuffixType(
      absl::string_view suffix, absl::string_view suffix_reading) const;

 private:
  absl::Status Init(const SuffixWordVerbalizerData* data);
  absl::Status ValidateTables() const;

  const flatbuffers::Vector<flatbuffers::Offset<SuffixWordMapEntry>>*
      suffix_word_map_ = nullptr;

  const flatbuffers::Vector<flatbuffers::Offset<ExceptionRuleMapping>>*
      exception_rules_map_ = nullptr;
  const flatbuffers::Vector<flatbuffers::Offset<ExceptionRuleValue>>*
      exception_rules_values_ = nullptr;

  const flatbuffers::Vector<flatbuffers::Offset<UniDicCategoryRuleMapping>>*
      unidic_category_rule_map_ = nullptr;
  const flatbuffers::Vector<flatbuffers::Offset<UniDicCategoryRuleValue>>*
      unidic_category_rule_values_ = nullptr;

  const flatbuffers::Vector<flatbuffers::Offset<GeneralCategoryRule>>*
      general_category_rules_ = nullptr;
  absl::Status status_;
};

namespace internal {

// Exposed for testing.
void RewriteSuffixReading(absl::string_view reading, CounterSuffixChange change,
                          std::string* out);

}  // namespace internal

}  // namespace counter_suffix
}  // namespace mecari

#endif  // MECARI_COUNTER_SUFFIX_SUFFIX_WORD_VERBALIZER_H_
