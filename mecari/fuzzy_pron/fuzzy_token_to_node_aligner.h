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

#ifndef MECARI_FUZZY_PRON_FUZZY_TOKEN_TO_NODE_ALIGNER_H_
#define MECARI_FUZZY_PRON_FUZZY_TOKEN_TO_NODE_ALIGNER_H_

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "absl/log/check.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "mecari/corpus.pb.h"
#include "mecari/japanese_moras.h"
#include "mecari/pitch_accent/accent_label.h"
#include "mecari/pitch_accent/japanese_accent_label.h"
#include "subako_nlp/mallocator/mallocator.h"

namespace mecari {

using MoraAlignment =
    std::vector<std::pair<std::vector<std::string>, std::vector<std::string>>>;

namespace fuzzy_token_to_node_aligner_internal {

constexpr auto kNoAccentType =
    static_cast<decltype(JapaneseAccentLabel{}.type)>(-1);

std::vector<std::string> GetTokenMoras(const Token& token, int token_part_index,
                                       int token_pron_begin, std::size_t len);

// Aligns two sequences of moras based on their fuzzy pron alignment.
// Assumes that fuzzy pron equivalence classes mora count differs by at most 1.
MoraAlignment GetMoraAlignment(
    absl::Span<const std::string> first_moras,
    absl::Span<const std::string> second_moras,
    absl::Span<const std::pair<std::size_t, std::size_t>>
        fuzzy_match_alignment);

template <typename NodeT>
MoraAlignment GetTokenNodeMoraAlignment(
    const Token& token, const NodeT& node,
    absl::Span<const std::pair<std::size_t, std::size_t>> fuzzy_match_alignment,
    int token_part_index, int token_pron_begin) {
  const std::vector<std::string> token_moras =
      GetTokenMoras(token, token_part_index, token_pron_begin,
                    fuzzy_match_alignment.back().first);
  std::vector<std::string> node_moras;
  for (const auto& subnode : node.subnodes)
    AppendAsMoras(subnode.pron(), /*keep_all_chars=*/true, &node_moras);
  return GetMoraAlignment(token_moras, node_moras, fuzzy_match_alignment);
}

template <typename NodeT>
bool Match(const Token& token, int token_part_index, int token_pron_begin,
           const NodeT& node, const MoraAlignment& mora_alignment,
           std::vector<JapaneseAccentLabel>* results) {
  const auto token_part = [&]() -> const Token::PronPart& {
    return token.pron_parts(token_part_index);
  };
  int cur_token_part_accent_type =
      token_part().accent().type() -
      LengthInMora(
          absl::string_view(token_part().pron()).substr(0, token_pron_begin));

  std::size_t subnode_index = 0;
  std::size_t subnode_pron_pos = 0;
  std::size_t subnode_mora_pos = 0;
  bool subnode_has_accent = false;
  bool subnode_phrase_start = false;
  for (const auto& alignment_pair : mora_alignment) {
    const bool part_has_accent = token_part().has_accent();
    if (subnode_pron_pos == 0) {
      subnode_has_accent = part_has_accent;
      subnode_phrase_start = false;
    } else if (subnode_has_accent != part_has_accent) {
      // A subnode has only one pitch label. Mixing coverage would either
      // erase a label or extend it to an unlabeled span.
      return false;
    }
    if (token_pron_begin == 0 && part_has_accent &&
        token_part().accent().begin_group()) {
      // Subnode crosses accent phrase start. Abort.
      if (subnode_pron_pos != 0) {
        return false;
      }
      subnode_phrase_start = true;
      if (results != nullptr) (*results)[subnode_index].phrase_start = true;
    }

    // Advance token moras.
    bool accent_matched = false;
    bool prev_accent_matched = false;
    const auto& input_moras = alignment_pair.first;
    for (std::size_t i = 0; i < input_moras.size(); ++i) {
      const auto& mora = input_moras[i];
      --cur_token_part_accent_type;
      if (accent_matched && prev_accent_matched && mora == "ー") {
        // Transferring elongated accent
        // Example: ま!ー → まぁ!
        prev_accent_matched = false;
      } else {
        if (accent_matched) {
          // Accent matched on a previous mora. Abort.
          // Example: Can't align ぐ!あ with ぐぁ because ぐぁ is a single mora.
          return false;
        }
        accent_matched = (cur_token_part_accent_type == 0);
        prev_accent_matched = accent_matched;
      }
      token_pron_begin += mora.size();
      while (token_pron_begin >= token_part().pron().size()) {
        token_pron_begin -= token_part().pron().size();
        ++token_part_index;
        if (token_part_index == token.pron_parts_size()) {
          cur_token_part_accent_type = 0;
          break;
        }
        // A part boundary can fall inside one mora (き + ゃ) or between
        // contracted moras (ぐ + あ → ぐぁ). Neither is an output boundary.
        // An exact end-of-pair boundary is checked at the next pair instead.
        const bool inside_pair =
            token_pron_begin != 0 || i + 1 < input_moras.size();
        if (inside_pair && (token_part().has_accent() != subnode_has_accent ||
                            token_part().accent().begin_group())) {
          return false;
        }
        cur_token_part_accent_type = token_part().accent().type() -
                                     (mora.size() == token_pron_begin ? 1 : 0);
      }
    }

    // Advance the subnode moras.
    for (const auto& mora : alignment_pair.second) {
      subnode_pron_pos += mora.size();
      ++subnode_mora_pos;
      if (subnode_pron_pos == node.subnodes[subnode_index].pron().size()) {
        subnode_pron_pos = 0;
        if (accent_matched) {
          if (!IsValidEncodedAccentLabel(subnode_phrase_start,
                                         subnode_mora_pos)) {
            return false;
          }
          if (results != nullptr)
            (*results)[subnode_index].type = subnode_mora_pos;
          accent_matched = false;
        } else if (results != nullptr && part_has_accent &&
                   (*results)[subnode_index].type == kNoAccentType) {
          (*results)[subnode_index].type = 0;
        }
        subnode_mora_pos = 0;
        subnode_phrase_start = false;
        ++subnode_index;
      } else if (subnode_pron_pos >
                 node.subnodes[subnode_index].pron().size()) {
        // Subnode does not end at a mora boundary. Abort.
        return false;
      }
    }

    if (accent_matched) {
      if (!IsValidEncodedAccentLabel(subnode_phrase_start, subnode_mora_pos)) {
        return false;
      }
      if (results != nullptr) {
        (*results)[subnode_index].type = subnode_mora_pos;
      }
    }
  }

  return true;
}

}  // namespace fuzzy_token_to_node_aligner_internal

// Given a token, a node, and a fuzzy pron match alignment, matches and
// populates oracle pitch accents on the node from the accents specified on the
// token.
//
// The Node's pron must be a fuzzy prefix of the token's pron from a given
// position.
//
// Phrase starts and transitions between pitch-labeled and unlabeled moras
// must coincide with subnode boundaries.
// Accents are propagated correctly by converting the mora index on the token's
// pron to the subnode mora index using mora alignments derived from the fuzzy
// match alignments.
//
// Examples (token pron + node pron => result):
//
//  けゔぃん^2 + けびん => ^けび!ん
//  ぐぁば^1 + ぐあば => ^ぐあ!ば - accent mora changed from 1 to 2
//  い^0 ち^0 + いち => no alignment, cannot set phrase_start
//  ぐあば^1 + ぐぁば =>
//    no alignment, invalid accent position because ぐぁ is a single mora.
class FuzzyTokenToNodeAligner {
 public:
  // The given token must outlive this object.
  template <typename AllocatorT>
  explicit FuzzyTokenToNodeAligner(AllocatorT* allocator, const Token& token)
      : token_(token) {
    if constexpr (std::is_base_of_v<::subako_nlp::MAllocatorOf<AccentLabel>,
                                    AllocatorT>) {
      allocator_ = allocator;
    } else {
      allocator_ = nullptr;
    }
  }

  // Returns true if the accent satisfies pron boundaries and mora alignment.
  template <typename NodeT>
  bool CanPopulateMatchedAccent(
      int token_part_index, int token_pron_begin,
      absl::Span<const std::pair<std::size_t, std::size_t>> matched_alignments,
      const NodeT* node) const {
    DCHECK(!matched_alignments.empty());
    const auto mora_alignment =
        fuzzy_token_to_node_aligner_internal::GetTokenNodeMoraAlignment(
            token_, *node, matched_alignments, token_part_index,
            token_pron_begin);
    return fuzzy_token_to_node_aligner_internal::Match(
        token_, token_part_index, token_pron_begin, *node, mora_alignment,
        /*results=*/nullptr);
  }

  // Populates node's accents taking into account pitch accent
  // start boundaries and returning the resulting node accent position.
  //
  // Returns false the Node cannot be aligned to the Token's accent positions.
  template <typename NodeT>
  bool PopulateMatchedAccent(
      int token_part_index, int token_pron_begin,
      absl::Span<const std::pair<std::size_t, std::size_t>> matched_alignments,
      NodeT* node) const {
    DCHECK(!matched_alignments.empty());

    std::vector<JapaneseAccentLabel> node_accents(
        node->subnodes.size(),
        {false, fuzzy_token_to_node_aligner_internal::kNoAccentType});
    const auto mora_alignment =
        fuzzy_token_to_node_aligner_internal::GetTokenNodeMoraAlignment(
            token_, *node, matched_alignments, token_part_index,
            token_pron_begin);
    if (!fuzzy_token_to_node_aligner_internal::Match(
            token_, token_part_index, token_pron_begin, *node, mora_alignment,
            &node_accents))
      return false;

    // Populate subnode accents.
    for (std::size_t i = 0; i < node_accents.size(); ++i) {
      const auto& accent = node_accents[i];
      if (accent.type == fuzzy_token_to_node_aligner_internal::kNoAccentType)
        continue;
      auto& subnode = node->subnodes[i];

      if constexpr (std::is_base_of_v<JapaneseSubNodeAccentLabelData,
                                      typename NodeT::value_type>) {
        if (subnode.accent_label == nullptr)
          subnode.accent_label = allocator_->New<AccentLabel>();
      }
      subnode.set_oracle_accent(accent.phrase_start, accent.type);
    }

    return true;
  }

 private:
  const Token& token_;                                  // unowned
  ::subako_nlp::MAllocatorOf<AccentLabel>* allocator_;  // unowned
};

}  // namespace mecari

#endif  // MECARI_FUZZY_PRON_FUZZY_TOKEN_TO_NODE_ALIGNER_H_
