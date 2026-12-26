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

#include <iostream>
#include <ostream>
#include <string>

#include "absl/base/log_severity.h"
#include "absl/container/flat_hash_set.h"
#include "absl/flags/flag.h"
#include "absl/log/check.h"
#include "absl/log/globals.h"
#include "absl/log/log.h"
#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "absl/strings/strip.h"
#include "gloop/base/init_google.h"
#include "gloop/thread/fiber/fiber-options.h"
#include "gloop/thread/fiber/fiber.h"
#include "gloop/thread/fiber/init-domain.h"
#include "mecari/corpus.pb.h"
#include "mecari/corpus/resegment_sentence.h"
#include "mecari/corpus_format_flag.h"
#include "mecari/filesystem.h"
#include "mecari/importers/resegment_corpus.h"
#include "mecari/io.h"
#include "mecari/japanese_analyzer_file_loader.h"

ABSL_FLAG(std::string, model, "", "base model file trained with base model.");
ABSL_FLAG(std::string, input, "",
          "Comma-separated list of globs of LTSV or mcorpus paths.");
ABSL_FLAG(std::string, output_path_prefix, "", "Output path prefix");
ABSL_FLAG(std::string, output, "",
          "Output path (alternative to --output_path_prefix)");
ABSL_FLAG(std::string, output_format, "", "Output format: ltsv or mcorpus.");
ABSL_FLAG(bool, add_comment, true,
          "Whether to add a comment for each example indicating the source");
ABSL_FLAG(
    bool, normalize_input, false,
    "Whether to normalize the input (mecari::japanese_util::NormalizeInput).");
ABSL_FLAG(std::string, corpus_summary_prefix, "",
          "Summary prefix for the output corpus");
ABSL_FLAG(bool, fail_on_error, false,
          "On alignment errors, write only the .ltsv.failed file for the "
          "affected output and exit with a non-zero status.");

namespace mecari {
namespace {

absl::Status WriteOutput(const TrainingCorpus& output_corpus,
                         const TrainingCorpus& import_failed,
                         absl::string_view output_path,
                         absl::string_view failed_output_path,
                         CorpusFormat output_format, bool fail_on_error) {
  if (fail_on_error && !import_failed.sentences().empty()) {
    ABSL_RETURN_IF_ERROR(
        io::SaveTrainingCorpusAsLTSV(failed_output_path, import_failed));
    ABSL_ASSIGN_OR_RETURN(
        std::string contents,
        filesystem::GetContents(failed_output_path, /*is_binary=*/true));
    std::cerr << "Some sentences in " << failed_output_path
              << " failed to align:\n"
              << contents;
    return absl::UnknownError("Alignment failure");
  }
  switch (output_format) {
    case CorpusFormat::LTSV:
      ABSL_RETURN_IF_ERROR(
          io::SaveTrainingCorpusAsLTSV(output_path, output_corpus));
      break;
    case CorpusFormat::MCORPUS:
      ABSL_RETURN_IF_ERROR(io::SaveMcorpus(output_corpus, output_path));
      break;
  }
  return io::SaveOrDeleteIfEmptyTrainingCorpusAsLTSV(failed_output_path,
                                                     import_failed);
}

template <typename AnalyzerT>
absl::Status Process(const AnalyzerT& analyzer) {
  const std::string input_path = absl::GetFlag(FLAGS_input);
  if (input_path.empty())
    return absl::InvalidArgumentError("--input is required");
  const std::string output_path_prefix =
      absl::GetFlag(FLAGS_output_path_prefix);
  const std::string output_path = absl::GetFlag(FLAGS_output);
  if (output_path_prefix.empty() == output_path.empty())
    return absl::InvalidArgumentError(
        "--output_path_prefix or --output is required (but not both)");
  const bool fail_on_error = absl::GetFlag(FLAGS_fail_on_error);

  CorpusFormat output_format;
  const std::string output_format_flag = absl::GetFlag(FLAGS_output_format);
  if (!output_path.empty()) {
    ABSL_ASSIGN_OR_RETURN(
        output_format,
        CorpusFormatFromFlags(
            "output", output_path,
            output_format_flag.empty() ? "detect" : output_format_flag));
  } else {
    if (output_format_flag.empty()) {
      output_format = CorpusFormat::LTSV;
    } else {
      ABSL_ASSIGN_OR_RETURN(output_format,
                            CorpusFormatFromFlag(output_format_flag));
    }
  }

  const bool normalize_input = absl::GetFlag(FLAGS_normalize_input);

  TrainingCorpus output_corpus, import_failed;
  absl::flat_hash_set<absl::string_view> basenames;
  ABSL_ASSIGN_OR_RETURN(const auto input_files, io::GetFilenames(input_path));
  for (const auto& input_file_path : input_files) {
    absl::string_view basename = filesystem::Basename(input_file_path);
    basename = basename.substr(0, basename.rfind('.'));
    if (const auto [_, inserted] = basenames.insert(basename); !inserted) {
      return absl::InvalidArgumentError(
          absl::StrCat("Duplicate basename: ", basename));
    }

    ABSL_ASSIGN_OR_RETURN(TrainingCorpus input_corpus,
                          io::LoadTrainingCorpusFromFile(input_file_path));
    if (normalize_input) import::NormalizeCorpus(&input_corpus);

    if (output_path.empty()) {
      output_corpus.Clear();
      import_failed.Clear();
    }
    const int output_start = output_corpus.sentences_size();
    const int failed_start = import_failed.sentences_size();
    ResegmentStats stats;
    ABSL_RETURN_IF_ERROR(import::ResegmentCorpus(
        analyzer, input_corpus,
        absl::StrCat(absl::GetFlag(FLAGS_corpus_summary_prefix), ":", basename),
        &output_corpus, &import_failed, &stats));

    if (!absl::GetFlag(FLAGS_add_comment)) {
      for (int i = output_start; i < output_corpus.sentences_size(); ++i) {
        output_corpus.mutable_sentences(i)->mutable_tokens(0)->clear_summary();
      }
    }

    std::string summary = absl::StrCat(
        basename, ": converted ", output_corpus.sentences_size() - output_start,
        ", failed ", import_failed.sentences_size() - failed_start);
    if (stats.skipped_non_tenji > 0 || stats.relaxed_tenji_tokens > 0) {
      absl::StrAppend(&summary, ", skipped_non_tenji ", stats.skipped_non_tenji,
                      ", relaxed_tenji_tokens ", stats.relaxed_tenji_tokens);
    }
    LOG(INFO) << summary;
    if (absl::StderrThreshold() > absl::LogSeverityAtLeast::kInfo) {
      std::cerr << summary << std::endl;
    }
    if (output_path.empty()) {
      const std::string shard_base = absl::StrCat(output_path_prefix, basename);
      const absl::string_view extension =
          output_format == CorpusFormat::LTSV ? ".ltsv" : ".mcorpus";
      ABSL_RETURN_IF_ERROR(WriteOutput(output_corpus, import_failed,
                                       absl::StrCat(shard_base, extension),
                                       absl::StrCat(shard_base, ".ltsv.failed"),
                                       output_format, fail_on_error));
    }
  }
  if (!output_path.empty()) {
    absl::string_view failed_path = output_path;
    absl::ConsumeSuffix(&failed_path, ".mcorpus");
    absl::ConsumeSuffix(&failed_path, ".ltsv");
    return WriteOutput(output_corpus, import_failed, output_path,
                       absl::StrCat(failed_path, ".ltsv.failed"), output_format,
                       fail_on_error);
  }

  return absl::OkStatus();
}

absl::Status Run() {
  if (absl::GetFlag(FLAGS_model).empty())
    return absl::InvalidArgumentError("--model is required");
  return LoadJapaneseAnalyzer(absl::GetFlag(FLAGS_model),
                              [](auto analyzer) { return Process(analyzer); });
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
