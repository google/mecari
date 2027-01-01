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

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "absl/algorithm/container.h"
#include "absl/container/flat_hash_map.h"
#include "absl/flags/flag.h"
#include "absl/log/check.h"
#include "absl/log/log.h"
#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/ascii.h"
#include "absl/strings/match.h"
#include "absl/strings/numbers.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/str_join.h"
#include "absl/strings/str_replace.h"
#include "absl/strings/str_split.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "gloop/base/init_google.h"
#include "gloop/base/sysinfo.h"
#include "gloop/thread/fiber/contrib/bounded_bundle/bounded_bundle.h"
#include "gloop/thread/fiber/fiber-options.h"
#include "gloop/thread/fiber/fiber.h"
#include "gloop/thread/fiber/init-domain.h"
#include "gloop/util/status/ret_check.h"
#include "mecari/corpus.pb.h"
#include "mecari/filesystem.h"
#include "mecari/input_normalization.h"
#include "mecari/io.h"
#include "mecari/japanese_analyzer_linear.h"
#include "mecari/japanese_analyzer_linear_resources.h"
#include "mecari/japanese_lattice_mecari.h"
#include "mecari/japanese_model_linear.lite.fbs.h"
#include "mecari/japanese_moras.h"
#include "mecari/japanese_node_mecari.h"
#include "mecari/ltsv.h"
#include "mecari/pron_converter/pron_aligner_data.h"
#include "mecari/pron_converter/pron_aligner_data_file_loader.h"
#include "mecari/pron_converter/pron_converter.h"
#include "mecari/special_prons.h"
#include "mecari/xz_decompress_file.h"
#include "re2/re2.h"

ABSL_FLAG(std::string, mozc_dictionary_dir, "",
          "Mozc dictionary directory with id.def and dictionary*.txt.");
ABSL_FLAG(std::string, mecari_model_path, "",
          "Mecari model path (used to assign lexical accents)");
ABSL_FLAG(std::string, pron_aligner_data_path, "",
          "Pronunciation aligner data path (mecari_pron_aligner.bin).");
ABSL_FLAG(std::string, output, "", "Path to the output LTSV");

namespace mecari {
namespace {

constexpr char kUsage[] = R"(Converts Mozc dictionary to a Mecari dictionary

Adds pronunciations from readings and assigns lexical accents using a Mecari
model.

Usage:
  bazel run -c opt //mecari/importers:convert_mozc_dic_main -- \
    --mozc_dictionary_dir=/path/to/mozc/dictionary/ \
    --mecari_model_path=/path/to/mecari_ja_readings_server.fb.xz \
    --pron_aligner_data_path=/path/to/mecari_pron_aligner.bin \
    --output=/tmp/mozc_dic.ltsv \
    --logtostderr
)";

// Subset of Mozc DictionaryEntry.
struct MozcDictionaryEntry {
 public:
  MozcDictionaryEntry() = default;

  std::string key;
  std::string value;
  int lid;
  int rid;
  int cost;
  std::string label;

  static absl::Status ParseFromLTSVLine(absl::string_view line,
                                        MozcDictionaryEntry* entry) {
    ABSL_ASSIGN_OR_RETURN(io::LTSV ltsv, io::FromLTSVLine(line));
    for (const auto& [key, value] : ltsv) {
      if (key == "key") {
        ABSL_ASSIGN_OR_RETURN(entry->key, NormalizeText(value));
      } else if (key == "value") {
        ABSL_ASSIGN_OR_RETURN(entry->value, NormalizeText(value));
      } else if (key == "label") {
        entry->label = std::string(value);
      } else if (key == "lid") {
        RET_CHECK(absl::SimpleAtoi(value, &entry->lid));
      } else if (key == "rid") {
        RET_CHECK(absl::SimpleAtoi(value, &entry->rid));
      } else if (key == "cost") {
        RET_CHECK(absl::SimpleAtoi(value, &entry->cost));
      }
    }
    return absl::OkStatus();
  }

  static absl::Status ParseFromTSVLine(absl::string_view line,
                                       MozcDictionaryEntry* entry) {
    const std::vector<absl::string_view> w = absl::StrSplit(line, '\t');
    if (w.size() >= 6) {
      entry->label = w[5];
    }

    RET_CHECK_GE(w.size(), 5);
    ABSL_ASSIGN_OR_RETURN(entry->key, NormalizeText(w[0]));
    RET_CHECK(absl::SimpleAtoi(w[1], &entry->cost));
    RET_CHECK(absl::SimpleAtoi(w[2], &entry->lid));
    RET_CHECK(absl::SimpleAtoi(w[3], &entry->rid));
    ABSL_ASSIGN_OR_RETURN(entry->value, NormalizeText(w[4]));

    return absl::OkStatus();
  }

  static absl::StatusOr<MozcDictionaryEntry> CreateFromTSVOrLTSVLine(
      absl::string_view line) {
    MozcDictionaryEntry entry;
    auto ltsv_result = ParseFromLTSVLine(line, &entry);
    if (ltsv_result.ok()) {
      return entry;
    }
    RET_CHECK_OK(ParseFromTSVLine(line, &entry));
    return entry;
  }
};

bool IsValidPron(absl::string_view pron) {
  static const LazyRE2 kValidPronRe = {"^[\\p{Hiragana}ー]+$"};
  return RE2::PartialMatch(pron, *kValidPronRe);
}

bool ContainsJapaneseCharacters(absl::string_view text) {
  static LazyRE2 kRe = {R"([\p{Hiragana}\p{Katakana}\p{Han}ー々])"};
  return RE2::PartialMatch(text, *kRe);
}

void NormalizeDictionarySurface(std::string* dic_surface) {
  // Decapitalize ASCII words to reduce duplication.
  // Note that words in all caps are not modified.
  //
  // Examples:
  // Energy => energy
  // NASA => NASA
  // X => X
  if (*dic_surface != "’") absl::StrReplaceAll({{"’", "'"}}, dic_surface);
  absl::string_view surface = *dic_surface;
  if (surface.size() > 1 && absl::c_all_of(surface, absl::ascii_isascii) &&
      absl::ascii_isupper(surface[0]) &&
      absl::c_all_of(surface.substr(1), absl::ascii_islower)) {
    absl::AsciiStrToLower(dic_surface);
  }
}

void InitializeCost(int lid, int rid, int cost, Token* token) {
  token->set_lid(lid);
  token->set_rid(rid);
  token->set_cost(cost);
}

absl::Status AssignLexicalAccentWithMecari(
    const JapaneseAnalyzerLinear<JapaneseLatticeMecari>& analyzer,
    Token& token) {
  static const auto* const kExceptions =
      new absl::flat_hash_map<std::pair<absl::string_view, absl::string_view>,
                              int>{
          {{"紗里", "さり"}, 1},
  };
  if (token.pron_parts_size() == 1) {
    const auto it =
        kExceptions->find({token.surface(), token.pron_parts(0).pron()});
    if (it != kExceptions->end()) {
      token.mutable_pron_parts(0)->add_lex_accent_type(it->second);
      if (!token.reading_parts().empty())
        token.mutable_reading_parts(0)->add_lex_accent_type(it->second);
      return absl::OkStatus();
    }
  }

  AnnotatedSentence input;
  Token& input_token = *input.add_tokens();
  input_token = token;
  input_token.set_token_type(Token::COMPOUND);

  JapaneseLatticeMecari lattice;
  ABSL_ASSIGN_OR_RETURN(
      const std::vector<JapaneseNodeMecari*> best_path,
      analyzer.Analyze(input, &lattice, /*diagnostics=*/nullptr));
  ABSL_RETURN_IF_ERROR(
      analyzer.PredictAccents(&lattice, best_path, /*diagnostics=*/nullptr));

  std::vector<size_t> down_pitch_positions;
  {
    size_t cur_len = 0;
    for (const JapaneseNodeMecari* node : best_path) {
      for (const JapaneseSubNodeWithAccentLabel& subnode : node->subnodes) {
        if (IsSpecialPron(subnode.pron())) continue;
        if (subnode.predicted_accent().has_value() &&
            subnode.predicted_accent()->type != 0) {
          down_pitch_positions.push_back(cur_len +
                                         subnode.predicted_accent()->type);
        }
        cur_len += LengthInMora(subnode.pron());
      }
    }
  }
  size_t cur_len = 0;
  for (Token::PronPart& pron_part : *token.mutable_pron_parts()) {
    if (IsSpecialPron(pron_part.pron())) continue;
    const size_t begin = cur_len;
    cur_len += LengthInMora(pron_part.pron());
    const size_t end = cur_len;
    for (size_t pos : down_pitch_positions) {
      if (pos > begin && pos <= end) {
        pron_part.add_lex_accent_type(pos - begin);
        break;
      }
    }
    if (pron_part.lex_accent_type().empty()) pron_part.add_lex_accent_type(0);
  }
  return absl::OkStatus();
}

absl::StatusOr<absl::flat_hash_map<int, std::string>> LoadIdDef(
    absl::string_view path) {
  absl::flat_hash_map<int, std::string> result;
  ABSL_ASSIGN_OR_RETURN(std::unique_ptr<filesystem::ReadableFile> input,
                        filesystem::NewReadableFile(path));
  LOG(INFO) << "Loading id.def";
  std::string line;
  while (true) {
    ABSL_ASSIGN_OR_RETURN(const bool has_line, input->ReadLine(line));
    if (!has_line) break;
    const std::vector<std::string> w = absl::StrSplit(line, ' ');
    RET_CHECK_GE(w.size(), 2);
    int id;
    RET_CHECK(absl::SimpleAtoi(w[0], &id));
    result[id] = w[1];
  }
  return result;
}

// Converts a foreign word reading to a pronunciations.
//
// These readings are close to pronunciations to begin with
// but tend to not elongate "ei", e.g. ケイ instead of ケー.
//
// Performs limited conversion to avoid mistaken elongations across word
// boundaries.
void ForeignWordReadingToPron(std::string& pron) {
  absl::StrReplaceAll(
      {{"づ", "ず"}, {"ぢ", "じ"}, {"ゑ", "え"}, {"ゐ", "い"}, {"を", "お"}},
      &pron);
  static const LazyRE2 kLongVowelEiRe{"([けせてねへめれげぜでべぺぇ])い"};
  RE2::GlobalReplace(&pron, *kLongVowelEiRe, "\\1ー");

  // えいち is an exception, we do not elongate it as えーち
  static const LazyRE2 kLongVowelNotHRe{"えい([^ち]|$)"};
  RE2::GlobalReplace(&pron, *kLongVowelNotHRe, "えー\\1");
}

absl::StatusOr<TextDictionary> LoadDictionaryFile(
    absl::string_view path, const absl::flat_hash_map<int, std::string>& pos_id,
    const JapaneseAnalyzerLinear<JapaneseLatticeMecari>& analyzer,
    const japanese_pron_aligner::PronAlignerData& pron_aligner_data) {
  ABSL_ASSIGN_OR_RETURN(auto input, filesystem::NewReadableFile(path));
  TextDictionary out;

  std::string line;
  while (true) {
    ABSL_ASSIGN_OR_RETURN(const bool has_line, input->ReadLine(line));
    if (!has_line) break;
    MozcDictionaryEntry mozc_entry;
    ABSL_ASSIGN_OR_RETURN(mozc_entry,
                          MozcDictionaryEntry::CreateFromTSVOrLTSVLine(line));

    if (mozc_entry.label == "ZIP_CODE" ||
        mozc_entry.label == "SPELLING_CORRECTION") {
      continue;
    }

    const std::string surface = mozc_entry.value;
    std::string reading = mozc_entry.key;

    // We skip Japanese surfaces with unknown prons, because most of the
    // time we can pronounce them (perhaps with a different segmentation),
    // so we don't want Mecari to ever choose "*" here.
    if (ContainsJapaneseCharacters(surface) && absl::StartsWith(reading, "*"))
      continue;

    Token token;
    token.set_surface(surface);

    reading = japanese_pron_converter::HeuristicallyReplaceHaWithWa(
        pron_aligner_data, token.surface(), reading);
    std::string pron = japanese_pron_converter::ToPron(
        pron_aligner_data, token.surface(), reading);

    // The aligner does not work for foreign words, except LSEQs.
    if (!ContainsJapaneseCharacters(token.surface())) {
      // There are two types of entries here:
      // 1. Foreign words. These are usually specified using katakana and are
      //    close to pronunciations, except "ei" is not elongated (e.g. ケイ
      //    instead of ケー).
      // 2. Romaji.　These are specified as readings.
      const std::optional<std::string> romaji_pron =
          japanese_pron_converter::RomajiReadingToPron(token.surface(), pron);
      if (romaji_pron.has_value()) {
        pron = *std::move(romaji_pron);
      } else {
        ForeignWordReadingToPron(pron);
      }
    }

    for (const absl::string_view part_pron : absl::StrSplit(pron, '|')) {
      auto& pron_part = *token.add_pron_parts();
      pron_part.set_pron(part_pron);
    }
    ABSL_RETURN_IF_ERROR(AssignLexicalAccentWithMecari(analyzer, token));
    if (pron != reading) {
      size_t i = 0;
      for (const absl::string_view part_reading :
           absl::StrSplit(reading, '|')) {
        auto& part = *token.add_reading_parts();
        part.set_pron(part_reading);
        *part.mutable_lex_accent_type() = token.pron_parts(i).lex_accent_type();
        ++i;
      }
    }

    // Silently skip entries with digits or ASCII in the pron to reduce logging
    // noise.
    if (absl::c_any_of(
            token.pron_parts(), [](const Token::PronPart& pron_part) {
              return absl::c_any_of(pron_part.pron(), absl::ascii_isalnum);
            }))
      continue;

    if (!absl::c_all_of(token.pron_parts(),
                        [](const Token::PronPart& pron_part) {
                          return IsValidPron(pron_part.pron());
                        })) {
      LOG(WARNING) << "Invalid pron. skipped: " << token.surface() << " ("
                   << absl::StrJoin(
                          token.pron_parts(), " ",
                          [](std::string* out, const Token::PronPart& part) {
                            out->append(part.pron());
                          })
                   << ")";
      continue;
    }

    NormalizeDictionarySurface(token.mutable_surface());
    InitializeCost(mozc_entry.lid, mozc_entry.rid, mozc_entry.cost, &token);

    token.set_pos(token.lid() == token.rid()
                      ? pos_id.at(token.lid())
                      : absl::StrCat(pos_id.at(token.lid()), "|",
                                     pos_id.at(token.rid())));
    token.set_summary(absl::StrCat("mozc:", surface, ":", pron));

    *out.add_entries() = std::move(token);
  }
  return out;
}

absl::StatusOr<TextDictionary> LoadDictionaryFiles(
    absl::Span<const std::string> paths,
    const absl::flat_hash_map<int, std::string>& pos_id,
    const JapaneseAnalyzerLinear<JapaneseLatticeMecari>& analyzer,
    const japanese_pron_aligner::PronAlignerData& pron_aligner_data) {
  std::vector<absl::StatusOr<TextDictionary>> results(paths.size());
  {
    // Load the files in parallel.
    thread::BoundedBundle bundle(NumCPUs());
    for (std::size_t i = 0; i < paths.size(); ++i) {
      LOG(INFO) << "Loading " << paths[i];
      bundle.Add([&results, &paths, &pos_id, &analyzer, &pron_aligner_data,
                  i]() {
        results[i] =
            LoadDictionaryFile(paths[i], pos_id, analyzer, pron_aligner_data);
      });
    }
    bundle.JoinAll();
  }
  TextDictionary out;
  ABSL_RETURN_IF_ERROR(
      io::ConcatenateTextDictionaries(std::move(results), &out));
  return out;
}

absl::StatusOr<JapaneseAnalyzerLinear<JapaneseLatticeMecari>> LoadMecariModel(
    absl::string_view path) {
  auto data = std::make_unique<std::string>();
  if (absl::EndsWith(path, ".xz")) {
    ABSL_RETURN_IF_ERROR(XzDecompressFile(path, *data));
  } else {
    ABSL_RETURN_IF_ERROR(
        filesystem::GetContents(path, data.get(), /*is_binary=*/true));
  }
  const char* data_ptr = data->data();
  ABSL_ASSIGN_OR_RETURN(
      auto resources,
      OwnedJapaneseAnalyzerLinearResources::Build(
          GetJapaneseAnalyzerWithLinearNodeAndAccentScorerData(data_ptr),
          std::move(data)));
  return JapaneseAnalyzerLinear<JapaneseLatticeMecari>{std::move(resources)};
}

absl::Status Run(absl::string_view mecari_model_path,
                 absl::string_view pron_aligner_data_path,
                 absl::string_view mozc_dictionary_dir,
                 absl::string_view output_path) {
  ABSL_ASSIGN_OR_RETURN(
      (const absl::flat_hash_map<int, std::string> pos_id),
      LoadIdDef(absl::StrCat(mozc_dictionary_dir, "/id.def")));
  ABSL_ASSIGN_OR_RETURN(
      const std::vector<std::string> files,
      filesystem::Match(absl::StrCat(mozc_dictionary_dir, "/dictionary*.txt")));
  ABSL_ASSIGN_OR_RETURN(
      const JapaneseAnalyzerLinear<JapaneseLatticeMecari> analyzer,
      LoadMecariModel(mecari_model_path));
  ABSL_ASSIGN_OR_RETURN(
      const japanese_pron_aligner::OwnedPronAlignerData pron_aligner_data,
      japanese_pron_aligner::LoadPronAlignerDataFromFile(
          pron_aligner_data_path));
  ABSL_ASSIGN_OR_RETURN(
      TextDictionary dictionary,
      LoadDictionaryFiles(files, pos_id, analyzer, pron_aligner_data.data()));
  return io::SaveTextDictionaryAsLTSV(output_path, dictionary);
}

}  // namespace
}  // namespace mecari

int main(int argc, char* argv[]) {
  InitGoogle(mecari::kUsage, &argc, &argv, /*remove_flags=*/true);
  const std::string mecari_model_path = absl::GetFlag(FLAGS_mecari_model_path);
  QCHECK(!mecari_model_path.empty()) << "--mecari_model_path is required.";
  const std::string pron_aligner_data_path =
      absl::GetFlag(FLAGS_pron_aligner_data_path);
  QCHECK(!pron_aligner_data_path.empty())
      << "--pron_aligner_data_path is required.";
  const std::string mozc_dictionary_dir =
      absl::GetFlag(FLAGS_mozc_dictionary_dir);
  QCHECK(!mozc_dictionary_dir.empty()) << "--mozc_dictionary_dir is required.";
  const std::string output_path = absl::GetFlag(FLAGS_output);
  QCHECK(!output_path.empty()) << "--output is required.";
  thread::TreeOptions tree_options;
  tree_options.set_max_cpu_slots(thread::DefaultDomain()->max_concurrency());
  thread::NewTree(tree_options, [&] {
    CHECK_OK(mecari::Run(mecari_model_path, pron_aligner_data_path,
                         mozc_dictionary_dir, output_path));
  })->Join();
  return 0;
}
