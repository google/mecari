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
#include "absl/log/log.h"
#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "absl/strings/str_cat.h"
#include "gloop/base/init_google.h"
#include "mecari/corpus.pb.h"
#include "mecari/importers/dictionary_exclude.h"
#include "mecari/importers/import.h"
#include "mecari/io.h"
#include "mecari/pron_converter/pron_aligner_data_file_loader.h"
#include "mecari/pron_type.h"

// CLI tool to convert Unidic dictionary to mecari's dictionary data.
ABSL_FLAG(std::string, unidic_dir, "", "Unidic directory.");
ABSL_FLAG(std::string, pron_aligner_data_path, "",
          "Path to pronunciation aligner data FlatBuffer file.");
ABSL_FLAG(std::string, output, "", "output mecari text dictionary file.");
ABSL_FLAG(mecari::PronType, pron_type, mecari::PronType::kProns,
          "Pronunciation type: prons, readings, or tenji");
ABSL_FLAG(std::string, excluded_entries_tsv, "",
          "Comma-separated paths to TSV files of UniDic entries to exclude "
          "(surface or surface<TAB>pron).");

namespace mecari {
namespace {

absl::Status Run() {
  const PronType pron_type = absl::GetFlag(FLAGS_pron_type);
  ABSL_ASSIGN_OR_RETURN(const import::DictionaryExcludeList excluded_entries,
                        import::LoadDictionaryExcludeList(
                            absl::GetFlag(FLAGS_excluded_entries_tsv),
                            /*allow_surface_only=*/true));
  std::optional<japanese_pron_aligner::OwnedPronAlignerData> pron_aligner_data;
  if (pron_type != PronType::kReadings) {
    const std::string pron_aligner_data_path =
        absl::GetFlag(FLAGS_pron_aligner_data_path);
    if (pron_aligner_data_path.empty()) {
      return absl::InvalidArgumentError(
          "--pron_aligner_data_path is required when --pron_type is not "
          "readings");
    }
    ABSL_ASSIGN_OR_RETURN(pron_aligner_data,
                          japanese_pron_aligner::LoadPronAlignerDataFromFile(
                              pron_aligner_data_path));
  }
  TextDictionary unidic_dictionary;
  ABSL_RETURN_IF_ERROR(import::LoadUnidicDictionary(
      absl::StrCat(absl::GetFlag(FLAGS_unidic_dir), "/lex.csv"), pron_type,
      &unidic_dictionary,
      pron_aligner_data.has_value() ? &pron_aligner_data->data() : nullptr,
      &excluded_entries));
  ABSL_RETURN_IF_ERROR(io::SaveTextDictionaryAsLTSV(absl::GetFlag(FLAGS_output),
                                                    unidic_dictionary));
  LOG(INFO) << "Imported " << unidic_dictionary.entries_size()
            << " entries from Unidic";
  return absl::OkStatus();
}

}  // namespace
}  // namespace mecari

int main(int argc, char* argv[]) {
  InitGoogle(argv[0], &argc, &argv, true);

  CHECK_OK(mecari::Run());

  return 0;
}
