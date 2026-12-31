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

#ifndef MECARI_FOREIGN_SCRIPT_FOREIGN_TO_KANA_FOREIGN_TO_KANA_H_
#define MECARI_FOREIGN_SCRIPT_FOREIGN_TO_KANA_FOREIGN_TO_KANA_H_

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include "absl/base/nullability.h"
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "gloop/util/gtl/extend/debug_printing.h"
#include "gloop/util/gtl/extend/equality.h"
#include "gloop/util/gtl/extend/extend.h"
#include "mecari/foreign_script/foreign_to_kana/foreign_to_kana_model_data.lite.fbs.h"
#include "mecari/foreign_script/foreign_to_kana/g2p_feature_extractor.h"
#include "mecari/foreign_script/foreign_to_kana/g2p_lattice.h"
#include "mecari/foreign_script/foreign_to_kana/vocabulary/g2p_vocabulary.h"
#include "subako_nlp/structured_perceptron/feature_indexer.h"

namespace mecari::foreign_to_kana {

// Result for a single whitespace-delimited token.
struct WordResult : gtl::Extend<WordResult>::With<gtl::DebugPrintingExtension,
                                                  gtl::EqualityExtension> {
  // The original surface token as it appeared in the input.
  std::string surface;

  // The predicted hiragana pronunciation, e.g. "わーるど".
  // Non-OK status if the model has no training coverage for this token
  // (i.e. Viterbi found no complete path from BOS to EOS).
  absl::StatusOr<std::string> hiragana;
};

// Case-folds and NFC-normalizes the string.
absl::StatusOr<std::string> NormalizeSurface(absl::string_view input);

// Converts non-Japanese tokens to hiragana using a trained linear model.
//
// Usage:
//   ABSL_ASSIGN_OR_RETURN(auto converter,
//                    ForeignToKanaConverter::Create(model_data));
//   ABSL_ASSIGN_OR_RETURN(auto results, converter.Convert("world"));
//   // results[0].hiragana == "わーるど"
class ForeignToKanaConverter {
 public:
  // Creates a converter from a pointer and size of the model file contents,
  // verifying the outer FlatBuffer envelope and file identifier, eagerly
  // validating the feature indexer and vocabulary payloads, and precomputing
  // up to `(EdgeScorer::kMaxGraphemes + 1)^2` grapheme edge weights.
  // `data` must remain valid for the lifetime of the returned converter.
  static absl::StatusOr<ForeignToKanaConverter> Create(const void* data,
                                                       std::size_t size);

  // Creates a converter from a pointer to the model file contents.
  // Prefer the sized `Create(data, size)` overload for untrusted buffers.
  // `data` must remain valid for the lifetime of the returned converter.
  static absl::StatusOr<ForeignToKanaConverter> Create(
      const void* absl_nonnull data);

  // Creates a converter from a loaded ForeignToKanaModelData flatbuffer.
  // `model_data` must remain valid for the lifetime of the returned converter.
  static absl::StatusOr<ForeignToKanaConverter> Create(
      const ForeignToKanaModelData* absl_nonnull model_data);

  ForeignToKanaConverter(ForeignToKanaConverter&&) = default;
  ForeignToKanaConverter& operator=(ForeignToKanaConverter&&) = default;

  // Verifies the converter is initialized. `Create()` already runs full
  // validation on the feature indexer and vocabulary payloads.
  absl::Status Validate() const;

  // Populates and scores the lattice for a single token.
  absl::Status PopulateAndScoreLattice(
      G2PLattice& lattice, absl::string_view normalized_token,
      absl::Span<const absl::string_view> grapheme_clusters, bool debug = false,
      bool include_all_in_debug = false) const;

  // Decodes the lattice using Viterbi with edge scores.
  // Visible for debugging tools.
  std::vector<G2PNode*> Decode(G2PLattice& lattice) const;

  // Converts each whitespace-delimited token in `text`.
  // Returns one WordResult per token (same count and order as tokens in text).
  // WordResult::hiragana is std::nullopt when Viterbi finds no complete path,
  // meaning the training vocabulary has no coverage for that token.
  absl::StatusOr<std::vector<WordResult>> Convert(absl::string_view text) const;

  const std::vector<float>& grapheme_edge_weights() const {
    return grapheme_edge_weights_;
  }
  const G2PVocabulary& vocabulary() const { return vocabulary_; }

  friend absl::StatusOr<std::string> GetLatticeJson(
      const ForeignToKanaConverter& converter, absl::string_view token);

 private:
  ForeignToKanaConverter(
      std::unique_ptr<subako_nlp::FeatureIndexer> feature_indexer,
      G2PVocabulary vocabulary, const ForeignToKanaModelData* model_data,
      std::vector<float>&& grapheme_edge_weights);

  // Converts a single token. Returns non-OK status if no complete Viterbi path
  // is found, or if tokenization or feature extraction fails.
  absl::StatusOr<std::string> ConvertToken(absl::string_view token) const;

  std::unique_ptr<subako_nlp::FeatureIndexer> feature_indexer_;
  G2PFeatureExtractor feature_extractor_;
  G2PVocabulary vocabulary_;
  const ForeignToKanaModelData* model_data_;  // not owned

  std::vector<float> grapheme_edge_weights_;
};

}  // namespace mecari::foreign_to_kana

#endif  // MECARI_FOREIGN_SCRIPT_FOREIGN_TO_KANA_FOREIGN_TO_KANA_H_
