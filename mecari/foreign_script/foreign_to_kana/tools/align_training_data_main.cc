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

// Performs EM-based alignment between grapheme clusters and morae for
// foreign-to-kana training data.
//
// Usage:
//   align_training_data_main \
//     --input=clean_train.tsv \
//     --output=aligned_train.tsv \
//     --iterations=5

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "absl/container/flat_hash_set.h"
#include "absl/flags/flag.h"
#include "absl/log/check.h"
#include "absl/log/log.h"
#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/str_split.h"
#include "absl/strings/string_view.h"
#include "gloop/base/init_google.h"
#include "gloop/base/sysinfo.h"
#include "gloop/strings/numbers.h"
#include "gloop/thread/fiber/contrib/bounded_bundle/bounded_bundle.h"
#include "gloop/thread/fiber/fiber-options.h"
#include "gloop/thread/fiber/fiber.h"
#include "gloop/thread/fiber/init-domain.h"
#include "mecari/filesystem.h"
#include "mecari/foreign_script/foreign_to_kana/hiragana_to_romaji.h"
#include "mecari/foreign_script/foreign_to_kana/tools/em_aligner.h"

ABSL_FLAG(std::string, input, "", "Input TSV file (surface\\treading).");
ABSL_FLAG(std::string, output, "", "Output aligned TSV file.");
ABSL_FLAG(int, iterations, 13, "Number of EM iterations.");
ABSL_FLAG(int, max_grapheme_span, 4, "Max graphemes per node.");
ABSL_FLAG(int, max_romaji_span, 4, "Max romaji characters per node.");
ABSL_FLAG(double, length_penalty, 2.0, "Length penalty for EM aligner.");
ABSL_FLAG(int, diagonal_band, -1,
          "Diagonal band width for monotone alignment constraint. "
          "Defaults to max_grapheme_span + max_romaji_span.");
ABSL_FLAG(double, supervised_token_weight, 50.0,
          "Virtual count added to each supervised (surface, reading) token "
          "pair per M-step to prevent pruning (Constrained EM prior).");
ABSL_FLAG(std::string, supervised_alignments, "",
          "Path to supervised alignments file.");

namespace mecari::foreign_to_kana {
namespace {

std::vector<TrainingPair> ReadTsv(absl::string_view path) {
  std::vector<TrainingPair> pairs;
  auto file_or = mecari::filesystem::NewReadableFile(path);
  QCHECK_OK(file_or.status());
  std::string line;
  while (true) {
    const auto has_line = (*file_or)->ReadLine(line);
    QCHECK_OK(has_line.status());
    if (!*has_line) break;
    const std::vector<absl::string_view> parts =
        absl::StrSplit(line, '\t', absl::SkipEmpty());
    QCHECK_EQ(parts.size(), 2) << line;
    pairs.push_back({std::string(parts[0]), std::string(parts[1])});
  }
  return pairs;
}

absl::Status Run() {
  const std::string input_path = absl::GetFlag(FLAGS_input);
  const std::string output_path = absl::GetFlag(FLAGS_output);
  CHECK(!input_path.empty()) << "--input must be specified";
  CHECK(!output_path.empty()) << "--output must be specified";

  LOG(INFO) << "Reading training data from " << input_path;
  const std::vector<TrainingPair> pairs = ReadTsv(input_path);
  LOG(INFO) << "Loaded " << pairs.size() << " pairs.";

  std::vector<TrainingPair> valid_pairs;
  valid_pairs.reserve(pairs.size());
  for (const auto& pair : pairs) {
    ABSL_ASSIGN_OR_RETURN([[maybe_unused]] std::string romaji,
                          HiraganaToRomaji(pair.hiragana),
                          _ << "Failed to convert reading for " << pair.surface
                            << ": " << pair.hiragana);
    valid_pairs.push_back(pair);
  }
  LOG(INFO) << "Valid pairs: " << valid_pairs.size();

  EMAligner aligner(
      absl::GetFlag(FLAGS_max_grapheme_span),
      absl::GetFlag(FLAGS_max_romaji_span), absl::GetFlag(FLAGS_iterations),
      absl::GetFlag(FLAGS_length_penalty), absl::GetFlag(FLAGS_diagonal_band),
      absl::GetFlag(FLAGS_supervised_token_weight));
  if (!absl::GetFlag(FLAGS_supervised_alignments).empty()) {
    ABSL_RETURN_IF_ERROR(aligner.LoadSupervisedAlignments(
        absl::GetFlag(FLAGS_supervised_alignments)));
  }
  ABSL_RETURN_IF_ERROR(aligner.Train(valid_pairs));

  LOG(INFO) << "Aligning";
  std::vector<EMAligner::Alignment> alignments(valid_pairs.size());
  {
    thread::BoundedBundle bundle(NumCPUs());
    for (size_t i = 0; i < valid_pairs.size(); ++i) {
      bundle.Add([&, i]() {
        absl::StatusOr<EMAligner::Alignment> alignment =
            aligner.Align(valid_pairs[i].surface, valid_pairs[i].hiragana);
        QCHECK_OK(alignment);
        alignments[i] = *std::move(alignment);
      });
    }
    bundle.JoinAll();
  }

  LOG(INFO) << "Writing aligned data to " << output_path;
  ABSL_ASSIGN_OR_RETURN(auto out,
                        mecari::filesystem::NewWritableFile(output_path));
  uint_least64_t num_tokens = 0;
  double total_token_length = 0.0;
  absl::flat_hash_set<std::string> unique_tokens;
  std::string aligned_str;
  aligned_str.reserve(2048);
  for (size_t i = 0; i < valid_pairs.size(); ++i) {
    const auto& [surface, hiragana] = valid_pairs[i];
    const EMAligner::Alignment& alignment = alignments[i];
    num_tokens += alignment.size();
    aligned_str.clear();
    for (const auto& [g, r] : alignment) {
      unique_tokens.insert(absl::StrCat(g, "|", r));
      total_token_length += r.size();
      double logprob = aligner.GetLogProb(g, r);
      absl::StrAppend(&aligned_str, g, "|", r, "|", exp(logprob), " ");
    }
    aligned_str.pop_back();  // Remove trailing space.
    ABSL_RETURN_IF_ERROR(out->Write(
        absl::StrCat(surface, "\t", hiragana, "\t", aligned_str, "\n")));
  }
  ABSL_RETURN_IF_ERROR(out->Close());

  LOG(INFO) << "Unique tokens: "
            << strings::SimpleItoaWithCommas(unique_tokens.size());
  LOG(INFO) << "Average token length: " << total_token_length / num_tokens;

  return absl::OkStatus();
}

}  // namespace
}  // namespace mecari::foreign_to_kana

int main(int argc, char** argv) {
  InitGoogle(argv[0], &argc, &argv, true);
  thread::TreeOptions tree_options;
  tree_options.set_max_cpu_slots(thread::DefaultDomain()->max_concurrency());
  thread::NewTree(tree_options, [] {
    QCHECK_OK(mecari::foreign_to_kana::Run());
  })->Join();
  return 0;
}
