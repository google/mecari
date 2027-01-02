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

#ifndef MECARI_PRON_CONVERTER_PRON_ALIGNER_H_
#define MECARI_PRON_CONVERTER_PRON_ALIGNER_H_

#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

#include "absl/strings/string_view.h"
#include "flatbuffers/flatbuffers.h"
#include "gloop/util/status/status.h"
#include "mecari/pron_converter/pron_aligner_data.h"

namespace mecari::japanese_pron_aligner {

using PronAlignment =
    std::vector<std::pair<absl::string_view, absl::string_view>>;

static const uint32_t kUnalignedCost = std::numeric_limits<uint32_t>::max();

static const uint32_t kRobustAlignmentCostBase =
    std::numeric_limits<uint16_t>::max();

// Computes character-by-mora pron(pron) to surface alignment.
//
// This module accepts both pron and reading.
// Example:
// {東,とう},{京,きょう} = GetPronAlignment("東京", "とうきょう")
// {東,とう},{京,きょー} = GetPronAlignment("東京", "とうきょー")
//
// When `pron_aligner_data` includes unwritten-の boundary costs (keys `""/"の"`
// and `""/""`), an unwritten genitive の between adjacent kanji is folded onto
// the left kanji so every returned span keeps a non-empty surface and the
// following kanji does not elongate `のう`/`のお` to `のー`:
// {山,やまの},{内,うち} = GetPronAlignment("山内", "やまのうち")
//
// Contiguous kanji + `々` pairs whose combined reading splits evenly into
// identical or rendaku-voiced halves are re-split evenly:
// {猩,しょう},{々,じょう} = GetPronAlignment("猩々", "しょうじょう")
//
// We can identify the invalid pron assignment by finding the sub
// character whose pron starts with ー
// Example:
// {武,たけ},{井,ー} = GetPronAlignment("武井", "たけー")
// "井" should be pronounced as "い" in this case.
PronAlignment GetPronAlignment(absl::string_view surface,
                               absl::string_view pron,
                               const PronAlignerData& pron_aligner_data,
                               std::uint32_t* cost = nullptr);

// If the pronunciation of a kanji character is unknown, but can be predicted
// from the alignments of surrounding characters, we will use the predicted
// alignment. Note that the robust mode uses more heap memory and is slightly
// slower because it generates unknown alignments.
//
// Example:
// Only {千,ち} and {の,の} are known
// {千,ち},{温,はる},{の,の} = GetRobustPronAlignment("千温の", "ちはるの")
// {温,はる} can be predicted from the surrounding alignments.
//
// Note that predicted alignments are not allowed to be continuous.
PronAlignment GetRobustPronAlignment(absl::string_view surface,
                                     absl::string_view pron,
                                     const PronAlignerData& pron_aligner_data,
                                     std::uint32_t* cost = nullptr);

inline std::uint32_t GetPronAlignmentCost(
    absl::string_view surface, absl::string_view pron,
    const PronAlignerData& pron_aligner_data) {
  std::uint32_t cost = 0;
  GetPronAlignment(surface, pron, pron_aligner_data, &cost);
  return cost;
}

// Advanced API (class) to get more detailed information.
class PronAligner {
 public:
  PronAligner(const PronAlignerData& pron_aligner_data,
              absl::string_view surface, absl::string_view pron,
              bool allow_robust_alignment = false);
  ~PronAligner();

  int size() const { return alignment_.size(); }

  absl::string_view surface(int i) const { return alignment_[i].first; }
  absl::string_view pron(int i) const { return alignment_[i].second; }

  const PronAlignment& alignment() const { return alignment_; }

  std::uint32_t cost() const { return cost_; }

  // Given a character-wise span [begin, end), returns the sub-pron
  // corresponding to the span. Returns an empty string if no alignment is
  // found. Note that the span (begin/end) is not the index for `alignment`, but
  // the Unicode character index with respect to the input `surface`.
  //
  // Example:
  // alignment: [東|とう][京|きょう][大|だい][学|がく]
  //  slice_pron(0, 1) = とう
  //  slice_pron(0, 2) = とうきょう
  //  slice_pron(1, 4) = きょうだいがく

  // alignment: [東京|とうょう][大|だい][学|がく]
  //  slice_pron(0, 1) = "" (no aligment for "東")
  //  slice_pron(0, 2) = とうきょう
  //  slice_pron(1, 4) = きょうだいがく
  absl::string_view slice_pron(int begin, int end) const;

  // Returns internal cost that `surface` is pronounced as `pron`.
  // smaller is better.
  bool GetCost(absl::string_view surface, absl::string_view pron,
               std::uint32_t* cost) const;

 private:
  void MakeUnaligned(absl::string_view surface, absl::string_view pron);
  void MakeSurface2Alignment();

  const PronAlignerData& pron_aligner_data_;
  PronAlignment alignment_;
  std::vector<int> surface2aligment_;
  std::uint32_t cost_ = kUnalignedCost;
};

// Returns internal cost that `surface` is pronounced as `pron`.
// smaller is better.
bool GetAlignmentCost(const PronAlignerData& pron_aligner_data,
                      absl::string_view surface, absl::string_view pron,
                      std::uint32_t* cost);

}  // namespace mecari::japanese_pron_aligner

#endif  // MECARI_PRON_CONVERTER_PRON_ALIGNER_H_
