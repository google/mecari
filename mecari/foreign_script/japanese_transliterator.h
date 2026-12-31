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

#ifndef MECARI_FOREIGN_SCRIPT_JAPANESE_TRANSLITERATOR_H_
#define MECARI_FOREIGN_SCRIPT_JAPANESE_TRANSLITERATOR_H_

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "absl/base/attributes.h"
#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "mecari/analyzer_diagnostics.h"
#include "mecari/foreign_script/foreign_to_kana/foreign_to_kana.h"
#include "mecari/foreign_script/foreign_to_kana/foreign_to_kana_model_data.lite.fbs.h"
#include "mecari/foreign_script/icu_transliterator_to_latin.h"

namespace mecari {

class JapaneseTransliterator {
 public:
  JapaneseTransliterator(JapaneseTransliterator&&) noexcept = default;

  static absl::StatusOr<std::unique_ptr<JapaneseTransliterator>> Build(
      const mecari::foreign_to_kana::ForeignToKanaModelData& model_data
          ABSL_ATTRIBUTE_LIFETIME_BOUND);

  static absl::StatusOr<std::unique_ptr<JapaneseTransliterator>>
  BuildWithoutData();

  absl::Status Validate() const {
    if (foreign_to_kana_converter_.has_value()) {
      return foreign_to_kana_converter_->Validate();
    }
    return absl::OkStatus();
  }

  virtual ~JapaneseTransliterator() = default;

  virtual absl::StatusOr<std::vector<std::pair<std::string, std::uint8_t>>>
  Transliterate(absl::string_view surface,
                AnalyzerDiagnostics* diagnostics) const;

  template <typename LatticeT>
  absl::Status Transliterate(LatticeT* lattice,
                             typename LatticeT::value_type* node,
                             AnalyzerDiagnostics* diagnostics) const {
    using NodeT = typename LatticeT::value_type;
    ABSL_ASSIGN_OR_RETURN(const auto pron_parts,
                          Transliterate(node->surface(), diagnostics));
    if (pron_parts.empty()) {
      return absl::InvalidArgumentError(
          absl::StrCat("Empty transliteration for node: ", node->surface()));
    }
    node->subnodes.clear();
    node->subnodes.reserve(pron_parts.size());
    for (const auto& part : pron_parts) {
      ABSL_ASSIGN_OR_RETURN(
          const absl::string_view pron,
          lattice->mutable_allocator()->AllocateString(part.first));
      if (part.second <=
          decltype(node->subnodes[0].lex_accent_type())::kMaxValue) {
        node->add_pron(pron, {part.second});
      } else {
        node->add_pron(pron);
      }
    }
    node->add_attribute(NodeT::ASWD);
    return absl::OkStatus();
  }

 protected:
  JapaneseTransliterator() = default;

  absl::Status InitIcuTransliterator(absl::string_view supported_latin_set);

  absl::Status TransliterateToLatin(absl::string_view input,
                                    std::vector<std::string>* out) const;

  absl::StatusOr<std::vector<mecari::foreign_to_kana::WordResult>> MaybeConvert(
      absl::string_view input) const;

  absl::Status TransliterateOne(
      absl::string_view input,
      std::vector<std::pair<std::string, std::uint8_t>>& out,
      AnalyzerDiagnostics::Section* diagnostics_section) const;

  using IcuTransliterator = ::mecari::IcuTransliteratorToLatin;

  std::unique_ptr<IcuTransliterator> icu_transliterator_to_latin_;

  std::optional<mecari::foreign_to_kana::ForeignToKanaConverter>
      foreign_to_kana_converter_;
};

}  // namespace mecari

#endif  // MECARI_FOREIGN_SCRIPT_JAPANESE_TRANSLITERATOR_H_
