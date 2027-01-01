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

// Trains the foreign-to-kana G2P model using structured perceptron (AROW+FOBOS)
// and saves the trained model as a FlatBuffer.
//
// Evaluation metrics (word accuracy) are written to a TSV file at
// --metrics_output in the format:
//   metric<TAB>value
//   accuracy<TAB>0.94
//
// Usage:
//   train_and_eval_main \
//     --train_tsv=train.tsv \
//     --test_tsv=test.tsv \
//     --model_output=model/foreign_to_kana_model.fb \
//     --metrics_output=model/metrics.tsv

#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "absl/container/flat_hash_map.h"
#include "absl/container/flat_hash_set.h"
#include "absl/flags/flag.h"
#include "absl/log/check.h"
#include "absl/log/log.h"
#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "absl/strings/ascii.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/str_split.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "flatbuffers/flatbuffer_builder.h"
#include "gloop/base/init_google.h"
#include "gloop/thread/fiber/fiber-options.h"
#include "gloop/thread/fiber/fiber.h"
#include "gloop/thread/fiber/init-domain.h"
#include "mecari/filesystem.h"
#include "mecari/foreign_script/foreign_to_kana/hiragana_to_romaji.h"
#include "mecari/foreign_script/foreign_to_kana/tools/train_and_eval.h"
#include "subako_nlp/structured_perceptron/trainer/quantize_weights.h"

ABSL_FLAG(std::string, train_tsv, "", "Training data TSV (surface\\tromaji).");
ABSL_FLAG(std::string, test_tsv, "", "Test data TSV (surface\\tromaji).");
ABSL_FLAG(std::string, model_output, "",
          "Output path for the model FlatBuffer.");
ABSL_FLAG(std::string, metrics_output, "",
          "Output path for evaluation metrics TSV.");
ABSL_FLAG(std::string, train_errors_tsv, "",
          "Output path for training errors TSV.");
ABSL_FLAG(std::string, test_errors_tsv, "", "Output path for test errors TSV.");
ABSL_FLAG(float, arow, 70.0f, "AROW hyperparameter.");
ABSL_FLAG(float, fobos, 0.036f, "FOBOS L1-regularization strength.");
ABSL_FLAG(float, margin_bonus, 0.1f, "Margin bonus for disallowed nodes.");
ABSL_FLAG(float, alignment_threshold, 0, "Alignment probability threshold.");
ABSL_FLAG(float, prune_keep_ratio, 0.98f,
          "Ratio of weights to keep in the pruned model.");
ABSL_FLAG(subako_nlp::quantization::QuantizationType, quantize,
          subako_nlp::quantization::QuantizationType::FIXED8,
          "quantized type: fixed8 or fixed16.");

namespace mecari::foreign_to_kana::tools {
namespace {

// Reads (surface, hiragana, alignment) triples from a TSV file
// and converts them to (surface, romaji, alignment) triples, where romaji is
// derived from hiragana.
std::pair<std::vector<Example>, std::vector<AlignmentWithEmissions>>
ReadAlignedTsv(absl::string_view path) {
  std::vector<Example> pairs;
  std::vector<AlignmentWithEmissions> alignments;
  auto file_or = mecari::filesystem::NewReadableFile(path);
  QCHECK_OK(file_or.status());
  std::string line;
  while (true) {
    const auto has_line = (*file_or)->ReadLine(line);
    QCHECK_OK(has_line.status());
    if (!*has_line) break;
    if (line.empty()) continue;
    auto parts = absl::StrSplit(line, '\t', absl::SkipEmpty());
    auto part_it = parts.begin();
    QCHECK_NE(part_it, parts.end());
    absl::string_view surface = *part_it++;
    QCHECK_NE(part_it, parts.end()) << "Missing hiragana: " << line;
    absl::string_view hiragana = *part_it++;
    QCHECK_NE(part_it, parts.end()) << "Missing alignment: " << line;
    absl::string_view alignment_str = *part_it++;
    QCHECK_EQ(part_it, parts.end()) << "Extra fields: " << line;

    absl::StatusOr<std::string> romaji_from_kana = HiraganaToRomaji(hiragana);
    QCHECK_OK(romaji_from_kana) << "Failed to convert " << romaji_from_kana
                                << " to romaji: " << romaji_from_kana.status();

    auto alignment_or = ParseAlignmentWithProbabilities(alignment_str);
    QCHECK_OK(alignment_or) << "Failed to parse alignment: " << alignment_str;
    AlignmentWithEmissions alignment = *std::move(alignment_or);

    QCHECK_EQ(alignment.graphemes, surface)
        << "Graphemes from alignment do not match surface: "
        << alignment.graphemes << " vs " << surface;
    QCHECK_EQ(alignment.romaji, *romaji_from_kana)
        << "Romaji from alignment does not match romaji from kana for "
        << surface << ": " << alignment.romaji << " vs " << *romaji_from_kana;

    pairs.push_back({std::string(surface), *romaji_from_kana});
    alignments.push_back(std::move(alignment));
  }
  return std::make_pair(std::move(pairs), std::move(alignments));
}

std::vector<Example> ReadTsv(absl::string_view path) {
  std::vector<Example> pairs;
  auto file_or = mecari::filesystem::NewReadableFile(path);
  QCHECK_OK(file_or.status());
  std::string line;
  while (true) {
    const auto has_line = (*file_or)->ReadLine(line);
    QCHECK_OK(has_line.status());
    if (!*has_line) break;
    const std::vector<absl::string_view> parts =
        absl::StrSplit(line, '\t', absl::SkipEmpty());
    if (parts.size() != 2) continue;
    absl::StatusOr<std::string> romaji = HiraganaToRomaji(parts[1]);
    QCHECK_OK(romaji) << "Failed to convert " << parts[1]
                      << " to romaji: " << romaji.status();
    pairs.push_back({std::string(absl::StripAsciiWhitespace(parts[0])),
                     *std::move(romaji)});
  }
  return pairs;
}

absl::Status WriteEvalErrors(absl::string_view path,
                             absl::Span<const EvalError> errors) {
  ABSL_ASSIGN_OR_RETURN(auto out, mecari::filesystem::NewWritableFile(path));
  for (const EvalError& error : errors) {
    ABSL_RETURN_IF_ERROR(
        out->Write(absl::StrCat(error.surface, "\t", error.expected_romaji,
                                "\t", error.predicted_romaji, "\n")));
  }
  return out->Close();
}

absl::Status Run() {
  const std::string train_path = absl::GetFlag(FLAGS_train_tsv);
  const std::string test_path = absl::GetFlag(FLAGS_test_tsv);
  QCHECK(!train_path.empty()) << "--train_tsv is required";
  const std::string model_path = absl::GetFlag(FLAGS_model_output);
  QCHECK(!model_path.empty()) << "--model_output is required";
  const std::string metrics_path = absl::GetFlag(FLAGS_metrics_output);
  const std::string train_errors_path = absl::GetFlag(FLAGS_train_errors_tsv);
  const std::string test_errors_path = absl::GetFlag(FLAGS_test_errors_tsv);

  LOG(INFO) << "Reading training data from " << train_path;
  const auto& [train_pairs, alignments] = ReadAlignedTsv(train_path);
  std::vector<Example> test_pairs;
  if (!test_path.empty()) {
    LOG(INFO) << "Reading test data from " << test_path;
    test_pairs = ReadTsv(test_path);
  }
  LOG(INFO) << "Train: " << train_pairs.size()
            << "  Test: " << test_pairs.size();

  flatbuffers::FlatBufferBuilder fbb;
  absl::flat_hash_map<std::string,
                      absl::flat_hash_set<std::pair<std::string, float>>>
      vocabulary =
          BuildVocabulary(alignments, absl::GetFlag(FLAGS_alignment_threshold));
  ABSL_ASSIGN_OR_RETURN(
      TrainingResult result,
      RunTrainingAndEval(
          fbb, vocabulary, train_pairs, test_pairs,
          {.arow = absl::GetFlag(FLAGS_arow),
           .fobos = absl::GetFlag(FLAGS_fobos),
           .margin_bonus = absl::GetFlag(FLAGS_margin_bonus),
           .prune_keep_ratio = absl::GetFlag(FLAGS_prune_keep_ratio),
           .quantization = absl::GetFlag(FLAGS_quantize)}));
  fbb.Finish(result.model, "FTK0");

  LOG(INFO) << "Metrics:\n" << result.metrics;
  if (!metrics_path.empty()) {
    ABSL_RETURN_IF_ERROR(
        mecari::filesystem::SetContents(metrics_path, result.metrics));
  }

  if (!train_errors_path.empty()) {
    ABSL_RETURN_IF_ERROR(
        WriteEvalErrors(train_errors_path, result.train_errors));
    LOG(INFO) << "Wrote eval negatives on the train set to "
              << train_errors_path << " (" << result.train_errors.size()
              << " errors)";
  }
  if (!test_errors_path.empty()) {
    ABSL_RETURN_IF_ERROR(WriteEvalErrors(test_errors_path, result.test_errors));
    LOG(INFO) << "Wrote eval negatives on the test set to " << test_errors_path
              << " (" << result.test_errors.size() << " errors)";
  }

  ABSL_RETURN_IF_ERROR(mecari::filesystem::SetContents(
      model_path,
      absl::string_view(reinterpret_cast<const char*>(fbb.GetBufferPointer()),
                        static_cast<std::size_t>(fbb.GetSize())),
      /*is_binary=*/true));
  LOG(INFO) << "Saved model to " << model_path << " (" << fbb.GetSize()
            << " bytes)";

  return absl::OkStatus();
}

}  // namespace
}  // namespace mecari::foreign_to_kana::tools

int main(int argc, char** argv) {
  InitGoogle(argv[0], &argc, &argv, true);
  thread::TreeOptions tree_options;
  tree_options.set_max_cpu_slots(thread::DefaultDomain()->max_concurrency());
  thread::NewTree(tree_options, [] {
    QCHECK_OK(mecari::foreign_to_kana::tools::Run());
  })->Join();
  return 0;
}
