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

#ifndef MECARI_PITCH_ACCENT_JAPANESE_ACCENT_FEATURE_EXTRACTOR_H_
#define MECARI_PITCH_ACCENT_JAPANESE_ACCENT_FEATURE_EXTRACTOR_H_

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "absl/container/inlined_vector.h"
#include "absl/log/log.h"
#include "absl/status/status.h"
#include "absl/strings/match.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "mecari/base_japanese_node.h"
#include "mecari/counter_suffix/suffix_word_verbalizer.h"
#include "mecari/japanese_lattice_mecari.h"
#include "mecari/japanese_node_mecari.h"
#include "mecari/pitch_accent/japanese_accent_feature_extractor.lite.fbs.h"
#include "mecari/pitch_accent/japanese_accent_feature_extractor_config.lite.fbs.h"
#include "mecari/pitch_accent/japanese_accent_state.h"
#include "mecari/pitch_accent/japanese_allowed_accent_labels.h"
#include "mecari/special_prons.h"
#include "mecari/subnodes_iterator.h"
#include "subako_nlp/structured_perceptron/feature_indexer.h"

namespace mecari {

class JapaneseAccentFeatureExtractor {
 public:
  static constexpr uint32_t kLatestVersion = 2;

  JapaneseAccentFeatureExtractor();

  JapaneseAccentFeatureExtractor(
      JapaneseAccentFeatureExtractor&& other) noexcept;

  explicit JapaneseAccentFeatureExtractor(
      const JapaneseAccentFeatureExtractorData* data,
      const counter_suffix::SuffixWordVerbalizer* suffix_word_verbalizer);
  explicit JapaneseAccentFeatureExtractor(
      const subako_nlp::BaseFeatureIndexer* feature_indexer,
      const JapaneseAccentFeatureExtractorConfig* config,
      const counter_suffix::SuffixWordVerbalizer* suffix_word_verbalizer);
  virtual ~JapaneseAccentFeatureExtractor();

  virtual absl::Status PopulateAccentLabelFeatures(
      JapaneseLatticeMecari* lattice,
      const std::vector<JapaneseNodeMecari*>& nodes) const;

  const subako_nlp::BaseFeatureIndexer* indexer() const {
    return feature_indexer_;
  }

  using EdgeFeatures = absl::InlinedVector<std::string, 8>;

  static void ExtractEdgeFeatures(const BaseJapaneseSubNode& from_subnode,
                                  JapaneseAccentState from_state,
                                  const BaseJapaneseSubNode& to_subnode,
                                  JapaneseAccentState to_state,
                                  EdgeFeatures& edge_features);

  template <typename NodeT>
  static void ExtractEdgeFeatures(const SubNodesIterator<NodeT* const>& from_it,
                                  JapaneseAccentState from_state,
                                  const SubNodesIterator<NodeT* const>& to_it,
                                  JapaneseAccentState to_state,
                                  EdgeFeatures& edge_features) {
    ExtractEdgeFeatures(*from_it, from_state, *to_it, to_state, edge_features);
  }

  // Computes the total linear model score for an edge transition without
  // allocating intermediate feature strings.
  float ScoreEdge(const BaseJapaneseSubNode& from_subnode,
                  size_t from_mora_count, JapaneseAccentState from_state,
                  const BaseJapaneseSubNode& to_subnode, size_t to_mora_count,
                  JapaneseAccentState to_state) const;

  const JapaneseAccentFeatureExtractorConfig* config() const { return config_; }

  virtual absl::Status status() const {
    if (!status_.ok()) return status_;
    if (feature_indexer_ == nullptr) {
      return absl::InvalidArgumentError(
          "JapaneseAccentFeatureExtractor is missing feature_indexer.");
    }
    if (config_ == nullptr) {
      return absl::InvalidArgumentError(
          "JapaneseAccentFeatureExtractor is missing config.");
    }
    return feature_indexer_->status();
  }

  // Validates the accent feature extractor status and runs full linear
  // validation on the underlying feature indexer unless already validated
  // during construction (`version >= kLatestVersion`).
  absl::Status Validate() const;

  void set_feature_indexer(const subako_nlp::BaseFeatureIndexer* indexer);

  bool collect_only() const { return collect_only_; }
  void set_collect_only(bool collect_only) { collect_only_ = collect_only; }

  // NOTE: Private, exposed for `JapaneseAnalyzerWithLinearAccentScorerForTrain`
  // only.
  //
  // Allocates `2 * (num_moras + 1)` feature vectors for the subnode.
  //
  // There are `num_moras + 1` possible pitch accent positions in Tokyo
  // Japanese, where position `0` indicates no pitch rise.
  //
  // For each pitch accent position, there are 2 feature vectors,
  // indicating `phrase_start` true and false respectively.
  static absl::Status InitFeatureVectors(
      absl::Span<const absl::string_view> moras,
      JapaneseAccentPhraseBeginRule begin_rule, JapaneseLatticeMecari* lattice,
      JapaneseNodeMecari::value_type* subnode);

 private:
  struct EdgeWeightCache;

  std::unique_ptr<EdgeWeightCache> BuildEdgeWeightCache() const;
  float ScoreFeature(absl::string_view key) const;

  absl::Status PopulateNodeAccentLabelFeatures(
      JapaneseLatticeMecari* lattice,
      const std::vector<JapaneseNodeMecari*>& nodes, std::size_t index,
      std::size_t question_node_index,
      JapaneseAccentPhraseBeginRuleIterator* begin_rule_iterator,
      std::string* key_buf) const;

  std::unique_ptr<subako_nlp::FeatureIndexer> owned_feature_indexer_;
  const subako_nlp::BaseFeatureIndexer* feature_indexer_ = nullptr;
  const JapaneseAccentFeatureExtractorConfig* config_ = nullptr;
  const counter_suffix::SuffixWordVerbalizer* suffix_word_verbalizer_ = nullptr;
  std::unique_ptr<EdgeWeightCache> edge_weight_cache_;
  absl::Status status_;
  bool collect_only_ = false;
  bool keys_validated_ = false;
};

// Visible for testing.
namespace internal {

inline absl::string_view PronValue(
    const JapaneseNodeMecari::value_type& subnode) {
  return absl::StartsWith(subnode.pron(), kAnySil) ? kAnySil : subnode.pron();
}

template <std::size_t N, typename Fn, typename RangeType>
std::array<absl::string_view, N> GetSubNodesRangeValues(const RangeType& range,
                                                        Fn&& fn) {
  std::array<absl::string_view, N> result;
  std::size_t count = 0;
  for (auto it = range.begin(); it != range.end(); ++it) {
    const auto& node = it.node();
    const auto& subnode = *it;
    result[count++] = fn(node, subnode);
    if (count == N) break;
  }
  while (count != N) result[count++] = kAnySil;
  return result;
}

template <std::size_t N, typename RangeType>
std::array<absl::string_view, N> GetSubNodesRangePronValues(
    const RangeType& range) {
  return GetSubNodesRangeValues<N>(
      range,
      [](const auto& node, const auto& subnode) { return PronValue(subnode); });
}

template <std::size_t N, typename RangeType>
std::array<absl::string_view, N> GetSubNodesRangeSpellingValues(
    const RangeType& range) {
  return GetSubNodesRangeValues<N>(
      range, [](const auto& node, const auto& subnode) {
        return GetJapaneseSubNodeSpellingOrPron(node, subnode);
      });
}

}  // namespace internal

template <std::size_t N>
std::array<absl::string_view, N> GetLeftSurfaces(
    const std::vector<JapaneseNodeMecari*>& nodes, std::size_t node_index) {
  std::array<absl::string_view, N> result;
  const std::size_t len = std::min(node_index, N);
  for (std::size_t i = 0; i < len; ++i)
    result[i] = nodes[node_index - i - 1]->surface();
  for (std::size_t i = len; i < N; ++i) result[i] = "";
  return result;
}

template <std::size_t N>
std::array<absl::string_view, N> GetRightSurfaces(
    const std::vector<JapaneseNodeMecari*>& nodes, std::size_t node_index) {
  std::array<absl::string_view, N> result;
  const std::size_t len = std::min(nodes.size() - node_index - 1, N);
  for (std::size_t i = 0; i < len; ++i)
    result[i] = nodes[node_index + i + 1]->surface();
  for (std::size_t i = len; i < N; ++i) result[i] = "";
  return result;
}

template <std::size_t N>
std::array<absl::string_view, N> GetLeftProns(
    const std::vector<JapaneseNodeMecari*>& nodes, std::size_t node_index,
    std::size_t subnode_index) {
  return internal::GetSubNodesRangePronValues<N>(MakeReverseSubNodesRange(
      absl::MakeSpan(nodes).subspan(0, node_index + 1), 0, subnode_index));
}

template <std::size_t N>
std::array<absl::string_view, N> GetRightProns(
    const std::vector<JapaneseNodeMecari*>& nodes, std::size_t node_index,
    std::size_t subnode_index) {
  NextSubNode(absl::MakeSpan(nodes), &node_index, &subnode_index);
  return internal::GetSubNodesRangePronValues<N>(MakeSubNodesRange(
      absl::MakeSpan(nodes).subspan(node_index), subnode_index));
}

template <std::size_t N>
std::array<absl::string_view, N> GetLeftSubnodeSpellings(
    const std::vector<JapaneseNodeMecari*>& nodes, std::size_t node_index,
    std::size_t subnode_index) {
  return internal::GetSubNodesRangeSpellingValues<N>(MakeReverseSubNodesRange(
      absl::MakeSpan(nodes).subspan(0, node_index + 1), 0, subnode_index));
}

template <std::size_t N>
std::array<absl::string_view, N> GetRightSubnodeSpellings(
    const std::vector<JapaneseNodeMecari*>& nodes, std::size_t node_index,
    std::size_t subnode_index) {
  NextSubNode(absl::MakeSpan(nodes), &node_index, &subnode_index);
  return internal::GetSubNodesRangeSpellingValues<N>(MakeSubNodesRange(
      absl::MakeSpan(nodes).subspan(node_index), subnode_index));
}

}  // namespace mecari

#endif  // MECARI_PITCH_ACCENT_JAPANESE_ACCENT_FEATURE_EXTRACTOR_H_
