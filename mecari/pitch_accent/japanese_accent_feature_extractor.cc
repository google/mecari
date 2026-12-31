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

#include "mecari/pitch_accent/japanese_accent_feature_extractor.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "absl/algorithm/container.h"
#include "absl/container/inlined_vector.h"
#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/str_join.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "gloop/util/gtl/iterator_range.h"
#include "mecari/base_japanese_node.h"
#include "mecari/counter_suffix/suffix_word_verbalizer.h"
#include "mecari/japanese_lattice_mecari.h"
#include "mecari/japanese_moras.h"
#include "mecari/japanese_node_mecari.h"
#include "mecari/japanese_util.h"
#include "mecari/pitch_accent/accent_label.h"
#include "mecari/pitch_accent/japanese_accent_feature_extractor.lite.fbs.h"
#include "mecari/pitch_accent/japanese_accent_feature_extractor_config.lite.fbs.h"
#include "mecari/pitch_accent/japanese_accent_label.h"
#include "mecari/pitch_accent/japanese_accent_state.h"
#include "mecari/pitch_accent/japanese_allowed_accent_labels.h"
#include "re2/re2.h"
#include "subako_nlp/structured_perceptron/feature.h"
#include "subako_nlp/structured_perceptron/feature_indexer.h"

namespace mecari {

namespace {

using AccentLabelFeatures = absl::InlinedVector<std::string, 128>;

// Returns the node index denoting the question marker (e.g. the question mark
// or "<xx>か"). Returns 0 if it's not a question.
std::size_t QuestionNodeIndex(const std::vector<JapaneseNodeMecari*>& nodes) {
  int index = nodes.size() - 1, question_node_index = 0;
  static const LazyRE2 kPunct = {R"(\pP)"};
  for (; index >= 0; --index) {
    if (!RE2::FullMatch(nodes[index]->surface(), *kPunct)) {
      break;
    } else if (question_node_index > 0 || nodes[index]->surface() == "?" ||
               nodes[index]->surface() == "？") {
      question_node_index = index;
    }
  }
  if (question_node_index > 0) return question_node_index;
  if (index < 0) return 0;
  if (nodes[index]->surface() == "か" && index >= 1 &&
      (nodes[index - 1]->surface() == "ます" ||
       nodes[index - 1]->surface() == "です")) {
    return index;
  }
  return 0;
}

void AddQuestionFeautres(const std::vector<JapaneseNodeMecari*>& nodes,
                         std::size_t node_index, std::size_t subnode_index,
                         std::size_t question_node_index,
                         AccentLabelFeatures& features) {
  const JapaneseNodeMecari* node = nodes[node_index];

  auto add_feature = [&](absl::string_view feature, int question_index) {
    static const int kContextSize = 6;
    if (node_index < kContextSize) {
      features.emplace_back(absl::StrCat(feature, node_index,
                                         "_W:", node->surface(),
                                         "_P:", node->concat_pron()));
    }
    if (node_index >= question_index - kContextSize) {
      features.emplace_back(
          absl::StrCat(feature, static_cast<int>(node_index) - question_index,
                       "_W:", node->surface(), "_P:", node->concat_pron()));
    }
  };

  if (nodes[question_node_index]->surface() == "?" ||
      nodes[question_node_index]->surface() == "？") {
    add_feature("Q", question_node_index);
    if (question_node_index >= 1 && question_node_index - 1 < nodes.size()) {
      add_feature(
          absl::StrCat("Q(", nodes[question_node_index - 1]->surface(), ")"),
          question_node_index);
    }
  } else {
    // Count from the unwritten question mark.
    add_feature("Q", question_node_index + 1);
    add_feature(absl::StrCat("Q(", nodes[question_node_index]->surface(), ")"),
                question_node_index + 1);
  }
}

absl::StatusOr<AccentLabelFeatures> GetAccentLabelFeatures(
    uint32_t version,
    const counter_suffix::SuffixWordVerbalizer* suffix_word_verbalizer,
    JapaneseLatticeMecari* lattice,
    const std::vector<JapaneseNodeMecari*>& nodes, std::size_t index,
    std::size_t subnode_index, absl::Span<const absl::string_view> moras,
    const int question_node_index) {
  const JapaneseNodeMecari* node = nodes[index];
  const auto& subnode = node->subnodes[subnode_index];
  AccentLabelFeatures features;
  const int num_moras = moras.size();

  if (question_node_index > 0) {
    AddQuestionFeautres(nodes, index, subnode_index, question_node_index,
                        features);
  }

  if (japanese_util::IsNumber(node->surface())) {
    features.emplace_back("N");
  }

  if (suffix_word_verbalizer != nullptr && node->subnodes.size() == 1) {
    ABSL_ASSIGN_OR_RETURN(const auto counter_suffix_type,
                          suffix_word_verbalizer->GetCounterSuffixType(
                              node->surface(), node->subnodes[0].pron()));
    if (counter_suffix_type.has_value()) {
      features.emplace_back("C");
      features.emplace_back(absl::StrCat("C:", counter_suffix_type.value()));
    }
  }

  if (japanese_util::IsSpecialSound(subnode.pron())) {
    features.emplace_back("SP");
  }

  // First / last / penultimate / antepenultimate lexical accent type
  for (std::uint8_t lex_accent_type : subnode.lex_accent_type()) {
    if (lex_accent_type == 0) {
      features.emplace_back("LA:0");
    } else if (lex_accent_type == num_moras) {
      features.emplace_back("LA:-1");
    } else if (lex_accent_type == num_moras - 1 && num_moras >= 2) {
      features.emplace_back(
          absl::StrCat("LA:-2_", moras[num_moras - 2], moras[num_moras - 1]));
    } else if (lex_accent_type == num_moras - 2 && num_moras >= 3) {
      features.emplace_back(
          absl::StrCat("LA:-3_", moras[num_moras - 3], moras[num_moras - 2]));
    }
  }

  // Each mora
  for (std::size_t i = 0; i < num_moras; ++i) {
    features.emplace_back(absl::StrCat("M-", num_moras - i, ":", moras[i]));
  }

  // Last 2 moras
  if (moras.size() > 2) {
    features.emplace_back(
        absl::StrCat("M-2..-1:", moras[num_moras - 2], moras[num_moras - 1]));
  }

  // Number of moras × each mora
  std::string nm_feature = absl::StrCat("NM:", num_moras);
  for (std::size_t i = 0; i < moras.size(); ++i) {
    features.emplace_back(
        absl::StrCat(nm_feature, "_M", (i + 1), ":", moras[i]));
  }
  for (std::uint8_t lex_accent_type : subnode.lex_accent_type()) {
    if (lex_accent_type > moras.size()) continue;
    features.emplace_back(
        absl::StrCat(nm_feature, "_LEX", ":", lex_accent_type));
  }
  features.emplace_back(nm_feature);

  // Contextual features
  //
  // Feature engineering evals:
  // http://sheets/18RGTj1TbU9EIcmgiMcRTUe6qIZotSDTiSKSBVnQIBZ4

  // Surface features:
  //
  // W - node's surface
  // WLn - surface of the n'th left node
  //
  // The features are:
  // WL1 W

  auto node_surface_feature = absl::StrCat("W:", node->surface());

  constexpr std::size_t kNumLeftSurfaces = 1;
  std::array<std::string, kNumLeftSurfaces> left_surface_features;
  {
    const auto left_surfaces = GetLeftSurfaces<kNumLeftSurfaces>(nodes, index);
    for (std::size_t i = 0; i < kNumLeftSurfaces; ++i) {
      left_surface_features[i] =
          absl::StrCat("WL", i + 1, ":", left_surfaces[i]);
    }
  }

  constexpr std::size_t kNumRightSurfaces = 1;
  std::array<std::string, kNumRightSurfaces> right_surface_features;
  const auto right_surfaces = GetRightSurfaces<kNumRightSurfaces>(nodes, index);
  {
    for (std::size_t i = 0; i < kNumRightSurfaces; ++i) {
      right_surface_features[i] =
          absl::StrCat("WR", i + 1, ":", right_surfaces[i]);
    }
  }

  // WL1
  features.emplace_back(std::move(left_surface_features[0]));

  // W
  features.emplace_back(node_surface_feature);

  // WR1
  features.emplace_back(right_surface_features[0]);

  // Subnode pron and spelling features:
  //
  // P - subnode prone
  // PLn - pron of the n'th left subnode
  // PRn - pron of the n'th left subnode
  //
  // Similarly, S[LR]n are the corresponding subnode spelling features (using
  // `GetJapaneseSubNodeSpellingOrPron`).
  //
  // The features are:
  // PL2 PL1 PL2_PL1 PL1_P P P_PR1 PR1 PR2 PR1_PR2 PL1_P_PR1
  // SL2_PL2_SL1_PL1_S_P S_P_SR1_PR1_SR2_PR2 SL2_PL2_SL1_PL1_S_P_SR1_PR1
  // SL2_PL2_SL1_PL1_S_P_SR1_PR1_SR2_PR2

  std::string subnode_pron_feature = absl::StrCat("P:", subnode.pron());
  std::string subnode_spelling_feature =
      absl::StrCat("S:", GetJapaneseSubNodeSpellingOrPron(*node, subnode));

  constexpr std::size_t kNumLeftProns = 2;
  std::array<std::string, kNumLeftProns> left_pron_features;
  std::array<std::string, kNumLeftProns> left_nm_features;
  std::array<std::string, kNumLeftProns> left_spelling_features;
  {
    const std::array<absl::string_view, kNumLeftProns> left_prons =
        GetLeftProns<kNumLeftProns>(nodes, index, subnode_index);
    for (std::size_t i = 0; i < kNumLeftProns; ++i) {
      left_pron_features[i] = absl::StrCat("PL", i + 1, ":", left_prons[i]);
      left_nm_features[i] =
          absl::StrCat("PL", i + 1, ":", left_prons[i].size());
    }
  }
  {
    const std::array<absl::string_view, kNumLeftProns> left_spellings =
        GetLeftSubnodeSpellings<kNumLeftProns>(nodes, index, subnode_index);
    for (std::size_t i = 0; i < kNumLeftProns; ++i) {
      left_spelling_features[i] =
          absl::StrCat("SL", i + 1, ":", left_spellings[i]);
    }
  }

  constexpr std::size_t kNumRightProns = 2;
  std::array<std::string, kNumRightProns> right_pron_features;
  std::array<std::string, kNumRightProns> right_nm_features;
  std::array<std::string, kNumRightProns> right_spelling_features;
  {
    const std::array<absl::string_view, kNumRightProns> right_prons =
        GetRightProns<kNumRightProns>(nodes, index, subnode_index);
    for (std::size_t i = 0; i < kNumRightProns; ++i) {
      right_pron_features[i] = absl::StrCat("PR", i + 1, ":", right_prons[i]);
      right_nm_features[i] =
          absl::StrCat("PR", i + 1, "NM:", right_prons[i].size());
    }
  }
  {
    const std::array<absl::string_view, kNumRightProns> right_spellings =
        GetRightSubnodeSpellings<kNumRightProns>(nodes, index, subnode_index);
    for (std::size_t i = 0; i < kNumRightProns; ++i) {
      right_spelling_features[i] =
          absl::StrCat("SR", i + 1, ":", right_spellings[i]);
    }
  }

  // LEX x Pron
  for (std::uint8_t lex_accent_type : subnode.lex_accent_type()) {
    if (lex_accent_type > moras.size()) continue;
    features.emplace_back(absl::StrCat(nm_feature, "_LEX", ":", lex_accent_type,
                                       "_", left_pron_features[0]));
    features.emplace_back(absl::StrCat(nm_feature, "_LEX", ":", lex_accent_type,
                                       "_", right_pron_features[0]));
  }

  // W x Pron
  features.emplace_back(
      absl::StrCat(node_surface_feature, "_", subnode_pron_feature));
  features.emplace_back(
      absl::StrCat(right_surface_features[0], "_", right_pron_features[0]));

  // PNMR1 for compound noun accent rule
  features.emplace_back(std::move(left_nm_features[0]));
  features.emplace_back(std::move(right_nm_features[0]));

  // PL1_P_PR1
  features.emplace_back(absl::StrCat(left_pron_features[0], "_",
                                     subnode_pron_feature, "_",
                                     right_pron_features[0]));

  // PL2_PL1, (PL3_PL2_PL1, ...) (excluding all "sil"s)
  for (std::size_t len = 2; len <= kNumLeftProns; ++len) {
    const auto span = absl::MakeConstSpan(left_pron_features).subspan(0, len);
    if (absl::c_all_of(span,
                       [](absl::string_view s) { return s.ends_with("sil"); }))
      continue;
    features.emplace_back(
        absl::StrJoin(gtl::make_range(span.rbegin(), span.rend()), "_"));
  }

  // PL1_P
  features.emplace_back(
      absl::StrCat(left_pron_features[0], "_", subnode_pron_feature));

  if (version >= 1) {
    // SL2_PL2_SL1_PL1_S_P
    features.emplace_back(
        absl::StrCat(left_spelling_features[1], "_", left_pron_features[1], "_",
                     left_spelling_features[0], "_", left_pron_features[0], "_",
                     subnode_spelling_feature, "_", subnode_pron_feature));
    // S_P_SR1_PR1_SR2_PR2
    features.emplace_back(absl::StrCat(
        subnode_spelling_feature, "_", subnode_pron_feature, "_",
        right_spelling_features[0], "_", right_pron_features[0], "_",
        right_spelling_features[1], "_", right_pron_features[1]));
    // SL2_PL2_SL1_PL1_S_P_SR1_PR1
    features.emplace_back(
        absl::StrCat(left_spelling_features[1], "_", left_pron_features[1], "_",
                     left_spelling_features[0], "_", left_pron_features[0], "_",
                     subnode_spelling_feature, "_", subnode_pron_feature, "_",
                     right_spelling_features[0], "_", right_pron_features[0]));
    // SL2_PL2_SL1_PL1_S_P_SR1_PR1_SR2_PR2
    features.emplace_back(absl::StrCat(
        left_spelling_features[1], "_", left_pron_features[1], "_",
        left_spelling_features[0], "_", left_pron_features[0], "_",
        subnode_spelling_feature, "_", subnode_pron_feature, "_",
        right_spelling_features[0], "_", right_pron_features[0], "_",
        right_spelling_features[1], "_", right_pron_features[1]));
  }

  // PL1, PL2, ...
  for (std::size_t i = 0; i < kNumLeftProns; ++i)
    features.emplace_back(std::move(left_pron_features[i]));

  // PR1_PR2, (PR1_PR2_PR3, ...)
  for (std::size_t len = 2; len <= kNumRightProns; ++len) {
    const auto span = absl::MakeConstSpan(right_pron_features).subspan(0, len);
    features.emplace_back(absl::StrJoin(span, "_"));
  }

  // P_PR1
  features.emplace_back(
      absl::StrCat(subnode_pron_feature, "_", right_pron_features[0]));

  // PR1, PR2, ...
  for (std::size_t i = 0; i < kNumRightProns; ++i)
    features.emplace_back(std::move(right_pron_features[i]));

  // P
  features.emplace_back(std::move(subnode_pron_feature));

  // Code point category features (see char_category.h)
  //
  // C0 - category of the first code point of the node
  // C-1 - category of the last code point of the node
  // L1C-1 - category of the last code point of the previous node
  // R1C0 - category of the first code point of the next node
  //
  // The features are:
  // C0, C0_L1C-1, C-1_R1C0
  const auto& char_categories = lattice->text_analysis().char_categories;
  const auto surface_begin_index = node->begin();
  std::optional<std::string> c0, cm1, ch0, chm1;
  if (surface_begin_index < node->end()) {
    c0 = absl::StrCat("C0:", char_categories.slice(surface_begin_index,
                                                   surface_begin_index + 1));
    ch0 = absl::StrCat(
        "CH0:", lattice->slice(surface_begin_index, surface_begin_index + 1));

    cm1 = absl::StrCat("C-1:",
                       char_categories.slice(node->end() - 1, node->end()));
    chm1 = absl::StrCat("CH-1:", lattice->slice(node->end() - 1, node->end()));
    features.emplace_back(*c0);
    features.emplace_back(absl::StrCat(*c0, "_", nm_feature));
    features.emplace_back(absl::StrCat(*cm1, "_", nm_feature));
  }
  // WC: Code point of the current node
  features.emplace_back(
      absl::StrCat("WC:", char_categories.slice(node->begin(), node->end())));

  // L1
  std::optional<std::string> l1_cm1, l1_chm1;
  if (index > 0) {
    const JapaneseNodeMecari* prev = nodes[index - 1];
    const auto prev_surface_begin_index =
        lattice->SkipWhitespaces(prev->begin());
    if (prev_surface_begin_index < prev->end()) {
      l1_cm1 = absl::StrCat(
          "L1C-1:", char_categories.slice(prev->end() - 1, prev->end()));
      l1_chm1 =
          absl::StrCat("L1CH-1:", lattice->slice(prev->end() - 1, prev->end()));
    }
    // WL1C
    features.emplace_back(absl::StrCat(
        "WL1C:", char_categories.slice(prev_surface_begin_index, prev->end())));
  }

  // L1C-1_C0
  if (c0.has_value() && l1_cm1.has_value()) {
    features.emplace_back(absl::StrCat(*l1_cm1, "_", *c0));
    features.emplace_back(absl::StrCat(*l1_cm1, "_", node_surface_feature));
  }

  // L1CH-1_CH0, L1CH-1
  if (ch0.has_value() && l1_chm1.has_value()) {
    features.emplace_back(absl::StrCat(*l1_chm1, "_", *ch0));
    features.emplace_back(*l1_chm1);
  }

  std::optional<std::string> r1_ch0, r1_c0;
  if (index + 1 < nodes.size()) {
    const JapaneseNodeMecari* next = nodes[index + 1];
    const auto next_surface_begin_index =
        lattice->SkipWhitespaces(next->begin());
    if (next_surface_begin_index < next->end()) {
      r1_c0 = absl::StrCat("R1C0:",
                           char_categories.slice(next_surface_begin_index,
                                                 next_surface_begin_index + 1));
      r1_ch0 =
          absl::StrCat("R1CH0:", lattice->slice(next_surface_begin_index,
                                                next_surface_begin_index + 1));
    }
    // WR1C
    features.emplace_back(absl::StrCat(
        "WR1C:", char_categories.slice(next_surface_begin_index, next->end())));
  }

  // CH-1_R1CH0. R1CH0
  if (chm1.has_value() && r1_ch0.has_value()) {
    features.emplace_back(absl::StrCat(*chm1, "_", *r1_ch0));
    features.emplace_back(*r1_ch0);
  }

  // C0_R1C0
  if (c0.has_value() && r1_c0.has_value()) {
    features.emplace_back(absl::StrCat(*c0, "_", *r1_c0));
    features.emplace_back(absl::StrCat(node_surface_feature, "_", *r1_c0));
  }

  // R2
  std::optional<std::string> r2_c0, r2_ch0;
  if (index + 2 < nodes.size()) {
    const JapaneseNodeMecari* next = nodes[index + 2];
    const auto next_surface_begin_index =
        lattice->SkipWhitespaces(next->begin());
    if (next_surface_begin_index < next->end()) {
      r2_c0 = absl::StrCat("R2C0:",
                           char_categories.slice(next_surface_begin_index,
                                                 next_surface_begin_index + 1));
      r2_ch0 =
          absl::StrCat("R2CH0:", lattice->slice(next_surface_begin_index,
                                                next_surface_begin_index + 1));
    }
  }

  // C0_R2C0
  if (c0.has_value() && r2_c0.has_value())
    features.emplace_back(absl::StrCat(*c0, "_", *r2_c0));

  // R1C0_R2C0, W_R2C0
  if (r1_c0.has_value() && r2_c0.has_value()) {
    features.emplace_back(absl::StrCat(*r1_c0, "_", *r2_c0));
    features.emplace_back(absl::StrCat(right_surface_features[0], "_", *r2_c0));
  }

  return features;
}

char* AppendUint(char* p, size_t v) {
  if (v < 10) {
    *p++ = static_cast<char>('0' + v);
    return p;
  }
  if (v < 100) {
    *p++ = static_cast<char>('0' + (v / 10));
    *p++ = static_cast<char>('0' + (v % 10));
    return p;
  }
  if (v < 1000) {
    *p++ = static_cast<char>('0' + (v / 100));
    *p++ = static_cast<char>('0' + ((v / 10) % 10));
    *p++ = static_cast<char>('0' + (v % 10));
    return p;
  }
  char tmp[24];
  int len = 0;
  while (v > 0) {
    tmp[len++] = static_cast<char>('0' + (v % 10));
    v /= 10;
  }
  while (len > 0) {
    *p++ = tmp[--len];
  }
  return p;
}

absl::string_view FormatStateTransitionFeature(char (&buf)[64],
                                               JapaneseAccentState from_state,
                                               JapaneseAccentState to_state) {
  char* p = buf;
  p = AppendUint(p, from_state.id());
  *p++ = ':';
  p = AppendUint(p, to_state.id());
  return absl::string_view(buf, p - buf);
}

absl::string_view FormatMoraStateTransitionFeature(
    char (&buf)[64], size_t from_mora_count, JapaneseAccentState from_state,
    size_t to_mora_count, JapaneseAccentState to_state) {
  char* p = buf;
  p = AppendUint(p, from_mora_count);
  *p++ = '/';
  p = AppendUint(p, from_state.id());
  *p++ = ':';
  p = AppendUint(p, to_mora_count);
  *p++ = '/';
  p = AppendUint(p, to_state.id());
  return absl::string_view(buf, p - buf);
}

absl::string_view FormatLexAccentTransitionFeature(
    char (&buf)[64], size_t from_mora_count, uint8_t lex_accent_from,
    JapaneseAccentState from_state, size_t to_mora_count, uint8_t lex_accent_to,
    JapaneseAccentState to_state) {
  char* p = buf;
  p = AppendUint(p, from_mora_count);
  *p++ = '/';
  p = AppendUint(p, lex_accent_from);
  *p++ = '/';
  p = AppendUint(p, from_state.id());
  *p++ = ':';
  p = AppendUint(p, to_mora_count);
  *p++ = '/';
  p = AppendUint(p, lex_accent_to);
  *p++ = '/';
  p = AppendUint(p, to_state.id());
  return absl::string_view(buf, p - buf);
}

constexpr size_t kMaxCachedMoras = 7;
constexpr size_t kMaxCachedLexMoras = 5;

// In the mora-state cache (Features 1 & 2), each `mora_count` has its regular
// states plus `AfterDownPitch()` and `Null()`.
constexpr size_t NumCachedMoraStatesForMoraCount(size_t mora_count) {
  return JapaneseAccentState::NumRegularStatesForMoraCount(mora_count) + 2;
}

constexpr std::array<int, kMaxCachedMoras + 2>
MakeCachedMoraStateBaseOffsets() {
  std::array<int, kMaxCachedMoras + 2> offsets = {};
  int sum = 0;
  for (size_t m = 0; m <= kMaxCachedMoras; ++m) {
    offsets[m] = sum;
    sum += static_cast<int>(NumCachedMoraStatesForMoraCount(m));
  }
  offsets[kMaxCachedMoras + 1] = sum;
  return offsets;
}

constexpr auto kCachedMoraStateBaseOffsets = MakeCachedMoraStateBaseOffsets();
constexpr size_t kNumCachedMoraStates =
    kCachedMoraStateBaseOffsets[kMaxCachedMoras + 1];

// In the lexical cache (Feature 3), each (mora_count, lex_accent) pair has
// its regular states plus `AfterDownPitch()`.
constexpr size_t NumCachedLexStatesForMoraCount(size_t mora_count) {
  return JapaneseAccentState::NumRegularStatesForMoraCount(mora_count) + 1;
}

// Lexical accent type in [0, mora_count] has `mora_count + 1` values.
constexpr size_t NumCachedLexMoraStatesForMoraCount(size_t mora_count) {
  return (mora_count + 1) * NumCachedLexStatesForMoraCount(mora_count);
}

constexpr std::array<int, kMaxCachedLexMoras + 2>
MakeCachedLexMoraStateBaseOffsets() {
  std::array<int, kMaxCachedLexMoras + 2> offsets = {};
  int sum = 0;
  for (size_t m = 1; m <= kMaxCachedLexMoras; ++m) {
    offsets[m] = sum;
    sum += static_cast<int>(NumCachedLexMoraStatesForMoraCount(m));
  }
  offsets[kMaxCachedLexMoras + 1] = sum;
  return offsets;
}

constexpr auto kCachedLexMoraStateBaseOffsets =
    MakeCachedLexMoraStateBaseOffsets();
constexpr size_t kNumCachedLexMoraStates =
    kCachedLexMoraStateBaseOffsets[kMaxCachedLexMoras + 1];

constexpr size_t kNumCachedUniqueStates =
    NumCachedMoraStatesForMoraCount(kMaxCachedMoras);

constexpr int GetCachedUniqueStateIndex(JapaneseAccentState state) {
  constexpr size_t kMaxRegular =
      JapaneseAccentState::NumRegularStatesForMoraCount(kMaxCachedMoras);
  if (state.id() < kMaxRegular) return state.id();
  if (state.is_after_down_pitch()) {
    return static_cast<int>(kMaxRegular);
  }
  if (state.is_null()) {
    return static_cast<int>(kMaxRegular) + 1;
  }
  return -1;
}

constexpr std::array<JapaneseAccentState, kNumCachedUniqueStates>
MakeCachedUniqueStates() {
  std::array<JapaneseAccentState, kNumCachedUniqueStates> states = {};
  constexpr size_t kMaxRegular =
      JapaneseAccentState::NumRegularStatesForMoraCount(kMaxCachedMoras);
  for (size_t s = 0; s < kMaxRegular; ++s) {
    states[s] = JapaneseAccentState(static_cast<uint8_t>(s));
  }
  states[kMaxRegular] = JapaneseAccentState::AfterDownPitch();
  states[kMaxRegular + 1] = JapaneseAccentState::Null();
  return states;
}

constexpr int GetCachedMoraStateIndex(size_t mora_count,
                                      JapaneseAccentState state) {
  if (mora_count > kMaxCachedMoras) return -1;
  const int base = kCachedMoraStateBaseOffsets[mora_count];
  const size_t num_regular =
      JapaneseAccentState::NumRegularStatesForMoraCount(mora_count);
  if (state.id() < num_regular) return base + state.id();
  if (state.is_after_down_pitch()) {
    return base + static_cast<int>(num_regular);
  }
  if (state.is_null()) {
    return base + static_cast<int>(num_regular) + 1;
  }
  return -1;
}

constexpr int GetCachedLexMoraStateIndex(size_t mora_count, uint8_t lex_accent,
                                         JapaneseAccentState state) {
  if (mora_count < 1 || mora_count > kMaxCachedLexMoras ||
      lex_accent > mora_count) {
    return -1;
  }
  const size_t num_regular =
      JapaneseAccentState::NumRegularStatesForMoraCount(mora_count);
  int local_state = -1;
  if (state.id() < num_regular) {
    local_state = state.id();
  } else if (state.is_after_down_pitch()) {
    local_state = static_cast<int>(num_regular);
  } else {
    return -1;
  }
  const int num_states =
      static_cast<int>(NumCachedLexStatesForMoraCount(mora_count));
  return kCachedLexMoraStateBaseOffsets[mora_count] + lex_accent * num_states +
         local_state;
}

struct CachedMoraState {
  size_t mora;
  JapaneseAccentState state;
  int unique_state_idx;
};

constexpr std::array<CachedMoraState, kNumCachedMoraStates>
MakeCachedMoraStates() {
  std::array<CachedMoraState, kNumCachedMoraStates> states = {};
  for (size_t m = 0; m <= kMaxCachedMoras; ++m) {
    for (JapaneseAccentState s : MakeCachedUniqueStates()) {
      const int idx = GetCachedMoraStateIndex(m, s);
      if (idx >= 0) {
        states[idx] = {m, s, GetCachedUniqueStateIndex(s)};
      }
    }
  }
  return states;
}

struct CachedLexMoraState {
  size_t mora;
  uint8_t lex;
  JapaneseAccentState state;
};

constexpr std::array<CachedLexMoraState, kNumCachedLexMoraStates>
MakeCachedLexMoraStates() {
  static_assert(kMaxCachedLexMoras <= kMaxCachedMoras);
  std::array<CachedLexMoraState, kNumCachedLexMoraStates> states = {};
  for (size_t m = 1; m <= kMaxCachedLexMoras; ++m) {
    for (uint8_t lex = 0; lex <= m; ++lex) {
      for (JapaneseAccentState s : MakeCachedUniqueStates()) {
        const int idx = GetCachedLexMoraStateIndex(m, lex, s);
        if (idx >= 0) {
          states[idx] = {m, lex, s};
        }
      }
    }
  }
  return states;
}

}  // namespace

struct JapaneseAccentFeatureExtractor::EdgeWeightCache {
  float mora_state_weights[kNumCachedMoraStates][kNumCachedMoraStates];
  float lex_mora_state_weights[kNumCachedLexMoraStates]
                              [kNumCachedLexMoraStates];
};

JapaneseAccentFeatureExtractor::JapaneseAccentFeatureExtractor() = default;

JapaneseAccentFeatureExtractor::JapaneseAccentFeatureExtractor(
    JapaneseAccentFeatureExtractor&& other) noexcept
    : owned_feature_indexer_(std::move(other.owned_feature_indexer_)),
      feature_indexer_(other.feature_indexer_),
      config_(other.config_),
      suffix_word_verbalizer_(other.suffix_word_verbalizer_),
      edge_weight_cache_(std::move(other.edge_weight_cache_)),
      status_(std::move(other.status_)),
      collect_only_(other.collect_only_),
      keys_validated_(other.keys_validated_) {
  if (owned_feature_indexer_ != nullptr)
    feature_indexer_ = owned_feature_indexer_.get();
}

JapaneseAccentFeatureExtractor::JapaneseAccentFeatureExtractor(
    const JapaneseAccentFeatureExtractorData* data,
    const counter_suffix::SuffixWordVerbalizer* suffix_word_verbalizer)
    : owned_feature_indexer_(
          data != nullptr && data->indexer() != nullptr
              ? subako_nlp::FeatureIndexer::New(data->indexer())
              : nullptr),
      feature_indexer_(owned_feature_indexer_.get()),
      config_(data != nullptr ? data->config() : nullptr),
      suffix_word_verbalizer_(suffix_word_verbalizer) {
  if (owned_feature_indexer_ == nullptr) {
    status_ = absl::InvalidArgumentError(
        "JapaneseAccentFeatureExtractor is missing feature_indexer.");
    return;
  }
  if (config_ == nullptr) {
    status_ = absl::InvalidArgumentError(
        "JapaneseAccentFeatureExtractor is missing config.");
    return;
  }
  if (!owned_feature_indexer_->status().ok()) {
    status_ = owned_feature_indexer_->status();
    return;
  }
  if (config_->version() >= kLatestVersion) {
    // Validate Elias-Fano keys before BuildEdgeWeightCache() queries the
    // indexer.
    status_ = owned_feature_indexer_->Validate();
    if (!status_.ok()) return;
    keys_validated_ = true;
    edge_weight_cache_ = BuildEdgeWeightCache();
  }
}

absl::Status JapaneseAccentFeatureExtractor::Validate() const {
  ABSL_RETURN_IF_ERROR(status());
  if (keys_validated_) return absl::OkStatus();
  return feature_indexer_->Validate();
}

JapaneseAccentFeatureExtractor::JapaneseAccentFeatureExtractor(
    const subako_nlp::BaseFeatureIndexer* feature_indexer,
    const JapaneseAccentFeatureExtractorConfig* config,
    const counter_suffix::SuffixWordVerbalizer* suffix_word_verbalizer)
    : feature_indexer_(feature_indexer),
      config_(config),
      suffix_word_verbalizer_(suffix_word_verbalizer) {}

JapaneseAccentFeatureExtractor::~JapaneseAccentFeatureExtractor() = default;

void JapaneseAccentFeatureExtractor::set_feature_indexer(
    const subako_nlp::BaseFeatureIndexer* indexer) {
  feature_indexer_ = indexer;
  owned_feature_indexer_ = nullptr;
  edge_weight_cache_.reset();
  keys_validated_ = false;
}

void JapaneseAccentFeatureExtractor::ExtractEdgeFeatures(
    const BaseJapaneseSubNode& from_subnode, JapaneseAccentState from_state,
    const BaseJapaneseSubNode& to_subnode, JapaneseAccentState to_state,
    EdgeFeatures& edge_features) {
  edge_features.clear();

  const size_t from_mora_count = LengthInMora(from_subnode.pron());
  const size_t to_mora_count = LengthInMora(to_subnode.pron());

  char buf[64];
  // 1. State transition feature.
  edge_features.emplace_back(
      FormatStateTransitionFeature(buf, from_state, to_state));

  // 2. Mora length + state transition feature.
  edge_features.emplace_back(FormatMoraStateTransitionFeature(
      buf, from_mora_count, from_state, to_mora_count, to_state));

  // 3. Dictionary lexical accent compatibility feature.
  for (const uint8_t lex_accent_from : from_subnode.lex_accent_type()) {
    for (const uint8_t lex_accent_to : to_subnode.lex_accent_type()) {
      edge_features.emplace_back(FormatLexAccentTransitionFeature(
          buf, from_mora_count, lex_accent_from, from_state, to_mora_count,
          lex_accent_to, to_state));
    }
  }
}

float JapaneseAccentFeatureExtractor::ScoreFeature(
    absl::string_view key) const {
  const auto tid = feature_indexer_->id(key);
  if (tid != subako_nlp::IndexedFloatFeature::kInvalidIndex) {
    return feature_indexer_->GetWeight(tid);
  }
  return 0.0f;
}

std::unique_ptr<JapaneseAccentFeatureExtractor::EdgeWeightCache>
JapaneseAccentFeatureExtractor::BuildEdgeWeightCache() const {
  if (owned_feature_indexer_ == nullptr ||
      !owned_feature_indexer_->status().ok() || config_ == nullptr ||
      config_->version() < kLatestVersion) {
    return nullptr;
  }
  auto cache = std::make_unique<EdgeWeightCache>();

  static constexpr auto kUniqueStates = MakeCachedUniqueStates();
  float state_trans_weights[kNumCachedUniqueStates][kNumCachedUniqueStates];
  char buf[64];
  for (size_t i = 0; i < kUniqueStates.size(); ++i) {
    for (size_t j = 0; j < kUniqueStates.size(); ++j) {
      state_trans_weights[i][j] = ScoreFeature(FormatStateTransitionFeature(
          buf, kUniqueStates[i], kUniqueStates[j]));
    }
  }

  static constexpr auto kMoraStates = MakeCachedMoraStates();
  for (size_t i = 0; i < kMoraStates.size(); ++i) {
    const auto& from = kMoraStates[i];
    for (size_t j = 0; j < kMoraStates.size(); ++j) {
      const auto& to = kMoraStates[j];
      cache->mora_state_weights[i][j] =
          state_trans_weights[from.unique_state_idx][to.unique_state_idx] +
          ScoreFeature(FormatMoraStateTransitionFeature(
              buf, from.mora, from.state, to.mora, to.state));
    }
  }

  static constexpr auto kLexStates = MakeCachedLexMoraStates();
  for (size_t i = 0; i < kLexStates.size(); ++i) {
    const auto& from = kLexStates[i];
    for (size_t j = 0; j < kLexStates.size(); ++j) {
      const auto& to = kLexStates[j];
      cache->lex_mora_state_weights[i][j] =
          ScoreFeature(FormatLexAccentTransitionFeature(
              buf, from.mora, from.lex, from.state, to.mora, to.lex, to.state));
    }
  }

  return cache;
}

float JapaneseAccentFeatureExtractor::ScoreEdge(
    const BaseJapaneseSubNode& from_subnode, size_t from_mora_count,
    JapaneseAccentState from_state, const BaseJapaneseSubNode& to_subnode,
    size_t to_mora_count, JapaneseAccentState to_state) const {
  char buf[64];
  float score = 0.0f;
  const int from_idx =
      edge_weight_cache_ != nullptr
          ? GetCachedMoraStateIndex(from_mora_count, from_state)
          : -1;
  const int to_idx =
      from_idx >= 0 ? GetCachedMoraStateIndex(to_mora_count, to_state) : -1;
  if (from_idx >= 0 && to_idx >= 0) {
    score = edge_weight_cache_->mora_state_weights[from_idx][to_idx];
  } else {
    score =
        ScoreFeature(FormatStateTransitionFeature(buf, from_state, to_state)) +
        ScoreFeature(FormatMoraStateTransitionFeature(
            buf, from_mora_count, from_state, to_mora_count, to_state));
  }

  if (from_subnode.lex_accent_type().empty() ||
      to_subnode.lex_accent_type().empty()) {
    return score;
  }

  for (const uint8_t lex_accent_from : from_subnode.lex_accent_type()) {
    const int lex_from_idx =
        edge_weight_cache_ != nullptr
            ? GetCachedLexMoraStateIndex(from_mora_count, lex_accent_from,
                                         from_state)
            : -1;
    for (const uint8_t lex_accent_to : to_subnode.lex_accent_type()) {
      const int lex_to_idx = lex_from_idx >= 0
                                 ? GetCachedLexMoraStateIndex(
                                       to_mora_count, lex_accent_to, to_state)
                                 : -1;
      if (lex_from_idx >= 0 && lex_to_idx >= 0) {
        score += edge_weight_cache_
                     ->lex_mora_state_weights[lex_from_idx][lex_to_idx];
      } else {
        score += ScoreFeature(FormatLexAccentTransitionFeature(
            buf, from_mora_count, lex_accent_from, from_state, to_mora_count,
            lex_accent_to, to_state));
      }
    }
  }

  return score;
}

absl::Status JapaneseAccentFeatureExtractor::InitFeatureVectors(
    absl::Span<const absl::string_view> moras,
    JapaneseAccentPhraseBeginRule begin_rule, JapaneseLatticeMecari* lattice,
    JapaneseNodeMecari::value_type* subnode) {
  const int num_moras = moras.size();
  if (subnode->accent_label == nullptr) {
    subnode->accent_label = lattice->mutable_allocator()->New<AccentLabel>();
  } else if (subnode->accent_label->has_oracle_accent()) {
    if (subnode->accent_label->oracle_type() > num_moras) {
      return absl::InvalidArgumentError(absl::StrCat(
          "oracle accent type (", subnode->accent_label->oracle_type(),
          ") is greater than the number of moras (", num_moras, ")"));
    }
  }

  auto* accent_label = subnode->accent_label;
  auto& feature_vectors = *accent_label->mutable_feature_vectors();
  const std::size_t new_size = 2 * (num_moras + 1);

  const auto is_allowed = [moras, begin_rule](std::uint8_t i) -> bool {
    switch (begin_rule) {
      case JapaneseAccentPhraseBeginRule::kAny:
        break;
      case JapaneseAccentPhraseBeginRule::kRequired:
        if (!DecodeAccentPhraseStart(i)) return false;
        break;
      case JapaneseAccentPhraseBeginRule::kForbidden:
        if (DecodeAccentPhraseStart(i)) return false;
        break;
    }
    const std::uint8_t down_pitch = DecodeAccentDownPitch(i);
    return down_pitch == 0 || IsPossibleDownPitchMora(moras[down_pitch - 1]);
  };

  feature_vectors.resize(new_size);
  for (std::size_t i = 0; i < new_size; ++i) {
    feature_vectors[i] = is_allowed(i)
                             ? AllowedSentinelSpan()
                             : absl::Span<subako_nlp::IndexedFloatFeature>();
  }

  if (!lattice->is_debug()) return absl::OkStatus();
  auto* debug = accent_label->allocate_debug();
  auto& dfeature_vectors = debug->debug_feature_vectors;
  const std::size_t prev_dsize = dfeature_vectors.size();
  const std::size_t rem_dsize = std::min(prev_dsize, new_size);
  dfeature_vectors.resize(new_size);
  for (std::size_t i = 0; i < rem_dsize; ++i) {
    dfeature_vectors[i].clear();
  }
  return absl::OkStatus();
}

absl::Status JapaneseAccentFeatureExtractor::PopulateAccentLabelFeatures(
    JapaneseLatticeMecari* lattice,
    const std::vector<JapaneseNodeMecari*>& nodes) const {
  JapaneseAccentPhraseBeginRuleIterator begin_rule_iterator;
  std::string key_buf;
  key_buf.reserve(128);
  std::size_t question_node_index = QuestionNodeIndex(nodes);
  for (std::size_t i = 0; i < nodes.size(); ++i) {
    ABSL_RETURN_IF_ERROR(
        PopulateNodeAccentLabelFeatures(lattice, nodes, i, question_node_index,
                                        &begin_rule_iterator, &key_buf));
  }
  return absl::OkStatus();
}

absl::Status JapaneseAccentFeatureExtractor::PopulateNodeAccentLabelFeatures(
    JapaneseLatticeMecari* lattice,
    const std::vector<JapaneseNodeMecari*>& nodes, std::size_t index,
    std::size_t question_node_index,
    JapaneseAccentPhraseBeginRuleIterator* begin_rule_iterator,
    std::string* key_buf) const {
  // We re-use a key string buffer for all nodes for performance.
  auto& key = *key_buf;
  JapaneseNodeMecari* node = nodes[index];
  auto* allocator = lattice->mutable_allocator();
  absl::InlinedVector<subako_nlp::IndexedFloatFeature, 128> fvec_buf;

  for (std::size_t subnode_index = 0; subnode_index < node->subnodes.size();
       ++subnode_index) {
    auto& subnode = node->subnodes[subnode_index];
    const JapaneseAccentPhraseBeginRule begin_rule =
        begin_rule_iterator->Advance(subnode.pron());
    if (!ShouldConsiderPitchAccent(subnode.pron())) continue;

    const std::vector<absl::string_view> moras = SplitIntoMoras(subnode.pron());
    if (moras.empty()) continue;
    const int num_moras = moras.size();

    ABSL_RETURN_IF_ERROR(
        InitFeatureVectors(moras, begin_rule, lattice, &subnode))
        << "\nin [" << node->DebugString() << "] (subnode " << subnode_index
        << ")";
    if (!subnode.accent_label->has_nonnull_feature_vectors()) continue;

    ABSL_ASSIGN_OR_RETURN(
        const auto features,
        GetAccentLabelFeatures(config_->version(), suffix_word_verbalizer_,
                               lattice, nodes, index, subnode_index, moras,
                               question_node_index));
    subako_nlp::DebugFeatureVector* dfvec = nullptr;

    const std::size_t num_feature_vectors =
        subnode.accent_label->feature_vectors_size();
    for (std::size_t i = 0; i < num_feature_vectors; ++i) {
      if (!subnode.accent_label->is_allowed(i)) continue;  // Illegal accent
      if (lattice->is_debug() && subnode.accent_label->has_debug()) {
        dfvec =
            &subnode.accent_label->mutable_debug()->debug_feature_vectors[i];
      }
      fvec_buf.clear();

      const bool accent_phrase_begin = DecodeAccentPhraseStart(i);
      const int down_pitch_pos = DecodeAccentDownPitch(i);
      for (const std::string& feature : features) {
        key.clear();
        absl::StrAppend(&key, "AL:", accent_phrase_begin ? "^" : "",
                        down_pitch_pos == 0 ? down_pitch_pos
                                            : down_pitch_pos - num_moras - 1,
                        ":", feature);
        const auto id = feature_indexer_->id(key);
        if (id != subako_nlp::IndexedFloatFeature::kInvalidIndex) {
          const float w = 1.0;
          if (!collect_only_) {
            fvec_buf.push_back({id, w});
          }
          if (dfvec != nullptr) {
            dfvec->emplace_back(subako_nlp::DebugFeature{key, w, id, 0});
          }
        }
      }

      if (!collect_only_) {
        const size_t n = fvec_buf.size();
        if (n == 0) {
          subnode.accent_label->set_feature_vector(i, AllowedSentinelSpan());
        } else {
          ABSL_ASSIGN_OR_RETURN(
              auto* features_alloc,
              allocator->New<subako_nlp::IndexedFloatFeature>(n));
          std::memcpy(features_alloc, fvec_buf.data(),
                      n * sizeof(subako_nlp::IndexedFloatFeature));
          subnode.accent_label->set_feature_vector(
              i, absl::MakeSpan(features_alloc, n));
        }
      }
    }
  }
  return absl::OkStatus();
}

}  // namespace mecari
