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

#ifndef MECARI_BASE_JAPANESE_ANALYZER_H_
#define MECARI_BASE_JAPANESE_ANALYZER_H_

#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "mecari/analyzer_diagnostics.h"
#include "mecari/base_analyzer.h"
#include "mecari/counter_suffix/suffix_word_verbalizer.h"
#include "mecari/japanese_annotation_populator.h"
#include "mecari/japanese_lattice_populator.h"
#include "mecari/japanese_lattice_populator_resources.h"
#include "mecari/lexicon/japanese_lexicon.h"
#include "mecari/path_constraint.h"
#include "mecari/pron_type.h"
#include "mecari/semiotic/japanese_monetary_data/japanese_monetary_data.h"
#include "mecari/semiotic/time_zone_data/time_zone_data.h"
#include "subako_nlp/text_lattice/viterbi_decoder.h"

namespace mecari {

template <typename LatticeT>
class BaseJapaneseAnalyzer : public BaseAnalyzer<LatticeT> {
 public:
  using typename BaseAnalyzer<LatticeT>::lattice_type;
  using typename BaseAnalyzer<LatticeT>::NodeT;

  explicit BaseJapaneseAnalyzer(OwnedJapaneseLatticePopulatorResources
                                    owned_japanese_lattice_populator_resources)
      : owned_japanese_lattice_populator_resources_(
            std::move(owned_japanese_lattice_populator_resources)),
        japanese_lattice_populator_resources_(
            owned_japanese_lattice_populator_resources_->AsResources()) {}

  explicit BaseJapaneseAnalyzer(
      JapaneseLatticePopulatorResources japanese_lattice_populator_resources)
      : japanese_lattice_populator_resources_(
            japanese_lattice_populator_resources) {}

  BaseJapaneseAnalyzer(BaseJapaneseAnalyzer&& other) noexcept = default;
  ~BaseJapaneseAnalyzer() override = default;

  absl::Status status() const override { return absl::OkStatus(); }

  using BaseAnalyzer<LatticeT>::PopulateNodes;

  // Populates nodes with the partial or full annotations in `annotation`.
  // when `unknown_tokens` is passed, OOV nodes which are added for making
  // a complete lattice are aggregated.
  absl::Status PopulateNodes(const AnnotatedSentence& annotation,
                             LatticeT* lattice, TextDictionary* unknown_tokens,
                             AnalyzerDiagnostics* diagnostics) const override {
    auto lattice_populator = BuildLatticePopulator(lattice, diagnostics);
    return PopulateNodes(JapaneseAnnotationPopulator<LatticeT>(
        &lattice_populator, &annotation, lattice, unknown_tokens, diagnostics));
  }

  // Populates nodes. lattice->SetText() must be called in advance.
  absl::Status PopulateNodes(LatticeT* lattice,
                             AnalyzerDiagnostics* diagnostics) const override {
    auto lattice_populator = BuildLatticePopulator(lattice, diagnostics);
    ABSL_RETURN_IF_ERROR(lattice_populator.PopulateNodes());
    ABSL_RETURN_IF_ERROR(lattice_populator.PostProcess());
    return lattice_populator.MakeTraversable();
  }

  virtual absl::Status PredictAccents(LatticeT* lattice,
                                      const std::vector<NodeT*>& nodes,
                                      AnalyzerDiagnostics* diagnostics) const {
    // No-op by default.
    return absl::OkStatus();
  }

  // Finds an arbitrary path through the lattice.
  // If no path can be found, returns an empty vector.
  std::vector<NodeT*> FindBestPath(const LatticeT& lattice) const override {
    if (!lattice.annotation_mismatch_allowed() &&
        !lattice.sentence_path_constraint().empty()) {
      return ::mecari::DecodeWithPathConstraintSearch(
          lattice, [](const NodeT&, const NodeT&) { return 0.0f; });
    }
    return ::subako_nlp::TextLatticeViterbiDecoder<LatticeT>(
               [](const NodeT&, const NodeT&) { return 0; })
        .Decode(lattice);
  }

  std::vector<std::vector<NodeT*>> NBest(
      const LatticeT& lattice, std::size_t nbest_size) const override {
    return ::subako_nlp::TextLatticeViterbiDecoder<LatticeT>(
               [](const NodeT&, const NodeT&) { return 0; })
        .NBest(lattice, nbest_size);
  }

  const HamlexJapaneseLexicon& dictionary() const {
    return *japanese_lattice_populator_resources_.dictionary;
  }

  PronType pron_type() const {
    return japanese_lattice_populator_resources_.pron_type;
  }

  const counter_suffix::SuffixWordVerbalizer& suffix_word_verbalizer() const {
    return *japanese_lattice_populator_resources_.suffix_word_verbalizer;
  }

  // Optional.
  const JapaneseMonetaryData* monetary_data() const {
    return japanese_lattice_populator_resources_.monetary_data;
  }

  // Optional.
  const TimeZoneData* time_zone_data() const {
    return japanese_lattice_populator_resources_.time_zone_data;
  }

 protected:
  virtual absl::Status PopulateNodes(
      JapaneseAnnotationPopulator<LatticeT> annotation_populator) const {
    return annotation_populator.Populate();
  }

  JapaneseLatticePopulator<LatticeT> BuildLatticePopulator(
      LatticeT* lattice, AnalyzerDiagnostics* diagnostics) const {
    return JapaneseLatticePopulator<LatticeT>(
        japanese_lattice_populator_resources_, lattice, diagnostics);
  }

 private:
  std::optional<OwnedJapaneseLatticePopulatorResources>
      owned_japanese_lattice_populator_resources_;
  JapaneseLatticePopulatorResources japanese_lattice_populator_resources_;
};

}  // namespace mecari

#endif  // MECARI_BASE_JAPANESE_ANALYZER_H_
