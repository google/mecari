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

#include "mecari/importers/make_mecab_unidic_model.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "absl/algorithm/container.h"
#include "absl/container/flat_hash_set.h"
#include "absl/log/log.h"
#include "absl/status/status.h"
#include "absl/status/status_builder.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/match.h"
#include "absl/strings/numbers.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/str_join.h"
#include "absl/strings/string_view.h"
#include "gloop/util/csv/parser.h"
#include "gloop/util/status/ret_check.h"
#include "mecari/corpus.pb.h"
#include "mecari/filesystem.h"
#include "mecari/importers/dictionary_exclude.h"
#include "mecari/importers/import.h"
#include "mecari/io.h"
#include "mecari/lexicon/builder/japanese_dictionary_builder.h"
#include "mecari/lexicon/dictionary_prune.h"
#include "mecari/mecab_mozc/transition_matrix_build_from_mecab.h"
#include "mecari/pron_converter/pron_aligner_data.h"
#include "mecari/pron_type.h"
#include "mecari/proto_util.h"
#include "mecari/special_prons.h"

namespace mecari {

namespace {

const std::array<absl::string_view, 3> kPossibleMatrixDefFiles = {
    "matrix.bin", "matrix.bin.xz", "matrix.def"};

struct DefaultMecabAttributes {
  std::uint32_t lid = 0;
  std::uint32_t rid = 0;
  std::int32_t cost = 0;
};

struct UnkDefaultMecabAttributes {
  DefaultMecabAttributes regular;       // KATAKANA 名詞,普通名詞,一般
  DefaultMecabAttributes special_pron;  // DEFAULT 補助記号,一般
  DefaultMecabAttributes sahen;         // KATAKANA 名詞,普通名詞,サ変可能
  DefaultMecabAttributes proper_noun;   // KATAKANA 名詞,固有名詞,一般
  DefaultMecabAttributes person_name;   // KATAKANA 名詞,固有名詞,人名
  DefaultMecabAttributes place_name;    // KATAKANA 名詞,固有名詞,地名
  DefaultMecabAttributes organization;  // KATAKANA 名詞,固有名詞,組織名
  DefaultMecabAttributes numeric;       // NUMERIC 名詞,数詞
  DefaultMecabAttributes interjection;  // KATAKANA 感動詞,一般
};

absl::StatusOr<std::string> FindMatrixDefFile(absl::string_view unidic_dir) {
  for (absl::string_view file : kPossibleMatrixDefFiles) {
    const std::string path = absl::StrCat(unidic_dir, "/", file);
    if (filesystem::Exists(path).value_or(false)) return path;
  }
  return absl::StatusBuilder(absl::StatusCode::kNotFound)
         << "Matrix definition file (one of: "
         << absl::StrJoin(kPossibleMatrixDefFiles, ", ")
         << ") not found or access denied in " << unidic_dir;
}

absl::StatusOr<DefaultMecabAttributes> ParseUnkAttributes(
    const std::vector<std::string>& w) {
  RET_CHECK_GE(w.size(), 4);
  DefaultMecabAttributes attrs;
  RET_CHECK(absl::SimpleAtoi(w[1], &attrs.lid));
  RET_CHECK(absl::SimpleAtoi(w[2], &attrs.rid));
  RET_CHECK(absl::SimpleAtoi(w[3], &attrs.cost));
  return attrs;
}

absl::StatusOr<UnkDefaultMecabAttributes> ReadDefaultMecabAttributes(
    absl::string_view unk_def_file) {
  ABSL_ASSIGN_OR_RETURN(std::unique_ptr<filesystem::ReadableFile> input,
                        filesystem::NewReadableFile(unk_def_file));
  std::optional<DefaultMecabAttributes> regular;
  std::optional<DefaultMecabAttributes> special_pron;
  std::optional<DefaultMecabAttributes> sahen;
  std::optional<DefaultMecabAttributes> proper_noun;
  std::optional<DefaultMecabAttributes> person_name;
  std::optional<DefaultMecabAttributes> place_name;
  std::optional<DefaultMecabAttributes> organization;
  std::optional<DefaultMecabAttributes> numeric;
  std::optional<DefaultMecabAttributes> interjection;

  std::string line;
  while (true) {
    ABSL_ASSIGN_OR_RETURN(const bool has_line, input->ReadLine(line));
    if (!has_line) break;
    while (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty()) continue;
    const auto w = util::csv::ParseLine(line).fields();
    RET_CHECK_GE(w.size(), 4);

    if (!special_pron.has_value() && w[0] == "DEFAULT") {
      ABSL_ASSIGN_OR_RETURN(special_pron, ParseUnkAttributes(w));
    } else if (!numeric.has_value() && w[0] == "NUMERIC" && w.size() >= 6 &&
               w[4] == "名詞" && w[5] == "数詞") {
      ABSL_ASSIGN_OR_RETURN(numeric, ParseUnkAttributes(w));
    } else if (w[0] == "KATAKANA" && w.size() >= 7) {
      if (!regular.has_value() && w[4] == "名詞" && w[5] == "普通名詞" &&
          w[6] == "一般") {
        ABSL_ASSIGN_OR_RETURN(regular, ParseUnkAttributes(w));
      } else if (!sahen.has_value() && w[4] == "名詞" && w[5] == "普通名詞" &&
                 w[6] == "サ変可能") {
        ABSL_ASSIGN_OR_RETURN(sahen, ParseUnkAttributes(w));
      } else if (!proper_noun.has_value() && w[4] == "名詞" &&
                 w[5] == "固有名詞" && w[6] == "一般") {
        ABSL_ASSIGN_OR_RETURN(proper_noun, ParseUnkAttributes(w));
      } else if (!person_name.has_value() && w[4] == "名詞" &&
                 w[5] == "固有名詞" && w[6] == "人名") {
        ABSL_ASSIGN_OR_RETURN(person_name, ParseUnkAttributes(w));
      } else if (!place_name.has_value() && w[4] == "名詞" &&
                 w[5] == "固有名詞" && w[6] == "地名") {
        ABSL_ASSIGN_OR_RETURN(place_name, ParseUnkAttributes(w));
      } else if (!organization.has_value() && w[4] == "名詞" &&
                 w[5] == "固有名詞" && w[6] == "組織名") {
        ABSL_ASSIGN_OR_RETURN(organization, ParseUnkAttributes(w));
      } else if (!interjection.has_value() && w[4] == "感動詞" &&
                 w[5] == "一般") {
        ABSL_ASSIGN_OR_RETURN(interjection, ParseUnkAttributes(w));
      }
    }
  }

  if (!regular.has_value()) {
    if (!sahen.has_value()) {
      return absl::StatusBuilder(absl::StatusCode::kInvalidArgument)
             << "KATAKANA 名詞,普通名詞 entry not found in " << unk_def_file;
    }
    regular = sahen;
  }

  const DefaultMecabAttributes& fallback = *regular;
  return UnkDefaultMecabAttributes{
      .regular = fallback,
      .special_pron = special_pron.value_or(fallback),
      .sahen = sahen.value_or(fallback),
      .proper_noun = proper_noun.value_or(fallback),
      .person_name = person_name.value_or(fallback),
      .place_name = place_name.value_or(fallback),
      .organization = organization.value_or(fallback),
      .numeric = numeric.value_or(fallback),
      .interjection = interjection.value_or(fallback),
  };
}

bool IsSpecialPronToken(const Token& token) {
  return !token.pron_parts().empty() &&
         absl::c_all_of(token.pron_parts(), [](const Token::PronPart& part) {
           return IsSpecialPron(part.pron());
         });
}

// Returns true for Mozc / IPADic-schema entries whose lid/rid/cost are in
// Mozc's ID and cost space rather than UniDic's.
bool IsMozcEntry(const Token& entry) {
  if (absl::StartsWith(entry.summary(), "mozc:")) return true;
  // IPADic/Mozc POS tags have 7 comma-separated fields (6 commas) per side
  // (optionally pipe-joined as left_pos|right_pos), whereas UniDic POS tags
  // have at most 6 fields (5 commas).
  const absl::string_view pos = entry.pos();
  const absl::string_view left_pos = pos.substr(0, pos.find('|'));
  return absl::c_count(left_pos, ',') >= 6;
}

const DefaultMecabAttributes& MapMozcPosToUnidic(
    const UnkDefaultMecabAttributes& defaults, absl::string_view pos) {
  if (absl::StartsWith(pos, "名詞,固有名詞,人名")) return defaults.person_name;
  if (absl::StartsWith(pos, "名詞,固有名詞,地域")) return defaults.place_name;
  if (absl::StartsWith(pos, "名詞,固有名詞,組織")) return defaults.organization;
  if (absl::StartsWith(pos, "名詞,固有名詞")) return defaults.proper_noun;
  if (absl::StartsWith(pos, "名詞,サ変接続")) return defaults.sahen;
  if (absl::StartsWith(pos, "名詞,数")) return defaults.numeric;
  if (absl::StartsWith(pos, "感動詞")) return defaults.interjection;
  return defaults.regular;
}

// Removes dictionary entries without attributes when they are also present with
// attributes.
void RemoveDuplicatesWithoutAttributes(TextDictionary& text_dictionary) {
  absl::flat_hash_set<std::string> entries_with_attributes;
  std::vector<std::pair<std::string, int>> entries_without_attributes;

  const auto& entries = text_dictionary.entries();
  for (int i = 0; i < entries.size(); ++i) {
    const auto& entry = entries[i];
    std::string surface_pron = absl::StrCat(
        entry.surface(), "\t",
        absl::StrJoin(entry.pron_parts(), " ",
                      [](std::string* out, const Token::PronPart& part) {
                        out->append(part.pron());
                      }));
    if (entry.lid() != 0 || entry.rid() != 0 || entry.cost() != 0 ||
        entry.keep() || !entry.tags().empty()) {
      entries_with_attributes.insert(std::move(surface_pron));
    } else {
      entries_without_attributes.emplace_back(std::move(surface_pron), i);
    }
  }

  std::vector<int> to_remove;
  for (const auto& it : entries_without_attributes) {
    if (entries_with_attributes.contains(it.first)) {
      to_remove.push_back(it.second);
      LOG(INFO) << "  Removing " << it.first << " from the Mecab dictionary";
    }
  }
  const int num_removed =
      mecari::RemoveAt(text_dictionary.mutable_entries(), to_remove);
  if (num_removed > 0)
    LOG(INFO) << "Removed " << num_removed
              << " dictionary entries without Mecab attributes that are"
                 " duplicates of entries with Mecab attributes";
}

// Normalizes MeCab context IDs and costs into UniDic's ID and cost space:
// 1. Mozc/IPADic entries carry Mozc lid/rid IDs and lower IPADic emission costs
//    that index unrelated POS rows/columns in UniDic's transition matrix and
//    outscore UniDic entries. Remap their lid/rid via unk.def POS categories
//    and calibrate non-negative costs onto UniDic's unk.def scale while
//    preserving negative forced costs (e.g. -32767) and relative Mozc ordering.
// 2. Entries without MeCab context IDs (lid == 0 && rid == 0) would otherwise
//    receive BOS/EOS context IDs (and cost 0 when unset) and hijack
//    tokenization. Assign DEFAULT (補助記号) lid/rid for special-pron entries
//    and KATAKANA (普通名詞,一般) lid/rid for regular entries, preserving any
//    explicit non-zero cost and filling the default cost only when cost == 0.
void NormalizeMecabAttributes(const UnkDefaultMecabAttributes& defaults,
                              TextDictionary& text_dictionary) {
  int num_mozc_remapped = 0;
  int num_regular_default = 0;
  int num_special_default = 0;
  for (Token& entry : *text_dictionary.mutable_entries()) {
    if (IsMozcEntry(entry)) {
      const absl::string_view pos = entry.pos();
      const std::size_t pipe_pos = pos.find('|');
      const absl::string_view left_pos =
          pipe_pos == absl::string_view::npos ? pos : pos.substr(0, pipe_pos);
      const absl::string_view right_pos = pipe_pos == absl::string_view::npos
                                              ? left_pos
                                              : pos.substr(pipe_pos + 1);
      const DefaultMecabAttributes& left_attrs =
          MapMozcPosToUnidic(defaults, left_pos);
      const DefaultMecabAttributes& right_attrs =
          MapMozcPosToUnidic(defaults, right_pos);
      entry.set_lid(left_attrs.lid);
      entry.set_rid(right_attrs.rid);
      if (entry.cost() >= 0) {
        const std::int64_t base_cost =
            (static_cast<std::int64_t>(left_attrs.cost) + right_attrs.cost) / 2;
        const std::int64_t calibrated =
            std::max<std::int64_t>(entry.cost(), base_cost + entry.cost() / 8);
        entry.set_cost(static_cast<std::int32_t>(std::min<std::int64_t>(
            calibrated, std::numeric_limits<std::int16_t>::max())));
      }
      ++num_mozc_remapped;
      continue;
    }

    if (entry.lid() != 0 || entry.rid() != 0) continue;
    const bool is_special = IsSpecialPronToken(entry);
    const DefaultMecabAttributes& attrs =
        is_special ? defaults.special_pron : defaults.regular;
    entry.set_lid(attrs.lid);
    entry.set_rid(attrs.rid);
    if (entry.cost() == 0) {
      entry.set_cost(attrs.cost);
    }
    if (is_special) {
      ++num_special_default;
    } else {
      ++num_regular_default;
    }
  }
  if (num_mozc_remapped > 0 || num_regular_default > 0 ||
      num_special_default > 0) {
    LOG(INFO) << "Normalized MeCab attributes: remapped " << num_mozc_remapped
              << " Mozc/IPADic entries, assigned default lid/rid to "
              << num_regular_default << " regular and " << num_special_default
              << " special-pron entries";
  }
}

}  // namespace

absl::StatusOr<MakeMecabUnidicModelResult> MakeMecabUnidicModel(
    absl::string_view unidic_dir, PronType pron_type,
    absl::string_view dictionary_paths,
    const japanese_pron_aligner::PronAlignerData* pron_aligner_data,
    const import::DictionaryExcludeList* excluded_entries) {
  const std::string unk_def_file = absl::StrCat(unidic_dir, "/unk.def");
  TextDictionary text_dictionary;
  if (dictionary_paths.empty()) {
    ABSL_RETURN_IF_ERROR(import::LoadUnidicDictionary(
        absl::StrCat(unidic_dir, "/lex.csv"), pron_type, &text_dictionary,
        pron_aligner_data, excluded_entries));
  } else {
    ABSL_ASSIGN_OR_RETURN(text_dictionary,
                          io::LoadTextDictionaryFromFile(
                              dictionary_paths, pron_type, pron_aligner_data));
    RemoveDuplicatesWithoutAttributes(text_dictionary);
    ABSL_ASSIGN_OR_RETURN(const UnkDefaultMecabAttributes default_attrs,
                          ReadDefaultMecabAttributes(unk_def_file));
    NormalizeMecabAttributes(default_attrs, text_dictionary);
  }
  ABSL_RETURN_IF_ERROR(CaseFoldDictionary(&text_dictionary));

  MakeMecabUnidicModelResult result;
  {
    ABSL_ASSIGN_OR_RETURN(
        const auto offset,
        JapaneseDictionaryBuilder::Build(text_dictionary, &result.dictionary,
                                         /*populate_mecab_context_info=*/true));
    result.dictionary.Finish(offset);
  }

  {
    ABSL_ASSIGN_OR_RETURN(const std::string matrix_def_file,
                          FindMatrixDefFile(unidic_dir));
    LOG(INFO) << "Loading MeCab UniDic transition matrix from:\n"
              << matrix_def_file;
    ABSL_ASSIGN_OR_RETURN(
        const auto matrix_offset,
        BuildTransitionMatrixFromMeCabFiles(matrix_def_file, unk_def_file,
                                            &result.transition_matrix));
    result.transition_matrix.Finish(matrix_offset);
  }
  return result;
}

}  // namespace mecari
