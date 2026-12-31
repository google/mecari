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

#ifndef MECARI_JAPANESE_ANALYZER_LINEAR_RESOURCES_H_
#define MECARI_JAPANESE_ANALYZER_LINEAR_RESOURCES_H_

#include <cstddef>
#include <memory>
#include <string>
#include <utility>

#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "mecari/flatbuffer_validation.h"
#include "mecari/japanese_feature_extractor.h"
#include "mecari/japanese_feature_extractor.lite.fbs.h"
#include "mecari/japanese_lattice_populator.lite.fbs.h"
#include "mecari/japanese_lattice_populator_resources.h"
#include "mecari/japanese_model_linear.lite.fbs.h"
#include "mecari/pitch_accent/japanese_accent_feature_extractor.h"
#include "mecari/pitch_accent/japanese_accent_feature_extractor.lite.fbs.h"

namespace mecari {

// Owns the JapaneseAnalyzerLinear resources, and, optionally, the backing
// buffer.
struct OwnedJapaneseAnalyzerLinearResources {
  static absl::StatusOr<OwnedJapaneseAnalyzerLinearResources> BuildFromRoot(
      std::unique_ptr<std::string> data_buf) {
    if (data_buf == nullptr) {
      return absl::InvalidArgumentError("buffer is null");
    }
    ABSL_RETURN_IF_ERROR(VerifyRootBuffer(data_buf->data(), data_buf->size()));
    const auto* data = data_buf->data();
    return Build(GetJapaneseAnalyzerWithLinearNodeAndAccentScorerData(data),
                 std::move(data_buf));
  }

  // Builds resources from a non-owning buffer of `size` bytes (e.g. a
  // memory-mapped file), verifying the outer FlatBuffer envelope and file
  // identifier before accessing nested tables. `buffer` must outlive the
  // returned resources.
  static absl::StatusOr<OwnedJapaneseAnalyzerLinearResources> BuildFromRoot(
      const void* buffer, std::size_t size) {
    ABSL_RETURN_IF_ERROR(VerifyRootBuffer(buffer, size));
    return Build(GetJapaneseAnalyzerWithLinearNodeAndAccentScorerData(buffer));
  }

  // Prefer the sized `BuildFromRoot(buffer, size)` overload for untrusted
  // buffers so the outer FlatBuffer envelope can be verified.
  static absl::StatusOr<OwnedJapaneseAnalyzerLinearResources> BuildFromRoot(
      const void* buffer) {
    if (buffer == nullptr) {
      return absl::InvalidArgumentError("buffer is null");
    }
    ABSL_RETURN_IF_ERROR(CheckIdentifier(buffer));
    return Build(GetJapaneseAnalyzerWithLinearNodeAndAccentScorerData(buffer));
  }

  static absl::StatusOr<OwnedJapaneseAnalyzerLinearResources> Build(
      const JapaneseAnalyzerWithLinearNodeAndAccentScorerData* data,
      std::unique_ptr<std::string> data_buf = {}) {
    if (data == nullptr) {
      return absl::InvalidArgumentError(
          "JapaneseAnalyzerWithLinearNodeAndAccentScorerData is null.");
    }
    ABSL_RETURN_IF_ERROR(VerifyNestedFlatBuffer<JapaneseLatticePopulatorData>(
        data->lattice_populator(),
        "JapaneseAnalyzerWithLinearNodeAndAccentScorerData",
        "lattice_populator", /*max_tables=*/64));
    ABSL_RETURN_IF_ERROR(VerifyNestedFlatBuffer<JapaneseFeatureExtractorData>(
        data->node_scorer(),
        "JapaneseAnalyzerWithLinearNodeAndAccentScorerData", "node_scorer",
        /*max_tables=*/64));
    ABSL_RETURN_IF_ERROR(
        VerifyNestedFlatBuffer<JapaneseAccentFeatureExtractorData>(
            data->accent_scorer(),
            "JapaneseAnalyzerWithLinearNodeAndAccentScorerData",
            "accent_scorer", /*max_tables=*/64));
    ABSL_ASSIGN_OR_RETURN(auto lattice_populator_resources,
                          OwnedJapaneseLatticePopulatorResources::Build(
                              data->lattice_populator_nested_root()));
    JapaneseFeatureExtractor feature_extractor(data->node_scorer_nested_root());
    ABSL_RETURN_IF_ERROR(feature_extractor.status());
    JapaneseAccentFeatureExtractor accent_feature_extractor(
        data->accent_scorer_nested_root(),
        lattice_populator_resources.AsResources().suffix_word_verbalizer);
    ABSL_RETURN_IF_ERROR(accent_feature_extractor.status());
    return OwnedJapaneseAnalyzerLinearResources{
        std::move(data_buf), std::move(lattice_populator_resources),
        std::move(feature_extractor), std::move(accent_feature_extractor)};
  }

  static absl::Status CheckIdentifier(const void* buffer) {
    return CheckFlatBufferIdentifier(
        buffer, JapaneseAnalyzerWithLinearNodeAndAccentScorerDataIdentifier(),
        "JapaneseAnalyzerWithLinearNodeAndAccentScorerData");
  }

  // Runs full linear payload validation on the loaded model resources not
  // already validated during construction (dictionary, node scorer, and v1
  // accent scorer Elias-Fano keys). Outer FlatBuffer framing is verified by the
  // sized `BuildFromRoot()` overloads, not here. Does not verify internal
  // Marisa trie bitvectors or trie caches; adversarially crafted models still
  // require authenticity checks or sandboxing.
  //
  // Complexity: linear in remaining dictionary and scorer key payload bytes and
  // spelling count, O(1) extra space.
  absl::Status Validate() const {
    ABSL_RETURN_IF_ERROR(lattice_populator_resources.Validate());
    ABSL_RETURN_IF_ERROR(feature_extractor.Validate());
    return accent_feature_extractor.Validate();
  }

  std::unique_ptr<std::string> data_buf;

  OwnedJapaneseLatticePopulatorResources lattice_populator_resources;
  JapaneseFeatureExtractor feature_extractor;
  JapaneseAccentFeatureExtractor accent_feature_extractor;

 private:
  static absl::Status VerifyRootBuffer(const void* buffer, std::size_t size) {
    return VerifyRootFlatBuffer<
        JapaneseAnalyzerWithLinearNodeAndAccentScorerData>(
        buffer, size,
        JapaneseAnalyzerWithLinearNodeAndAccentScorerDataIdentifier(),
        "JapaneseAnalyzerWithLinearNodeAndAccentScorerData",
        /*max_tables=*/64);
  }
};

}  // namespace mecari

#endif  // MECARI_JAPANESE_ANALYZER_LINEAR_RESOURCES_H_
