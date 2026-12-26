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

#include <optional>
#include <string>

#include "absl/flags/flag.h"
#include "absl/log/check.h"
#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "absl/strings/string_view.h"
#include "flatbuffers/flatbuffer_builder.h"
#include "gloop/base/init_google.h"
#include "gloop/thread/fiber/fiber-options.h"
#include "gloop/thread/fiber/fiber.h"
#include "gloop/thread/fiber/init-domain.h"
#include "mecari/filesystem.h"
#include "mecari/importers/dictionary_exclude.h"
#include "mecari/importers/make_mecab_unidic_model.h"
#include "mecari/japanese_lattice_populator_data_builder.h"
#include "mecari/japanese_populator_resources_flags.h"
#include "mecari/mecab_mozc/japanese_model_mecab.lite.fbs.h"
#include "mecari/pron_converter/pron_aligner_data_file_loader.h"
#include "mecari/pron_type.h"
#include "subako_nlp/flatbuffers/flatbuffers_build.h"

// Tool to make mecari model from MeCab-unidic parameters/dictionary.
ABSL_FLAG(std::string, unidic_dir, "", "input Unidic directory.");
ABSL_FLAG(std::string, pron_aligner_data_path, "",
          "Path to pronunciation aligner data FlatBuffer file.");
ABSL_FLAG(std::string, dictionaries, "",
          "Comma-separated list of LTSV dictionary file patterns to use. "
          "Default: Unidic");
ABSL_FLAG(std::string, output, "", "output model");
ABSL_FLAG(mecari::PronType, pron_type, mecari::PronType::kProns,
          "Pronunciation type: prons, readings, or tenji");
ABSL_FLAG(std::string, excluded_entries_tsv, "",
          "Comma-separated paths to TSV files of UniDic entries to exclude "
          "when --dictionaries is empty (surface or surface<TAB>pron).");

namespace mecari {
namespace {

using ::subako_nlp::CreateVectorFromFlatBufferBuilder;

absl::Status Run() {
  const PronType pron_type = absl::GetFlag(FLAGS_pron_type);
  const std::string dictionaries = absl::GetFlag(FLAGS_dictionaries);
  import::DictionaryExcludeList excluded_entries;
  if (dictionaries.empty()) {
    ABSL_ASSIGN_OR_RETURN(excluded_entries,
                          import::LoadDictionaryExcludeList(
                              absl::GetFlag(FLAGS_excluded_entries_tsv),
                              /*allow_surface_only=*/true));
  }
  const std::string pron_aligner_data_path =
      absl::GetFlag(FLAGS_pron_aligner_data_path);
  std::optional<japanese_pron_aligner::OwnedPronAlignerData> pron_aligner_data;
  if ((dictionaries.empty() && pron_type != PronType::kReadings) ||
      (!dictionaries.empty() && pron_type == PronType::kTenji &&
       !pron_aligner_data_path.empty())) {
    if (pron_aligner_data_path.empty()) {
      return absl::InvalidArgumentError(
          "--pron_aligner_data_path is required when importing UniDic with "
          "--pron_type other than readings");
    }
    ABSL_ASSIGN_OR_RETURN(pron_aligner_data,
                          japanese_pron_aligner::LoadPronAlignerDataFromFile(
                              pron_aligner_data_path));
  }
  ABSL_ASSIGN_OR_RETURN(
      auto model_data,
      MakeMecabUnidicModel(
          absl::GetFlag(FLAGS_unidic_dir), pron_type, dictionaries,
          pron_aligner_data.has_value() ? &pron_aligner_data->data() : nullptr,
          excluded_entries.empty() ? nullptr : &excluded_entries));

  flatbuffers::FlatBufferBuilder fbb;
  ABSL_ASSIGN_OR_RETURN(
      const auto lattice_populator_data_offset,
      BuildNestedJapaneseLatticePopulatorDataFromFiles(
          model_data.dictionary,
          absl::GetFlag(FLAGS_japanese_suffix_word_verbalizer_data_path),
          absl::GetFlag(FLAGS_japanese_monetary_data_path),
          absl::GetFlag(FLAGS_japanese_time_zone_data_path),
          absl::GetFlag(FLAGS_foreign_to_kana_model_path),
          PronTypeToJapaneseOutputType(absl::GetFlag(FLAGS_pron_type)), &fbb));
  FinishJapaneseAnalyzerMecabDataBuffer(
      fbb,
      CreateJapaneseAnalyzerMecabData(fbb, lattice_populator_data_offset,
                                      CreateVectorFromFlatBufferBuilder(
                                          model_data.transition_matrix, &fbb)));
  return filesystem::SetContents(absl::GetFlag(FLAGS_output),
                                 fbb.GetBufferPointer(), fbb.GetSize());
}

}  // namespace
}  // namespace mecari

int main(int argc, char* argv[]) {
  InitGoogle(argv[0], &argc, &argv, true);
  thread::TreeOptions tree_options;
  tree_options.set_max_cpu_slots(thread::DefaultDomain()->max_concurrency());
  thread::NewTree(tree_options, []() { QCHECK_OK(mecari::Run()); })->Join();
  return 0;
}
