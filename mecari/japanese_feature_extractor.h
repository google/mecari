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

#ifndef MECARI_JAPANESE_FEATURE_EXTRACTOR_H_
#define MECARI_JAPANESE_FEATURE_EXTRACTOR_H_

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "absl/container/inlined_vector.h"
#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/ascii.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "marisa/trie.h"
#include "mecari/analyzer_diagnostics.h"
#include "mecari/char_category/char_category.h"
#include "mecari/char_category/char_category_enum.h"
#include "mecari/char_category/japanese_char_categories.h"
#include "mecari/code_point_distances.h"
#include "mecari/feature_adder.h"
#include "mecari/japanese_feature_extractor.lite.fbs.h"
#include "mecari/japanese_feature_extractor_config.lite.fbs.h"
#include "mecari/semiotic/japanese_number_factorization.h"
#include "mecari/semiotic/japanese_semiotic_type.h"
#include "mecari/semiotic/url_matcher.h"
#include "mecari/substring_distances.h"
#include "mecari/text.h"
#include "subako_nlp/hamlex/marisa_trie_map.h"
#include "subako_nlp/structured_perceptron/feature.h"
#include "subako_nlp/structured_perceptron/feature_indexer.h"

namespace mecari {

// Global sentence/lattice analysis.
struct JapaneseFeatureExtractorGlobalAnalysis {
  SubstringDistances salient_dash_tokens;

  // Distances to the nearest letters (Unicode `L*` categories) for each code
  // point.
  CodePointDistances nearest_letters;
};

class JapaneseFeatureExtractor {
 public:
  struct TransientBuffer;
  static constexpr std::size_t kNumInlineFeatures = 150;

  JapaneseFeatureExtractor() = default;

  JapaneseFeatureExtractor(JapaneseFeatureExtractor&& other) noexcept
      : owned_feature_indexer_(std::move(other.owned_feature_indexer_)),
        feature_indexer_(other.feature_indexer_),
        config_(other.config_),
        version_(other.version_),
        collect_only_(other.collect_only_),
        status_(std::move(other.status_)),
        salient_dash_tokens_(std::move(other.salient_dash_tokens_)) {
    if (owned_feature_indexer_ != nullptr)
      feature_indexer_ = owned_feature_indexer_.get();
  }

  explicit JapaneseFeatureExtractor(const JapaneseFeatureExtractorData* data)
      : owned_feature_indexer_(
            data != nullptr && data->indexer() != nullptr
                ? subako_nlp::FeatureIndexer::New(data->indexer())
                : nullptr),
        feature_indexer_(owned_feature_indexer_.get()),
        config_(data != nullptr ? data->config() : nullptr),
        version_(config_ != nullptr ? config_->version() : 0) {
    Init();
  }
  explicit JapaneseFeatureExtractor(
      const subako_nlp::BaseFeatureIndexer* feature_indexer,
      const JapaneseFeatureExtractorConfig* config)
      : feature_indexer_(feature_indexer),
        config_(config),
        version_(config != nullptr ? config->version() : 0) {
    Init();
  }
  virtual ~JapaneseFeatureExtractor() = default;

  virtual absl::Status status() const {
    if (!status_.ok()) return status_;
    if (feature_indexer_ == nullptr) {
      return absl::InvalidArgumentError(
          "JapaneseFeatureExtractor is missing feature_indexer.");
    }
    if (config_ == nullptr) {
      return absl::InvalidArgumentError(
          "JapaneseFeatureExtractor is missing config.");
    }
    return feature_indexer_->status();
  }

  // Validates the feature extractor status and runs full linear validation on
  // the underlying feature indexer's Elias-Fano keys.
  absl::Status Validate() const {
    ABSL_RETURN_IF_ERROR(status());
    return feature_indexer_->Validate();
  }

  uint32_t version() const { return version_; }

  // Global sentence/lattice analysis, used by `PopulateFeatureVector`.
  template <typename LatticeT>
  JapaneseFeatureExtractorGlobalAnalysis AnalyzeLattice(
      LatticeT* lattice, AnalyzerDiagnostics* diagnostics = nullptr) const {
    return JapaneseFeatureExtractorGlobalAnalysis{
        .salient_dash_tokens = SubstringDistances::Find(
            salient_dash_tokens_.get(), lattice->text()),
        .nearest_letters = FindNearestLetters(
            lattice->text(), lattice->text_analysis().char_categories)};
  }

  // Populates node->feature_vector and accent label feature vectors in
  // `lattice`.
  template <typename LatticeT>
  absl::Status PopulateFeatureVector(
      const JapaneseFeatureExtractorGlobalAnalysis& analysis, LatticeT* lattice,
      typename LatticeT::value_type* node) const;

  const subako_nlp::BaseFeatureIndexer* indexer() const {
    return feature_indexer_;
  }

  bool collect_only() const { return collect_only_; }
  void set_collect_only(bool v) { collect_only_ = v; }

  void set_feature_indexer(const subako_nlp::BaseFeatureIndexer* indexer) {
    feature_indexer_ = indexer;
    owned_feature_indexer_ = nullptr;
  }

  // Visible for testing.
  template <typename LatticeT>
  void PopulateDashFeatures(
      const JapaneseFeatureExtractorGlobalAnalysis& analysis, LatticeT* lattice,
      typename LatticeT::value_type* node, TransientBuffer* buf) const;

  // Visible for testing.
  template <typename LatticeT>
  void PopulateContextLetterFeatures(const CodePointDistances& nearest_letters,
                                     LatticeT* lattice,
                                     typename LatticeT::value_type* node,
                                     TransientBuffer* buf) const;

 private:
  template <typename LatticeT>
  void PopulateSalientContextFeatures(
      const JapaneseFeatureExtractorGlobalAnalysis& analysis, LatticeT* lattice,
      typename LatticeT::value_type* node, absl::string_view identity,
      TransientBuffer* buf) const;

  static CodePointDistances FindNearestLetters(
      const Text& text, const JapaneseCharacterCategories& char_categories) {
    return CodePointDistances::Find(text, [&char_categories](std::size_t i) {
      return CharCategoryIsLetter(char_categories[i]);
    });
  }

  template <typename LatticeT>
  void PopulateContextSemioticFeatures(LatticeT* lattice,
                                       typename LatticeT::value_type* node,
                                       TransientBuffer* buf) const;

  template <typename LatticeT>
  void PopulateLseqAswdFeatures(LatticeT* lattice,
                                typename LatticeT::value_type* node,
                                TransientBuffer* buf) const;

  template <typename LatticeT>
  void PopulateCounterSandhiFeatures(LatticeT* lattice,
                                     typename LatticeT::value_type* node,
                                     TransientBuffer* buf) const;

  template <typename LatticeT>
  void PopulateElectronicFeatures(absl::string_view identity, LatticeT* lattice,
                                  typename LatticeT::value_type* node,
                                  TransientBuffer* buf) const;

  template <typename LatticeT>
  static const typename LatticeT::value_type* LongestPrevIntegerNode(
      LatticeT* lattice, typename LatticeT::value_type* rnode);

  template <typename LatticeT>
  struct ShortestAndLongestNode {
    const typename LatticeT::value_type* shortest;
    const typename LatticeT::value_type* longest;
    bool empty() const { return shortest == nullptr; }
  };

  template <typename LatticeT>
  static ShortestAndLongestNode<LatticeT> LeftSemioticNodeMinMaxLength(
      LatticeT* lattice, typename LatticeT::value_type* rnode);

  template <typename LatticeT>
  static ShortestAndLongestNode<LatticeT> RightSemioticNodeMinMaxLength(
      LatticeT* lattice, typename LatticeT::value_type* lnode);

  template <typename LatticeT>
  static absl::string_view CodePointsBefore(LatticeT* lattice, int begin,
                                            int count);

  template <typename LatticeT>
  static absl::string_view CodePointsBefore(
      LatticeT* lattice, const typename LatticeT::value_type* node,
      std::size_t count);

  template <typename LatticeT>
  static absl::string_view CodePointsFrom(LatticeT* lattice, std::size_t from,
                                          std::size_t count);

  template <typename LatticeT>
  static absl::string_view CodePointsAfter(
      LatticeT* lattice, const typename LatticeT::value_type* node,
      std::size_t count);

  template <typename NodeT>
  std::string SemioticTypeOrSurfaceWithPron(const Text& text,
                                            const NodeT* node) const;

  template <typename NodeT>
  absl::string_view GetSemioticTypeString(const Text& text,
                                          const NodeT* node) const;

  template <typename LatticeT>
  static const typename LatticeT::value_type* GetLongestNextNode(
      const LatticeT* lattice, const typename LatticeT::value_type* node);

  template <typename LatticeT>
  static const typename LatticeT::value_type* GetLongestPrevNode(
      const LatticeT* lattice, const typename LatticeT::value_type* node);

  template <typename LatticeT>
  static void GetLeftContextNodes(const LatticeT* lattice,
                                  const typename LatticeT::value_type* node,
                                  std::size_t n,
                                  const typename LatticeT::value_type** out);
  template <typename LatticeT>
  static void GetRightContextNodes(const LatticeT* lattice,
                                   const typename LatticeT::value_type* node,
                                   std::size_t n,
                                   const typename LatticeT::value_type** out);

  void Init() {
    // Let `status()` report a missing `feature_indexer_` dynamically so callers
    // can recover via `set_feature_indexer()`, while still validating `config_`
    // and `salient_dash_tokens_trie`.
    if (config_ == nullptr) {
      status_ = absl::InvalidArgumentError(
          "JapaneseFeatureExtractor is missing config.");
      return;
    }
    constexpr std::uint32_t kMaxLeftContextWidth = 64;
    if (config_->left_context_width() > kMaxLeftContextWidth) {
      status_ = absl::InvalidArgumentError(
          "JapaneseFeatureExtractorConfig.left_context_width exceeds maximum.");
      return;
    }
    if (config_->salient_dash_tokens_trie() != nullptr &&
        !config_->salient_dash_tokens_trie()->empty()) {
      absl::StatusOr<marisa::Trie> trie = subako_nlp::hamlex::MapMarisaTrie(
          absl::MakeSpan(config_->salient_dash_tokens_trie()->data(),
                         config_->salient_dash_tokens_trie()->size()));
      if (!trie.ok()) {
        status_ = std::move(trie).status();
        return;
      }
      salient_dash_tokens_ = std::make_unique<marisa::Trie>(std::move(*trie));
    }
  }

  FeatureAdder<kNumInlineFeatures> CreateFeatureAdder(
      TransientBuffer* buf,
      subako_nlp::DebugFeatureVector* dfvec = nullptr) const;

  std::unique_ptr<subako_nlp::FeatureIndexer> owned_feature_indexer_;
  const subako_nlp::BaseFeatureIndexer* feature_indexer_ = nullptr;
  const JapaneseFeatureExtractorConfig* config_ = nullptr;
  uint32_t version_ = 0;
  bool collect_only_ = false;
  absl::Status status_;

  // optional
  std::unique_ptr<marisa::Trie> salient_dash_tokens_;
};

struct JapaneseFeatureExtractor::TransientBuffer {
  absl::InlinedVector<subako_nlp::IndexedFloatFeature,
                      JapaneseFeatureExtractor::kNumInlineFeatures>
      fvec;
  std::string key;
  subako_nlp::DebugFeatureVector* dfvec = nullptr;
  bool collect_only = false;
};

inline FeatureAdder<JapaneseFeatureExtractor::kNumInlineFeatures>
JapaneseFeatureExtractor::CreateFeatureAdder(
    TransientBuffer* buf, subako_nlp::DebugFeatureVector* dfvec) const {
  return FeatureAdder(feature_indexer_,
                      buf->collect_only ? nullptr : &buf->fvec,
                      dfvec != nullptr ? dfvec : buf->dfvec, &buf->key);
}

template <typename LatticeT>
const typename LatticeT::value_type*
JapaneseFeatureExtractor::LongestPrevIntegerNode(
    LatticeT* lattice, typename LatticeT::value_type* rnode) {
  const typename LatticeT::value_type* result = nullptr;
  for (const auto* lnode : lattice->prev_nodes(rnode)) {
    if (lnode->semiotic_type == JapaneseSemioticType::INTEGER &&
        (result == nullptr || result->begin() > lnode->begin())) {
      result = lnode;
    }
  }
  return result;
}

template <typename LatticeT>
JapaneseFeatureExtractor::ShortestAndLongestNode<LatticeT>
JapaneseFeatureExtractor::LeftSemioticNodeMinMaxLength(
    LatticeT* lattice, typename LatticeT::value_type* rnode) {
  ShortestAndLongestNode<LatticeT> result = {nullptr, nullptr};
  for (const auto* lnode : lattice->prev_nodes(rnode)) {
    if (lnode->semiotic_type != JapaneseSemioticType::NONE) {
      if (result.empty()) {
        result.shortest = lnode;
        result.longest = lnode;
      } else if (result.shortest->begin() < lnode->begin()) {
        result.shortest = lnode;
      } else if (result.longest->begin() > lnode->begin()) {
        result.longest = lnode;
      }
    }
  }
  return result;
}

template <typename LatticeT>
JapaneseFeatureExtractor::ShortestAndLongestNode<LatticeT>
JapaneseFeatureExtractor::RightSemioticNodeMinMaxLength(
    LatticeT* lattice, typename LatticeT::value_type* lnode) {
  ShortestAndLongestNode<LatticeT> result = {nullptr, nullptr};
  for (const auto* rnode : lattice->begin_nodes(lnode->end())) {
    if (lattice->has_edge(lnode, rnode) &&
        rnode->semiotic_type != JapaneseSemioticType::NONE) {
      if (result.empty()) {
        result.shortest = rnode;
        result.longest = rnode;
      } else if (result.shortest->end() > rnode->end()) {
        result.shortest = rnode;
      } else if (result.longest->end() < rnode->end()) {
        result.longest = rnode;
      }
    }
  }
  return result;
}

template <typename LatticeT>
absl::string_view JapaneseFeatureExtractor::CodePointsBefore(LatticeT* lattice,
                                                             int begin,
                                                             int count) {
  return lattice->slice(std::max(begin - count, 0), begin);
}

template <typename LatticeT>
absl::string_view JapaneseFeatureExtractor::CodePointsBefore(
    LatticeT* lattice, const typename LatticeT::value_type* node,
    std::size_t count) {
  return CodePointsBefore(lattice, node->begin(), count);
}

template <typename LatticeT>
absl::string_view JapaneseFeatureExtractor::CodePointsFrom(LatticeT* lattice,
                                                           std::size_t from,
                                                           std::size_t count) {
  return lattice->slice(from, std::min(from + count, lattice->size()));
}

template <typename LatticeT>
absl::string_view JapaneseFeatureExtractor::CodePointsAfter(
    LatticeT* lattice, const typename LatticeT::value_type* node,
    std::size_t count) {
  return JapaneseFeatureExtractor::CodePointsFrom(lattice, node->end(), count);
}

template <typename NodeT>
std::string JapaneseFeatureExtractor::SemioticTypeOrSurfaceWithPron(
    const Text& text, const NodeT* node) const {
  if (node->has_semiotic_type())
    return std::string(GetSemioticTypeString(text, node));
  return absl::StrCat(node->surface(), "/", node->concat_pron());
}

template <typename NodeT>
absl::string_view JapaneseFeatureExtractor::GetSemioticTypeString(
    const Text& text, const NodeT* node) const {
  // A single digit INTEGER is pronounced the same as a DIGIT so
  // we return a separate semiotic type identifier for it.
  if (version_ >= 1) {
    const size_t begin = text.utf8_to_code_point_index(node->surface().data() -
                                                       text.str().data());
    if (node->semiotic_type == JapaneseSemioticType::INTEGER &&
        node->end() - begin == 1 &&
        IsDigitArabicOrKanji(text.code_point(begin))) {
      return "INTEGER_OR_DIGIT";
    }
  }
  switch (node->semiotic_type) {
    case JapaneseSemioticType::DIGITS_S:
      return version_ >= 2 ? "DIGITS_S" : "DIGITS";
    case JapaneseSemioticType::DIGITS_ZERO_MARU_S:
      return version_ >= 2 ? "DIGITS_ZERO_MARU_S" : "DIGITS_ZERO_MARU";
    case JapaneseSemioticType::DIGITS_ZERO_REI_S:
      return version_ >= 2 ? "DIGITS_ZERO_REI_S" : "DIGITS_ZERO_REI";
    case JapaneseSemioticType::DECIMAL_S:
      return version_ >= 2 ? "DECIMAL_S" : "DECIMAL";
    default:
      return node->semiotic_type_string();
  }
}

template <typename LatticeT>
const typename LatticeT::value_type*
JapaneseFeatureExtractor::GetLongestNextNode(
    const LatticeT* lattice, const typename LatticeT::value_type* node) {
  const auto* result = lattice->longest_begin_node(node->end());
  if (result == lattice->eos_node()) return nullptr;
  return result;
}

template <typename LatticeT>
const typename LatticeT::value_type*
JapaneseFeatureExtractor::GetLongestPrevNode(
    const LatticeT* lattice, const typename LatticeT::value_type* node) {
  const auto* result = lattice->longest_end_node(node->begin());
  if (result == lattice->bos_node()) return nullptr;
  return result;
}

// Letter categories of the first letters to the left/right (skips non-letters).
// For semiotic nodes, punctuation, and symbols, or when the letters are not
// adjacent, also adds the letters themselves.
template <typename LatticeT>
void JapaneseFeatureExtractor::PopulateContextLetterFeatures(
    const CodePointDistances& nearest_letters, LatticeT* lattice,
    typename LatticeT::value_type* node, TransientBuffer* buf) const {
  constexpr std::uint32_t kContextWindow = 20;

  // Distance from the first code point to the closest preceding letter.
  std::optional<std::uint32_t> preceding_distance = std::nullopt;
  if (node->begin() > 0) {
    preceding_distance = nearest_letters.preceding_distance(node->begin() - 1);
    if (preceding_distance.has_value()) {
      ++*preceding_distance;
      if (*preceding_distance > kContextWindow) preceding_distance.reset();
    }
  }

  // Distance from the first code point to the closest following letter.
  std::optional<std::uint32_t> following_distance = std::nullopt;
  following_distance = nearest_letters.following_distance(node->end());
  if (following_distance.has_value()) {
    ++*following_distance;
    if (*following_distance > kContextWindow) following_distance.reset();
  }

  if (!preceding_distance.has_value() && !following_distance.has_value())
    return;

  auto fa = CreateFeatureAdder(buf);
  const auto& text = lattice->text();
  const auto& char_categories = lattice->text_analysis().char_categories;
  const std::string identity =
      SemioticTypeOrSurfaceWithPron(lattice->text(), node);

  // We only populate the letter feature if the focus node starts with
  // punctuation or a symbol, or if the letter is not an immediate neighbour.
  const auto first_category =
      char_categories[lattice->node_surface_begin(*node)];
  const bool populate_letter = node->has_semiotic_type() ||
                               CharCategoryIsPunct(first_category) ||
                               CharCategoryIsSymbol(first_category);

  if (preceding_distance.has_value()) {
    const std::size_t i = node->begin() - *preceding_distance;
    if (populate_letter || *preceding_distance != 1)
      fa.Add(1.0, "LEFT_LETTER", text.utf8_code_point(i), identity);
    const auto category = char_categories[i];
    fa.Add(1.0, "LEFT_LETTER_CATEGORY", absl::string_view(&category, 1),
           identity);
  }
  if (following_distance.has_value()) {
    const std::size_t i = node->end() + *following_distance - 1;
    if (populate_letter || *following_distance != 1)
      fa.Add(1.0, "RIGHT_LETTER", text.utf8_code_point(i), identity);
    const auto category = char_categories[i];
    fa.Add(1.0, "RIGHT_LETTER_CATEGORY", absl::string_view(&category, 1),
           identity);
  }
}

template <typename LatticeT>
void JapaneseFeatureExtractor::PopulateLseqAswdFeatures(
    LatticeT* lattice, typename LatticeT::value_type* node,
    TransientBuffer* buf) const {
  using NodeT = typename LatticeT::value_type;
  if (!(node->has_attribute(NodeT::ASWD) || node->has_attribute(NodeT::LSEQ)))
    return;
  auto fa = CreateFeatureAdder(buf);

  constexpr auto is_ascii_vowel = [](char ch) {
    const char c = absl::ascii_toupper(ch);
    return c == 'A' || c == 'E' || c == 'I' || c == 'O' || c == 'U' || c == 'Y';
  };

  const char* const type = node->has_attribute(NodeT::ASWD) ? "ASWD" : "LSEQ";
  fa.Add(1.0, type);

  PopulateElectronicFeatures(type, lattice, node, buf);

  // Maximum numbers of consecutive vowels and consonants.
  std::size_t num_vowels = 0, num_consonants = 0;
  std::size_t max_cons_consonants = 0;
  std::size_t max_cons_vowels = 0;
  {
    std::size_t cons_consonants = 0;
    std::size_t cons_vowels = 0;
    for (const char c : node->surface()) {
      if (!absl::ascii_isascii(c)) {
        max_cons_consonants = std::max(cons_consonants, max_cons_consonants);
        cons_consonants = 0;
        max_cons_vowels = std::max(cons_vowels, max_cons_vowels);
        cons_vowels = 0;
      } else if (is_ascii_vowel(c)) {
        ++num_vowels;
        ++cons_vowels;
        max_cons_consonants = std::max(cons_consonants, max_cons_consonants);
        cons_consonants = 0;
      } else {
        ++num_consonants;
        ++cons_consonants;
        max_cons_vowels = std::max(cons_vowels, max_cons_vowels);
        cons_vowels = 0;
      }
    }
    max_cons_consonants = std::max(cons_consonants, max_cons_consonants);
    max_cons_vowels = std::max(cons_vowels, max_cons_vowels);
  }
  if (max_cons_consonants > 0) {
    std::string bucket;
    if (max_cons_consonants >= 4)
      bucket = ">=4";
    else
      bucket = absl::StrCat(max_cons_consonants);
    fa.AddRaw(1.0, type, ":MAX_CONSECUTIVE_CONSONANTS:", bucket);
  }
  if (max_cons_vowels > 0) {
    std::string bucket;
    if (max_cons_vowels >= 3)
      bucket = ">=3";
    else
      bucket = absl::StrCat(max_cons_vowels);
    fa.AddRaw(1.0, type, ":MAX_CONSECUTIVE_VOWELS:", bucket);
  }

  // Vowel-to-consonant ratio (bucketed).
  if (num_vowels != 0 || num_consonants != 0) {
    std::string bucket;
    if (num_vowels == 0) {
      bucket = "0";
    } else if (num_consonants == 0) {
      bucket = "inf";
    } else if (num_consonants == num_vowels) {
      bucket = "1";
    } else {
      std::size_t num = num_vowels;
      std::size_t denom = num_consonants;
      if (num > denom) {
        std::swap(num, denom);
        bucket = "1 + ";
      }
      if (num * 6 <= denom) {
        bucket += "(0, 1/6]";
      } else if (num * 5 <= denom) {
        bucket += "(1/6, 1/5]";
      } else if (num * 4 <= denom) {
        bucket += "(1/5, 1/4]";
      } else if (num * 3 <= denom) {
        bucket += "(1/4, 1/3]";
      } else if (num * 2 <= denom) {
        bucket += "(1/3, 1/2]";
      } else if (num * 3 <= 2 * denom) {
        bucket += "(1/2, 2/3]";
      } else if (num * 4 <= 3 * denom) {
        bucket += "(2/3, 3/4]";
      } else if (num * 5 <= 4 * denom) {
        bucket += "(3/4, 4/5]";
      } else if (num * 6 <= 5 * denom) {
        bucket += "(4/5, 5/6]";
      } else {
        bucket += "(5/6, 1]";
      }
    }
    fa.AddRaw(1.0, type, ":VOWEL_TO_CONSONANT_RATIO:", bucket);
  }
  fa.AddRaw(1.0, type, ":LEN",
            node->surface().size() >= 6 ? "6+"
                                        : absl::StrCat(node->surface().size()));
}

// Shortest and longest surrounding semiotic node types, and codepoints next
// to them.
template <typename LatticeT>
void JapaneseFeatureExtractor::PopulateContextSemioticFeatures(
    LatticeT* lattice, typename LatticeT::value_type* node,
    TransientBuffer* buf) const {
  auto fa = CreateFeatureAdder(buf);

  const auto left_sem = LeftSemioticNodeMinMaxLength(lattice, node);
  const auto right_sem = RightSemioticNodeMinMaxLength(lattice, node);
  if (left_sem.empty() && right_sem.empty()) return;

  const std::string identity =
      SemioticTypeOrSurfaceWithPron(lattice->text(), node);
  if (!left_sem.empty()) {
    fa.AddRaw(1.0, identity, ":LS_MIN:",
              GetSemioticTypeString(lattice->text(), left_sem.shortest));
    fa.AddRaw(0.5, identity, ":LS_MAX:",
              GetSemioticTypeString(lattice->text(), left_sem.longest));
    fa.AddRaw(1.0, identity,
              ":LS_MIN-1:", CodePointsBefore(lattice, left_sem.shortest, 1));
    fa.AddRaw(0.5, identity,
              ":LS_MAX-1:", CodePointsBefore(lattice, left_sem.longest, 1));
  }
  if (!right_sem.empty()) {
    fa.AddRaw(1.0, identity, ":RS_MIN:",
              GetSemioticTypeString(lattice->text(), right_sem.shortest));
    fa.AddRaw(0.5, identity, ":RS_MAX:",
              GetSemioticTypeString(lattice->text(), right_sem.longest));
    fa.AddRaw(1.0, identity,
              ":RS_MIN+1:", CodePointsAfter(lattice, right_sem.shortest, 1));
    fa.AddRaw(0.5, identity,
              ":RS_MAX+1:", CodePointsAfter(lattice, right_sem.longest, 1));
  }
}

// Features for nodes modified by counter-suffix sandhi.
template <typename LatticeT>
void JapaneseFeatureExtractor::PopulateCounterSandhiFeatures(
    LatticeT* lattice, typename LatticeT::value_type* node,
    TransientBuffer* buf) const {
  using NodeT = typename LatticeT::value_type;

  auto fa = CreateFeatureAdder(buf);

  if (node->has_attribute(NodeT::COUNTER_SANDHI_NUM)) {
    const absl::string_view surface = node->surface();
    fa.Add(1.0, "CNT_S_NUM");
    fa.Add(1.0, "CNT_S_NUM_S", surface);
    fa.Add(1.0, "CNT_S_NUM_PN", node->subnodes.back().pron());
    fa.AddRaw(1.0, "CNT_S_NUM_L1+PN:", CodePointsBefore(lattice, node, 1), "+",
              node->subnodes.back().pron());
    fa.AddRaw(1.0, "CNT_S_NUM_PN+R1:", node->subnodes.back().pron(), "+",
              CodePointsAfter(lattice, node, 1));
    fa.AddRaw(1.0, "CNT_S_NUM_L1+SPN+R1:", CodePointsBefore(lattice, node, 1),
              "+", surface, "/", node->subnodes.back().pron(), "+",
              CodePointsAfter(lattice, node, 1));
  } else if (node->has_attribute(NodeT::COUNTER_SANDHI_SUF)) {
    fa.Add(1.0, "CNT_S_SUF");
    const std::string pron = node->concat_pron();
    fa.Add(1.0, "CNT_S_SUF_SP", node->surface(), pron);
    const absl::string_view cp_after_suf = CodePointsAfter(lattice, node, 1);
    if (!cp_after_suf.empty()) {
      fa.AddRaw(1.0, "CNT_S_SUF_SP+R1:", node->surface(), "/", pron, "+",
                cp_after_suf);
    }
    const NodeT* num_node = LongestPrevIntegerNode(lattice, node);
    if (num_node == nullptr) return;
    fa.AddRaw(1.0, "CNT_S_SUF_L1+SP:", num_node->surface(), "+",
              node->surface(), "/", pron);
    const absl::string_view cp_before_num =
        CodePointsBefore(lattice, num_node, 1);
    if (!cp_before_num.empty()) {
      fa.AddRaw(1.0, "CNT_S_SUF_L2+SP:", cp_before_num, "+", node->surface(),
                "/", pron);
      if (!cp_after_suf.empty()) {
        fa.AddRaw(1.0, "CNT_S_SUF_L2+SP+R1:", cp_before_num, "+",
                  node->surface(), "/", pron, "+", cp_after_suf);
      }
    }
  }
}

template <typename LatticeT>
void JapaneseFeatureExtractor::PopulateSalientContextFeatures(
    const JapaneseFeatureExtractorGlobalAnalysis& analysis, LatticeT* lattice,
    typename LatticeT::value_type* node, absl::string_view identity,
    TransientBuffer* buf) const {
  auto fa = CreateFeatureAdder(buf);
  const JapaneseCharacterCategories& char_categories =
      lattice->text_analysis().char_categories;

  constexpr int kLeftContext = 32;
  constexpr int kRightContext = 16;
  const int index = char_categories.SkipWhitespaces(node->begin());
  for (const SubstringDistances::Substring& indicator :
       analysis.salient_dash_tokens.substrings) {
    if (const std::optional<int32_t> d = indicator.preceding_distance(index);
        d.has_value() && *d <= kLeftContext) {
      fa.AddRaw(1.0, "SALIENT:>=-", kLeftContext, ":", indicator.str, ":",
                identity);
    }
    if (const std::optional<int32_t> d = indicator.following_distance(index);
        d.has_value() && *d <= kRightContext) {
      fa.AddRaw(1.0, "SALIENT:<=", kRightContext, ":", indicator.str, ":",
                identity);
    }
  }
}

// Special features for dashes and the middle dot (・).
// Checks for locality and phone indicators around the dash, e.g. 〒, 丁目.
template <typename LatticeT>
void JapaneseFeatureExtractor::PopulateDashFeatures(
    const JapaneseFeatureExtractorGlobalAnalysis& analysis, LatticeT* lattice,
    typename LatticeT::value_type* node, TransientBuffer* buf) const {
  if ((node->surface() != "-" && node->surface() != "・") ||
      node->begin() == 0 || node->end() == lattice->size())
    return;
  const JapaneseCharacterCategories& char_categories =
      lattice->text_analysis().char_categories;

  // For dashes surrounded by numbers, add wider context salient features.
  if (char_categories[node->begin() - 1] ==
          CharacterCategoryAsChar(U_General_Nd) &&
      char_categories[char_categories.SkipWhitespaces(node->end())] ==
          CharacterCategoryAsChar(U_General_Nd)) {
    if (version_ >= 1) {
      PopulateSalientContextFeatures(
          analysis, lattice, node,
          absl::StrCat(node->surface(), "/", node->concat_pron()), buf);
    } else {
      auto fa = CreateFeatureAdder(buf);
      constexpr int kLeftContext = 32;
      constexpr int kRightContext = 16;
      const int index = char_categories.SkipWhitespaces(node->begin());
      for (const auto& indicator : analysis.salient_dash_tokens.substrings) {
        if (const auto d = indicator.preceding_distance(index);
            d.has_value() && *d <= kLeftContext) {
          fa.Add(1.0, indicator.str, kLeftContext, "#", node->surface(), "#/",
                 node->concat_pron());
        }
        if (const auto d = indicator.following_distance(index);
            d.has_value() && *d <= kRightContext) {
          fa.Add(1.0, "#", node->surface(), "#", kRightContext, indicator.str,
                 "/", node->concat_pron());
        }
      }
    }
  }
}

template <typename LatticeT>
void JapaneseFeatureExtractor::PopulateElectronicFeatures(
    absl::string_view identity, LatticeT* lattice,
    typename LatticeT::value_type* node, TransientBuffer* buf) const {
  const auto& codepoint_url_type = lattice->text_analysis().codepoint_url_type;
  if (codepoint_url_type.empty()) return;

  auto fa = CreateFeatureAdder(buf);

  const auto type = codepoint_url_type[lattice->SkipWhitespaces(node->begin())];
  if (type != UrlSpan::NONE) fa.Add(0.5, identity, UrlSpanTypeString(type));
}

template <typename LatticeT>
absl::Status JapaneseFeatureExtractor::PopulateFeatureVector(
    const JapaneseFeatureExtractorGlobalAnalysis& analysis, LatticeT* lattice,
    typename LatticeT::value_type* node) const {
  using NodeT = typename LatticeT::value_type;

  auto* allocator = lattice->mutable_allocator();

  TransientBuffer buf;
  buf.key.reserve(128);
  buf.collect_only = collect_only_;
  if (!collect_only_ && lattice->is_debug()) {
    buf.dfvec = lattice->mutable_debug_feature_vector(node);
    buf.dfvec->clear();
  }

  auto fa = CreateFeatureAdder(&buf);
  const auto& char_categories = lattice->text_analysis().char_categories;

  {
    // Basic features w/o context.
    fa.Add(1.0, "W", node->surface());  // surface
    if (version_ < 3) {
      fa.AddRaw(1.0, "C", char_categories.slice(node->begin(), node->end()));
    } else {
      fa.Add(1.0, "C", char_categories.slice(node->begin(), node->end()));
    }

    // Length features.
    int num_code_points = node->end() - node->begin();
    fa.Add(1.0, "WL", num_code_points);
    fa.Add(std::sqrt(num_code_points), "SQL");
    fa.Add(0.5 * num_code_points, "LL");

    // Pron / accent features
    //
    // We populate pron features only if the node has a single subnode, or it
    // does not have a semiotic type.
    std::string pron_concat_buf;
    absl::string_view pron_concat;
    if (node->subnodes.size() == 1) {
      pron_concat = node->subnodes[0].pron();
    } else {
      pron_concat_buf = absl::StrJoin(
          node->subnodes, " ", [](std::string* out, const auto& subnode) {
            absl::StrAppend(out, subnode.pron());
          });
      pron_concat = pron_concat_buf;
    }

    if (node->subnodes.size() == 1 || !node->has_semiotic_type()) {
      fa.Add(1.0, "R", pron_concat);                    // reading
      fa.Add(1.0, "WR", node->surface(), pron_concat);  // pair
      fa.Add(std::sqrt(pron_concat.size() / 3.0), "SQRL");
      fa.Add(0.5 * pron_concat.size() / 3.0, "LRL");

      if (version_ < 3 && node->subnodes.size() == 1 &&
          !node->subnodes[0].lex_accent_type().empty() &&
          !node->has_attribute(NodeT::UNK_NODE)) {
        const auto single_accent = *node->subnodes[0].lex_accent_type().begin();
        fa.Add(1.0, "WA", node->surface(), single_accent);
        fa.Add(1.0, "WRA", node->surface(), pron_concat, single_accent);
        fa.Add(1.0, "RA", pron_concat, single_accent);
        fa.Add(1.0, "A", single_accent);
      }
    }

    // Character N-gram
    for (int begin = node->begin() - config_->left_context_width();
         begin <= node->begin(); ++begin) {
      for (int end = begin + 1; end <= begin + 3; ++end) {
        if (begin < 0 || end >= lattice->size()) continue;
        const auto s_slice = lattice->slice(begin, end);
        const auto c_slice = char_categories.slice(begin, end);
        fa.AddRaw(0.1, "BSS", begin - static_cast<int>(node->begin()), "_",
                  end - begin, ":", s_slice);
        fa.AddRaw(0.1, "BCS", begin - static_cast<int>(node->begin()), "_",
                  end - begin, ":", c_slice);
      }
    }

    for (int begin = node->end() - 2; begin <= node->end(); ++begin) {
      for (int end = begin + 1; end <= begin + 3; ++end) {
        if (begin < 0 || end >= lattice->size()) continue;
        const auto s_slice = lattice->slice(begin, end);
        const auto c_slice = char_categories.slice(begin, end);
        fa.AddRaw(0.1, "ESS", begin - static_cast<int>(node->end()), "_",
                  end - begin, ":", s_slice);
        fa.AddRaw(0.1, "ECS", begin - static_cast<int>(node->end()), "_",
                  end - begin, ":", c_slice);
      }
    }

    const auto get_node_identity =
        [this, lattice](const NodeT& node) -> absl::string_view {
      if (version_ >= 3 && node.has_semiotic_type() &&
          node.subnodes.size() != 1)
        return GetSemioticTypeString(lattice->text(), &node);
      return node.surface();
    };

    const auto get_char_categories = [&char_categories](const NodeT& node) {
      return char_categories.slice(node.begin(), node.end());
    };

    constexpr size_t kLeftWidth = 2;
    constexpr size_t kRightWidth = 3;
    std::array<absl::string_view, kLeftWidth> left_identities;
    std::array<absl::string_view, kLeftWidth> left_categories;
    {
      const NodeT* prev = node;
      for (size_t i = kLeftWidth; i-- > 0;) {
        prev = GetLongestPrevNode(lattice, prev);
        if (prev == nullptr) break;
        left_identities[i] = get_node_identity(*prev);
        left_categories[i] = get_char_categories(*prev);
      }
    }
    std::array<absl::string_view, kRightWidth> right_identities;
    std::array<absl::string_view, kRightWidth> right_categories;
    {
      const NodeT* next = node;
      for (size_t i = 0; i < kRightWidth; ++i) {
        next = GetLongestNextNode(lattice, next);
        if (next == nullptr) break;
        right_identities[i] = get_node_identity(*next);
        right_categories[i] = get_char_categories(*next);
      }
    }

    const absl::string_view ngram_l2 = left_identities[kLeftWidth - 2];
    const absl::string_view ngram_l1 = left_identities[kLeftWidth - 1];
    const absl::string_view cgram_l1 = left_categories[kLeftWidth - 1];
    const absl::string_view ngram_r1 = right_identities[0];
    const absl::string_view cgram_r1 = right_categories[0];
    const absl::string_view ngram_r2 = right_identities[1];
    const absl::string_view ngram_r3 = right_identities[2];
    if (version_ >= 3) {
      const auto add_context_node_features = [&](absl::string_view identity) {
        if (!ngram_l1.empty()) {
          fa.Add(0.5, "W-1", identity, ngram_l1);
          fa.Add(0.5, "C-1", identity, cgram_l1);
        }
        if (!ngram_r1.empty()) {
          fa.Add(0.5, "W+1", identity, ngram_r1);
          fa.Add(0.5, "C+1", identity, cgram_r1);
        }
        if (!ngram_l2.empty())
          fa.Add(0.5, "W2-1", identity, ngram_l2, ngram_l1);
        if (!ngram_r2.empty())
          fa.Add(0.5, "W2+1", identity, ngram_r1, ngram_r2);
        if (!ngram_r3.empty())
          fa.Add(0.5, "W3+1", identity, ngram_r1, ngram_r2, ngram_r3);
        if (!ngram_l1.empty() && !ngram_r1.empty())
          fa.Add(0.5, "W2+0", identity, ngram_l1, ngram_r1);
      };
      if (node->has_semiotic_type()) {
        const absl::string_view semiotic_type =
            GetSemioticTypeString(lattice->text(), node);
        add_context_node_features(semiotic_type);
        add_context_node_features(
            absl::StrCat(node->surface(), "+", semiotic_type));

        // Counter sandhi:
        if (node->has_attribute(NodeT::COUNTER_SANDHI_NUM)) {
          add_context_node_features(absl::StrCat(semiotic_type, "+S"));
          add_context_node_features(
              absl::StrCat(node->surface(), "+", semiotic_type, "+S"));
        }

        // URLs:
        const std::vector<UrlSpan::Type>& codepoint_url_type =
            lattice->text_analysis().codepoint_url_type;
        if (!codepoint_url_type.empty()) {
          const UrlSpan::Type type =
              codepoint_url_type[lattice->SkipWhitespaces(node->begin())];
          if (type != UrlSpan::NONE) {
            const absl::string_view type_str = UrlSpanTypeString(type);
            add_context_node_features(
                absl::StrCat(semiotic_type, "+", type_str));
            add_context_node_features(absl::StrCat(
                node->surface(), "+", semiotic_type, "+", type_str));
          }
        }
      } else if (!pron_concat.empty()) {
        add_context_node_features(
            absl::StrCat(node->surface(), "+", pron_concat));
      } else {
        add_context_node_features(node->surface());
      }
    } else {
      if (!ngram_l1.empty()) {
        fa.Add(0.5, "W-1", ngram_l1, node->surface());
        fa.Add(0.5, "C-1", cgram_l1, node->surface());
      }
      if (!ngram_r1.empty()) {
        fa.Add(0.5, "W+1", ngram_r1, node->surface());
        fa.Add(0.5, "C+1", cgram_r1, node->surface());
      }
      if (!ngram_l2.empty())
        fa.Add(0.5, "W2-1", ngram_l2, ngram_l1, node->surface());
      if (!ngram_r2.empty())
        fa.Add(0.5, "W2+1", ngram_r1, ngram_r2, node->surface());
      if (!ngram_l1.empty() && !ngram_r1.empty())
        fa.Add(0.5, "W2+0", ngram_l1, ngram_r1, node->surface());
      if (!pron_concat.empty()) {
        if (!ngram_l1.empty()) {
          fa.Add(0.5, "R-1", ngram_l1, pron_concat);
          fa.Add(0.5, "CR-1", cgram_l1, pron_concat);
        }
        if (!ngram_r1.empty()) {
          fa.Add(0.5, "R+1", ngram_r1, pron_concat);
          fa.Add(0.5, "CR+1", cgram_r1, pron_concat);
        }
        if (!ngram_l2.empty())
          fa.Add(0.5, "R2-1", ngram_l2, ngram_l1, pron_concat);
        if (!ngram_r2.empty())
          fa.Add(0.5, "R2+1", ngram_r1, ngram_r2, pron_concat);
        if (!ngram_l1.empty() && !ngram_r1.empty())
          fa.Add(0.5, "R2+0", ngram_l1, ngram_r1, pron_concat);
      }
    }

    if (!pron_concat.empty()) {
      PopulateElectronicFeatures(
          absl::StrCat(node->surface(), "/", pron_concat), lattice, node, &buf);
    }

    if (node->has_semiotic_type()) {
      const absl::string_view semiotic_type =
          GetSemioticTypeString(lattice->text(), node);
      fa.Add(1.0, "S", semiotic_type);
      PopulateElectronicFeatures(semiotic_type, lattice, node, &buf);
      if (version_ >= 1) {
        PopulateSalientContextFeatures(analysis, lattice, node, semiotic_type,
                                       &buf);
      }
    }

    PopulateCounterSandhiFeatures(lattice, node, &buf);
    PopulateContextSemioticFeatures(lattice, node, &buf);
    PopulateLseqAswdFeatures(lattice, node, &buf);
    PopulateContextLetterFeatures(analysis.nearest_letters, lattice, node,
                                  &buf);
    PopulateDashFeatures(analysis, lattice, node, &buf);
  }
  if (buf.collect_only) return absl::OkStatus();
  const std::size_t n = buf.fvec.size();
  if (n == 0) {
    node->feature_vector = {};
    return absl::OkStatus();
  }
  ABSL_ASSIGN_OR_RETURN(
      auto* features,
      allocator->template New<subako_nlp::IndexedFloatFeature>(n));
  std::memcpy(features, buf.fvec.data(),
              n * sizeof(subako_nlp::IndexedFloatFeature));
  node->feature_vector = absl::MakeSpan(features, n);
  return absl::OkStatus();
}

}  // namespace mecari
#endif  // MECARI_JAPANESE_FEATURE_EXTRACTOR_H_
