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

#ifndef MECARI_FOREIGN_SCRIPT_FOREIGN_TO_KANA_G2P_LATTICE_H_
#define MECARI_FOREIGN_SCRIPT_FOREIGN_TO_KANA_G2P_LATTICE_H_

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "absl/base/attributes.h"
#include "absl/log/check.h"
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/escaping.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/str_join.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "gloop/util/status/ret_check.h"
#include "subako_nlp/mallocator/mallocator.h"
#include "subako_nlp/structured_perceptron/feature.h"
#include "subako_nlp/structured_perceptron/feature_indexer.h"
#include "subako_nlp/text_lattice/text_lattice.h"
#include "subako_nlp/text_lattice/text_lattice_node.h"
#include "subako_nlp/text_lattice/viterbi_decoder.h"
#include "subako_nlp/text_lattice/viterbi_decoder_node_data.h"
#include "subako_nlp/unicode/unicode_string.h"

namespace mecari::foreign_to_kana {

// Returns true if the edge (left, right) is valid.
// Left is the Romaji label of the previous edge, right is the Romaji label of
// the current edge.
bool IsValidEdge(absl::string_view left, absl::string_view right);

// A node in the G2P lattice. Covers a code point span [begin, end) in the
// source text and carries a candidate Romaji label.
//
// Compatible with TextLatticeViterbiDecoder (inherits ViterbiDecoderNodeData).
struct G2PNode : public subako_nlp::TextLatticeViterbiDecoderNodeData<> {
  using TextLatticeViterbiDecoderNodeData<>::TextLatticeViterbiDecoderNodeData;

  // Dot-product score assigned by the feature indexer.
  float score = 0;

  uint32_t grapheme_trie_id = 0;

  // The Romaji candidate for this span, e.g. "wa", "-", "'".
  // Stored as std::string because the lifetime of the source string
  // (vocabulary flatbuffer) is separate from the lattice itself.
  char romaji_data[7];
  uint8_t romaji_len;

  // Sparse feature vector populated by G2PFeatureExtractor.
  subako_nlp::IndexedFloatFeatureVector* feature_vector = nullptr;

  subako_nlp::DebugFeatureVector* debug_feature_vector = nullptr;

  absl::string_view romaji() const {
    return absl::string_view(romaji_data, romaji_len);
  }

  absl::Status set_romaji(absl::string_view r) {
    RET_QCHECK_LE(r.size(), sizeof(romaji_data)) << "Romaji too long: " << r;
    std::memcpy(romaji_data, r.data(), r.size());
    romaji_len = static_cast<uint8_t>(r.size());
    return absl::OkStatus();
  }

  ABSL_ATTRIBUTE_REINITIALIZES
  void Clear() {
    subako_nlp::TextLatticeViterbiDecoderNodeData<>::Clear();
    romaji_len = 0;
    feature_vector = nullptr;
    debug_feature_vector = nullptr;
    score = 0;
  }

  std::string DebugString(const subako_nlp::UnicodeString& text) const {
    return absl::StrCat("[", begin(), ", ", end(), ") text=\"",
                        absl::Utf8SafeCEscape(text.utf8_slice(begin(), end())),
                        "\" romaji=\"", absl::Utf8SafeCEscape(romaji()),
                        "\" score=", score);
  }
};

inline float ScoreEdge(const G2PNode& rnode, float grapheme_edge_weight) {
  return rnode.score + grapheme_edge_weight;
}

// Edge scorer for the serving path: uses a pre-computed float array
// (materialized weights indexed by [l * num + r], square matrix).
// num_graphemes is the effective dimension (num_spellings + 1).
class DirectEdgeScorer {
 public:
  DirectEdgeScorer(absl::Span<const float> grapheme_edge_weights,
                   uint32_t num_graphemes)
      : grapheme_edge_weights_(grapheme_edge_weights),
        num_graphemes_(num_graphemes + 1) {}

  float operator()(const G2PNode& lnode, const G2PNode& rnode) const {
    return ScoreEdge(rnode, grapheme_edge_weights_[static_cast<std::size_t>(
                                                       lnode.grapheme_trie_id) *
                                                       num_graphemes_ +
                                                   rnode.grapheme_trie_id]);
  }

 private:
  absl::Span<const float> grapheme_edge_weights_;
  uint32_t num_graphemes_;
};

class EdgeScorer {
 public:
  // Upper bound on vocabulary grapheme count accepted when materializing the
  // dense `(num_graphemes + 1)^2` grapheme-edge weight matrix.
  static constexpr uint32_t kMaxGraphemes = 4096;

  EdgeScorer(absl::Span<const subako_nlp::IndexedFloatFeature::IndexType>
                 grapheme_edge_feature_ids,
             absl::Span<const float> weight_vector, uint32_t num_graphemes)
      : grapheme_edge_feature_ids_(grapheme_edge_feature_ids),
        weight_vector_(weight_vector),
        num_graphemes_(num_graphemes + 1) {}

  float operator()(const G2PNode& lnode, const G2PNode& rnode) const {
    const subako_nlp::IndexedFloatFeature::IndexType g_id =
        grapheme_edge_feature_ids_
            [static_cast<std::size_t>(lnode.grapheme_trie_id) * num_graphemes_ +
             rnode.grapheme_trie_id];
    const float g_w = g_id != subako_nlp::IndexedFloatFeature::kInvalidIndex
                          ? weight_vector_[g_id]
                          : 0.0f;
    return ScoreEdge(rnode, g_w);
  }

  static void PrecomputeGraphemeEdgeFeatureIds(
      const subako_nlp::BaseFeatureIndexer& indexer, uint32_t num_graphemes,
      std::vector<subako_nlp::IndexedFloatFeature::IndexType>&
          edge_feature_ids) {
    CHECK_LE(num_graphemes, kMaxGraphemes);
    const std::size_t num_graphemes_effective =
        static_cast<std::size_t>(num_graphemes) + 1;
    edge_feature_ids.resize(num_graphemes_effective * num_graphemes_effective);
    for (std::size_t g1 = 0; g1 < num_graphemes_effective; ++g1) {
      for (std::size_t g2 = 0; g2 < num_graphemes_effective; ++g2) {
        edge_feature_ids[g1 * num_graphemes_effective + g2] =
            GetGraphemeEdgeFeatureId(indexer, num_graphemes,
                                     static_cast<uint32_t>(g1),
                                     static_cast<uint32_t>(g2));
      }
    }
  }

  static absl::StatusOr<std::vector<float>> PrecomputeGraphemeEdgeWeights(
      const subako_nlp::FeatureIndexer& indexer, uint32_t num_graphemes) {
    if (num_graphemes > kMaxGraphemes) {
      return absl::InvalidArgumentError(
          absl::StrCat("ForeignToKana vocabulary has too many graphemes (",
                       num_graphemes, " > ", kMaxGraphemes, ")"));
    }
    const std::size_t num_graphemes_effective =
        static_cast<std::size_t>(num_graphemes) + 1;
    std::vector<float> edge_weights(num_graphemes_effective *
                                    num_graphemes_effective);
    for (std::size_t g1 = 0; g1 < num_graphemes_effective; ++g1) {
      for (std::size_t g2 = 0; g2 < num_graphemes_effective; ++g2) {
        const auto id = GetGraphemeEdgeFeatureId(indexer, num_graphemes,
                                                 static_cast<uint32_t>(g1),
                                                 static_cast<uint32_t>(g2));
        edge_weights[g1 * num_graphemes_effective + g2] =
            id != subako_nlp::IndexedFloatFeature::kInvalidIndex
                ? indexer.GetWeight(id)
                : 0.0f;
      }
    }
    return edge_weights;
  }

 private:
  static subako_nlp::IndexedFloatFeature::IndexType GetGraphemeEdgeFeatureId(
      const subako_nlp::BaseFeatureIndexer& indexer, uint32_t vocabulary_size,
      uint32_t l_grapheme_trie_id, uint32_t r_grapheme_trie_id) {
    uint32_t l_id = l_grapheme_trie_id + vocabulary_size;
    uint32_t r_id = r_grapheme_trie_id + vocabulary_size;
    uint64_t combined = (static_cast<uint64_t>(l_id) << 32) | r_id;
    absl::string_view s(reinterpret_cast<const char*>(&combined),
                        sizeof(combined));
    auto fp = subako_nlp::Fingerprint32(indexer.hash_fn(), s);
    return indexer.idFromFingerprint(fp);
  }

  absl::Span<const subako_nlp::IndexedFloatFeature::IndexType>
      grapheme_edge_feature_ids_;
  absl::Span<const float> weight_vector_;
  uint32_t num_graphemes_;
};

inline std::string GetRomajiFromPath(absl::Span<const G2PNode* const> path) {
  return absl::StrJoin(path, "", [](std::string* out, const G2PNode* node) {
    absl::StrAppend(out, node->romaji());
  });
}

// A prefix of the romaji suffix.
struct RomajiPrefix {
  // The data has to be large enough to hold both:
  // - The maximum size of a single romaji->kana mapping + 1.
  // - The maximum size of a single node's romaji + 1.
  //
  // The +1 is to allow for a gemination prefix.
  //
  // The maximum size of a single romaji->kana mapping is 3.
  // The maximum size of a single node's romaji is:
  //   - 4 for the automatic alignments (max_romaji_span=4)
  //   - 6 for the supervised alignments.
  //
  // Note that we store the string aligned to the end of the buffer.
  static constexpr size_t kBufSize = 7;
  char data[kBufSize];
  uint8_t len = 0;

  absl::string_view view() const { return {begin(), len}; }

  const char* begin() const { return data + std::size(data) - len; }
  char* begin() { return data + std::size(data) - len; }
  const char* end() const { return data + std::size(data); }

  // Prepends as much of s as possible to the prefix.
  // Removes the prepended part from s.
  void truncated_prepend(absl::string_view& s) {
    const std::size_t len_to_prepend = std::min(s.size(), kBufSize - len);
    std::memcpy(begin() - len_to_prepend,
                s.data() + (s.size() - len_to_prepend), len_to_prepend);
    len += len_to_prepend;
    s.remove_suffix(len_to_prepend);
  }

  bool is_closed_set_eligible() const { return true; }

  friend bool operator==(const RomajiPrefix& a, const RomajiPrefix& b) {
    return a.view() == b.view();
  }

  template <typename H>
  friend H AbslHashValue(H h, const RomajiPrefix& p) {
    return H::combine(std::move(h), p.view());
  }
};

// Accumulates romaji right-to-left and prunes paths that cannot produce valid
// romaji. Whenever the buffer is full, it strips the longest unambiguous
// suffix (one whose left boundary cannot be straddled by any romaji key) and
// validates it. Paths that accumulate a suffix that is not valid romaji, or
// whose buffer is completely ambiguous, are pruned.
template <typename NodeT>
std::optional<RomajiPrefix> G2PPathConstraintTransition(
    const NodeT* lnode,
    const ::subako_nlp::TextLatticeViterbiPathToEnd<NodeT, RomajiPrefix>&
        path_to_end) {
  return G2PPathConstraintTransitionImpl(
      lnode->romaji(), lnode->begin() == 0,
      RomajiPrefix((*path_to_end.begin()).state));
}

std::optional<RomajiPrefix> G2PPathConstraintTransitionImpl(
    absl::string_view node_romaji, bool is_start_of_text,
    RomajiPrefix&& prefix);

// The conversion is fully validated in G2PPathConstraintTransition,
// so any path that reaches here is valid.
inline bool G2PPathConstraintSatisfied(const RomajiPrefix& state) {
  return true;
}

template <typename NodeT>
using G2PAllocator = ::subako_nlp::MAllocator<
    ::subako_nlp::mallocator::AllocT<NodeT, 512>,
    ::subako_nlp::mallocator::AllocT<char, 128>,
    ::subako_nlp::mallocator::AllocT<subako_nlp::IndexedFloatFeatureVector,
                                     1024>,
    ::subako_nlp::mallocator::AllocT<subako_nlp::DebugFeatureVector, 1024>>;

// Base G2P lattice with common constraints.
template <typename Derived, typename NodeT>
class BaseG2PLattice : public subako_nlp::TextLatticeWithCustomEdgeConstraint<
                           Derived, NodeT, G2PAllocator<NodeT>> {
  using Base =
      subako_nlp::TextLatticeWithCustomEdgeConstraint<Derived, NodeT,
                                                      G2PAllocator<NodeT>>;

 public:
  using typename Base::allocator_type;
  using typename Base::TextLatticeWithCustomEdgeConstraint;
  using typename Base::value_type;

 public:
  bool has_edge(const NodeT* lnode, const NodeT* rnode) const {
    return IsValidEdge(lnode->romaji(), rnode->romaji());
  }

  void AllocateFeatureVectors(bool debug = false) {
    auto& allocator = *this->mutable_allocator();
    for (auto& node : this->each_begin_node()) {
      if (node.feature_vector == nullptr) {
        node.feature_vector =
            allocator.template New<subako_nlp::IndexedFloatFeatureVector>();
      } else {
        node.feature_vector->clear();
      }
      if (debug) {
        if (node.debug_feature_vector == nullptr) {
          node.debug_feature_vector =
              allocator.template New<subako_nlp::DebugFeatureVector>();
        } else {
          node.debug_feature_vector->clear();
        }
      }
    }
  }

  std::string DebugString() const {
    const subako_nlp::UnicodeString& text = this->text();
    return absl::StrCat(
        text.str(), "\n",
        absl::StrJoin(this->each_begin_node(), "\n",
                      [&text](std::string* out, const NodeT& node) {
                        absl::StrAppend(out, node.DebugString(text));
                      }));
  }
};

// The G2P lattice: a TextLattice parameterised over G2PLattice and G2PNode.
class G2PLattice : public BaseG2PLattice<G2PLattice, G2PNode> {
 public:
  using BaseG2PLattice<G2PLattice, G2PNode>::BaseG2PLattice;
};

}  // namespace mecari::foreign_to_kana

#endif  // MECARI_FOREIGN_SCRIPT_FOREIGN_TO_KANA_G2P_LATTICE_H_
