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

#ifndef MECARI_MECAB_MOZC_JAPANESE_ANALYZER_MECAB_H_
#define MECARI_MECAB_MOZC_JAPANESE_ANALYZER_MECAB_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "mecari/base_japanese_analyzer.h"
#include "mecari/corpus.pb.h"
#include "mecari/mecab_mozc/japanese_analyzer_mecab_resources.h"
#include "mecari/mecab_mozc/japanese_lattice_mecab.h"
#include "mecari/mecab_mozc/transition_matrix.h"
#include "mecari/path_constraint.h"
#include "mecari/semiotic/japanese_semiotic_type.h"
#include "subako_nlp/text_lattice/viterbi_decoder.h"

namespace mecari {

template <typename LatticeT = JapaneseLatticeMecab>
class JapaneseAnalyzerMecab : public BaseJapaneseAnalyzer<LatticeT> {
 public:
  using typename BaseJapaneseAnalyzer<LatticeT>::lattice_type;
  using typename BaseJapaneseAnalyzer<LatticeT>::NodeT;

  explicit JapaneseAnalyzerMecab(
      OwnedJapaneseAnalyzerMecabResources owned_resources)
      : BaseJapaneseAnalyzer<LatticeT>(
            std::move(owned_resources.lattice_populator_resources)),
        owned_resources_(std::move(owned_resources)),
        decoder_(ScoringFunction(&owned_resources_.transition_matrix)) {}

  JapaneseAnalyzerMecab(JapaneseAnalyzerMecab&& other) noexcept
      : BaseJapaneseAnalyzer<LatticeT>(std::move(other)),
        owned_resources_(std::move(other.owned_resources_)),
        decoder_(ScoringFunction(&owned_resources_.transition_matrix)) {}

  ~JapaneseAnalyzerMecab() override = default;

  std::vector<NodeT*> FindBestPath(const LatticeT& lattice) const override {
    if (!lattice.annotation_mismatch_allowed() &&
        !lattice.sentence_path_constraint().empty()) {
      return ::mecari::DecodeWithPathConstraintSearch(
          lattice, ScoringFunction(&owned_resources_.transition_matrix));
    }
    return decoder_.Decode(lattice);
  }

  std::vector<std::vector<NodeT*>> NBest(
      const LatticeT& lattice, std::size_t nbest_size) const override {
    return decoder_.NBest(lattice, nbest_size);
  }

  // NB: Node bias score is currently populated in the BaseAnalyzer
  // when populating from dictionary.

  int GetScore(const NodeT& lnode, const NodeT& rnode) const {
    return GetScore(owned_resources_.transition_matrix, lnode, rnode);
  }

  // The score of transition from lnode to rnode, for debugging.
  int GetTransitionScore(const NodeT& lnode, const NodeT& rnode) const {
    return GetTransitionScore(owned_resources_.transition_matrix, lnode, rnode);
  }

  static auto ScoringFunction(const TransitionMatrix* transition_matrix)
      -> auto {
    return
        [transition_matrix](const NodeT& lnode, const NodeT& rnode) -> float {
          return GetScore(*transition_matrix, lnode, rnode);
        };
  }

 private:
  static int GetScore(const TransitionMatrix& transition_matrix,
                      const NodeT& lnode, const NodeT& rnode) {
    const auto semiotic_score = GetSemioticScore(lnode, rnode);
    if (semiotic_score.has_value()) return semiotic_score.value();
    return transition_matrix.GetScore(lnode, rnode);
  }

  static int GetTransitionScore(const TransitionMatrix& transition_matrix,
                                const NodeT& lnode, const NodeT& rnode) {
    const auto semiotic_score = GetSemioticScore(lnode, rnode);
    if (semiotic_score.has_value()) return semiotic_score.value();
    return transition_matrix.GetTransitionScore(lnode, rnode);
  }

  // Boost semiotic classes because Mozc/Mecab doesn't have scores for
  // them.
  static std::optional<std::int32_t> GetSemioticScore(const NodeT& lnode,
                                                      const NodeT& rnode) {
    if (rnode.has_attribute(NodeT::UNK_NODE) ||
        (rnode.semiotic_type == JapaneseSemioticType::INTEGER &&
         rnode.has_attribute(NodeT::COUNTER_SANDHI_NUM))) {
      const int sandhi_boost =
          rnode.has_attribute(NodeT::COUNTER_SANDHI_NUM) ? 1 : 0;
      constexpr int kBaseSemioticScore = -4300;
      constexpr int kBaseIntSemioticScore = 2650;
      constexpr int kUnkEdgeScore = -4399;

      // Semiotic score for classes that compete with N ints with separators.
      constexpr int kInt2SemioticScore =
          2 * (kBaseIntSemioticScore + kUnkEdgeScore) - kUnkEdgeScore + 10;
      constexpr int kInt3SemioticScore =
          3 * (kBaseIntSemioticScore + kUnkEdgeScore) - kUnkEdgeScore + 10;

      switch (rnode.semiotic_type) {
        case JapaneseSemioticType::INTEGER: {
          // Importantly, this score needs to be high enough so that kanji
          // numbers are kept together, e.g. 二十四 in 二十四年{にじゅーよねん}.
          //
          // Less importantly, for better readings (not used for
          // re-segmentation), it also needs to be:
          // 1. High enough to avoid choosing wrong dictionary entries.
          //    E.g. `10{てん}` in "10キロ".
          // 2. Low enough to allow dictionary entries to win when Mecab is
          //    is confident.
          int score = 2650 + rnode.score;
          return score + sandhi_boost;
        }
        case JapaneseSemioticType::DIGITS:
          return kBaseSemioticScore + sandhi_boost;
        case JapaneseSemioticType::DIGITS_EN:
          return kBaseSemioticScore + sandhi_boost;
        case JapaneseSemioticType::FRACTION:
          // Prefer fraction over "X divide Y".
          return kBaseSemioticScore + sandhi_boost;
        case JapaneseSemioticType::TIME_OF_DAY_12:
          return kBaseSemioticScore;
        case JapaneseSemioticType::TIME_OF_DAY_24:
          return kBaseSemioticScore - 1;
        case JapaneseSemioticType::MONEY:
          return kBaseSemioticScore;
        case JapaneseSemioticType::MONEY_AS_DECIMAL:
          return kBaseSemioticScore - 1;
        case JapaneseSemioticType::MONEY_WITH_COUNTRY:
          return kBaseSemioticScore - 2;
        case JapaneseSemioticType::MONEY_WITH_COUNTRY_AS_DECIMAL:
          return kBaseSemioticScore - 3;
        case JapaneseSemioticType::RATIO:
          return kInt2SemioticScore - 1;
        case JapaneseSemioticType::DATE_RYMD:
          return kBaseSemioticScore;
        case JapaneseSemioticType::DATE_YMD:
          return kInt3SemioticScore - 1;
        case JapaneseSemioticType::DATE_YM:
        case JapaneseSemioticType::DATE_MD:
          return kInt2SemioticScore - 2;
        case JapaneseSemioticType::DATE_DM:
        case JapaneseSemioticType::DATE_MY:
          return kInt2SemioticScore - 3;
        case JapaneseSemioticType::DATE_DMY:
        case JapaneseSemioticType::DATE_MDY:
          return kInt3SemioticScore - 3;
        default:
          break;
      }
    }
    return std::nullopt;
  }

  OwnedJapaneseAnalyzerMecabResources owned_resources_;
  ::subako_nlp::TextLatticeViterbiDecoder<LatticeT> decoder_;
};

}  // namespace mecari

#endif  // MECARI_MECAB_MOZC_JAPANESE_ANALYZER_MECAB_H_
