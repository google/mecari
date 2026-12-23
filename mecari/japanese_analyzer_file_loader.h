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

// Universal Mecari analyzer file loader.
//
// NOTE: Do not use this function in production runtime code.
// It depends on all the Mecari analyzer types and an xz decompressor.
#ifndef MECARI_JAPANESE_ANALYZER_FILE_LOADER_H_
#define MECARI_JAPANESE_ANALYZER_FILE_LOADER_H_

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>

#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/escaping.h"
#include "absl/strings/match.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "flatbuffers/buffer.h"
#include "flatbuffers/flatbuffer_builder.h"
#include "mecari/filesystem.h"
#include "mecari/japanese_analyzer_linear.h"
#include "mecari/japanese_analyzer_linear_pron_only.h"
#include "mecari/japanese_analyzer_linear_pron_only_resources.h"
#include "mecari/japanese_analyzer_linear_resources.h"
#include "mecari/japanese_analyzer_populator_only.h"
#include "mecari/japanese_lattice_mecari.h"
#include "mecari/japanese_lattice_mecari_pron_only.h"
#include "mecari/japanese_lattice_populator_only.h"
#include "mecari/japanese_lattice_populator_resources.h"
#include "mecari/japanese_model_base.lite.fbs.h"
#include "mecari/japanese_model_linear.lite.fbs.h"
#include "mecari/japanese_model_linear_pron_only.lite.fbs.h"
#include "mecari/mecab_mozc/japanese_analyzer_mecab.h"
#include "mecari/mecab_mozc/japanese_analyzer_mecab_resources.h"
#include "mecari/mecab_mozc/japanese_lattice_mecab.h"
#include "mecari/mecab_mozc/japanese_model_mecab.lite.fbs.h"
#include "mecari/xz_decompress_file.h"

namespace mecari {

using AnyJapaneseAnalyzer =
    std::variant<JapaneseAnalyzerPopulatorOnly<JapaneseLatticePopulatorOnly>,
                 JapaneseAnalyzerMecab<JapaneseLatticeMecab>,
                 JapaneseAnalyzerLinearPronOnly<JapaneseLatticeMecariPronOnly>,
                 JapaneseAnalyzerLinear<JapaneseLatticeMecari>>;

// Load any supported Japanese Analyzer from the buffer and invoke the given
// function with it.
template <typename Fn>
absl::Status LoadJapaneseAnalyzer(std::unique_ptr<std::string> buffer, Fn fn) {
  if (buffer->size() < 4)
    return absl::InvalidArgumentError("Data buffer too small");
  const char* data = buffer->data();
  const absl::string_view id(
      flatbuffers::GetBufferIdentifier(data),
      flatbuffers::FlatBufferBuilder::kFileIdentifierLength);
  if (id == JapaneseAnalyzerMecabDataIdentifier()) {
    ABSL_ASSIGN_OR_RETURN(
        auto resources,
        OwnedJapaneseAnalyzerMecabResources::Build(
            GetJapaneseAnalyzerMecabData(data), std::move(buffer)));
    return fn(
        JapaneseAnalyzerMecab<JapaneseLatticeMecab>(std::move(resources)));
  } else if (id ==
             JapaneseAnalyzerWithLinearNodeAndAccentScorerDataIdentifier()) {
    ABSL_ASSIGN_OR_RETURN(
        auto resources,
        OwnedJapaneseAnalyzerLinearResources::Build(
            GetJapaneseAnalyzerWithLinearNodeAndAccentScorerData(data),
            std::move(buffer)));
    return fn(
        JapaneseAnalyzerLinear<JapaneseLatticeMecari>(std::move(resources)));
  } else if (id == JapaneseAnalyzerWithLinearNodeScorerDataIdentifier()) {
    ABSL_ASSIGN_OR_RETURN(auto resources,
                          OwnedJapaneseAnalyzerLinearPronOnlyResources::Build(
                              GetJapaneseAnalyzerWithLinearNodeScorerData(data),
                              std::move(buffer)));
    return fn(JapaneseAnalyzerLinearPronOnly<JapaneseLatticeMecariPronOnly>{
        std::move(resources)});
  } else if (id == JapaneseAnalyzerBaseDataIdentifier()) {
    ABSL_ASSIGN_OR_RETURN(
        auto resources,
        OwnedJapaneseLatticePopulatorResources::Build(
            GetJapaneseAnalyzerBaseData(data)->lattice_populator_nested_root(),
            std::move(buffer)));
    return fn(JapaneseAnalyzerPopulatorOnly<JapaneseLatticePopulatorOnly>(
        std::move(resources)));
  }
  return absl::InvalidArgumentError(
      absl::StrCat("Unknown model identifier: ", absl::CHexEscape(id)));
}

template <typename Fn>
absl::Status LoadJapaneseAnalyzer(absl::string_view path, Fn fn) {
  auto buffer = std::make_unique<std::string>();
  if (absl::EndsWith(path, ".xz")) {
    ABSL_RETURN_IF_ERROR(XzDecompressFile(path, *buffer));
  } else {
    ABSL_RETURN_IF_ERROR(
        filesystem::GetContents(path, buffer.get(), /*is_binary=*/true));
  }
  return LoadJapaneseAnalyzer(std::move(buffer), std::forward<Fn>(fn));
}

inline absl::StatusOr<AnyJapaneseAnalyzer> LoadJapaneseAnalyzer(
    std::unique_ptr<std::string> buffer) {
  std::optional<AnyJapaneseAnalyzer> result;
  ABSL_RETURN_IF_ERROR(
      LoadJapaneseAnalyzer(std::move(buffer), [&result](auto analyzer) {
        result.emplace(std::move(analyzer));
        return absl::OkStatus();
      }));
  return std::move(result).value();
}

inline absl::StatusOr<AnyJapaneseAnalyzer> LoadJapaneseAnalyzer(
    absl::string_view path) {
  auto buffer = std::make_unique<std::string>();
  if (absl::EndsWith(path, ".xz")) {
    ABSL_RETURN_IF_ERROR(XzDecompressFile(path, *buffer));
  } else {
    ABSL_RETURN_IF_ERROR(
        filesystem::GetContents(path, buffer.get(), /*is_binary=*/true));
  }
  return LoadJapaneseAnalyzer(std::move(buffer));
}

}  // namespace mecari

#endif  // MECARI_JAPANESE_ANALYZER_FILE_LOADER_H_
