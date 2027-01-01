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
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "absl/container/flat_hash_map.h"
#include "absl/flags/flag.h"
#include "absl/log/check.h"
#include "absl/log/log.h"
#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/match.h"
#include "gloop/base/init_google.h"
#include "gloop/base/sysinfo.h"
#include "gloop/thread/fiber/channel.h"
#include "gloop/thread/fiber/contrib/bounded_bundle/bounded_bundle.h"
#include "gloop/thread/fiber/fiber-options.h"
#include "gloop/thread/fiber/fiber.h"
#include "gloop/thread/fiber/init-domain.h"
#include "gloop/util/gtl/value_or_die.h"
#include "mecari/corpus.pb.h"
#include "mecari/corpus_format_flag.h"
#include "mecari/corpus_to_ltsv.h"
#include "mecari/detokenizer.h"
#include "mecari/filesystem.h"
#include "mecari/input_normalization.h"
#include "mecari/io.h"
#include "mecari/japanese_analyzer_file_loader.h"
#include "mecari/japanese_mcorpus_format.h"
#include "mecari/japanese_nodes_to_sentence.h"

ABSL_FLAG(std::string, model, "", "model file");
ABSL_FLAG(std::string, input, "/dev/stdin", "Input corpus");
ABSL_FLAG(std::string, input_format, "detect",
          "\"plain\" or \"corpus\". Plain format is 1 sentence per line. For "
          "corpus, only the surface is used (pron annotations are ignored)");
ABSL_FLAG(std::string, output, "/dev/stdout", "Analysis output");
ABSL_FLAG(std::string, output_format, "", "Output format: ltsv or mcorpus.");

ABSL_FLAG(bool, normalize_input, true,
          "Whether to normalize the input (mecari::NormalizeText).");
ABSL_FLAG(bool, predict_accents, true, "Whether to predict pitch accents.");
ABSL_FLAG(bool, apply_markup_constraints, false,
          "Whether to apply the constraints specified in the markup. For use "
          "with --input_format=corpus");
ABSL_FLAG(bool, ignore_markup_pitch_accent, false,
          "Ignores pitch accents provided in the markup. For use with "
          "--apply_markup_constraints=true.");

namespace mecari {
namespace {

using ::mecari::filesystem::NewReadableFile;
using ::mecari::filesystem::NewWritableFile;

struct Config {
  std::string input_path;
  std::string output_path;
  bool normalize_input;
  bool predict_accents;
  bool apply_markup_constraints;
  bool ignore_markup_pitch_accent;
  CorpusFormat output_format;
};

struct Result {
  size_t index;
  absl::StatusOr<AnnotatedSentence> sentence;
};

constexpr size_t kChannelCapacity = 1000;

template <typename AnalyzerT>
absl::StatusOr<AnnotatedSentence> ProcessLine(const AnalyzerT& analyzer,
                                              const Config& config,
                                              std::string line) {
  typename AnalyzerT::lattice_type lattice;
  if (config.normalize_input) {
    ABSL_ASSIGN_OR_RETURN(line, NormalizeAndRewrite(line));
  }
  AnnotatedSentence sentence;
  ABSL_ASSIGN_OR_RETURN(
      const auto nodes,
      analyzer.Analyze(line, &lattice, /*diagnostics=*/nullptr));
  if (config.predict_accents) {
    ABSL_RETURN_IF_ERROR(
        analyzer.PredictAccents(&lattice, nodes, /*diagnostics=*/nullptr));
  }
  ABSL_RETURN_IF_ERROR(
      PopulateAnalyzerResult(lattice.text(), nodes, &sentence));
  return sentence;
}

AnnotatedSentence NormalizeSentence(const AnnotatedSentence& sentence) {
  AnnotatedSentence result;
  result.mutable_tokens()->Reserve(sentence.tokens_size());
  for (const auto& original_token : sentence.tokens()) {
    auto* token = result.add_tokens();
    *token = original_token;
    token->set_surface(gtl::ValueOrDie(NormalizeAndRewrite(token->surface())));
  }
  return result;
}

void RemoveAccentMarkup(AnnotatedSentence* sentence) {
  for (auto& token : *sentence->mutable_tokens())
    for (auto& pron_part : *token.mutable_pron_parts())
      pron_part.clear_accent();
}

template <typename AnalyzerT>
absl::StatusOr<AnnotatedSentence> ProcessLineWithMarkupConstraints(
    const AnalyzerT& analyzer, const Config& config,
    const AnnotatedSentence& input) {
  std::optional<AnnotatedSentence> transformed_input;
  typename AnalyzerT::lattice_type lattice;
  std::vector<typename AnalyzerT::NodeT*> nodes;
  if (!config.normalize_input && !config.ignore_markup_pitch_accent) {
    ABSL_ASSIGN_OR_RETURN(
        nodes, analyzer.Analyze(input, &lattice, /*diagnostics=*/nullptr));
  } else {
    transformed_input =
        config.normalize_input ? NormalizeSentence(input) : input;
    if (config.ignore_markup_pitch_accent) {
      RemoveAccentMarkup(&*transformed_input);
    }
    ABSL_ASSIGN_OR_RETURN(nodes, analyzer.Analyze(*transformed_input, &lattice,
                                                  /*diagnostics=*/nullptr));
  }
  if (config.predict_accents) {
    ABSL_RETURN_IF_ERROR(
        analyzer.PredictAccents(&lattice, nodes, /*diagnostics=*/nullptr));
  }
  AnnotatedSentence output;
  ABSL_RETURN_IF_ERROR(PopulateAnalyzerResult(
      lattice.text(), nodes, &output,
      /*use_oracle_accent=*/!config.ignore_markup_pitch_accent));
  return output;
}

absl::Status WriteSentence(const AnnotatedSentence& sentence,
                           const Config& config,
                           filesystem::WritableFile* output) {
  switch (config.output_format) {
    case CorpusFormat::LTSV: {
      for (const auto& token : sentence.tokens()) {
        ABSL_ASSIGN_OR_RETURN(std::string ltsv,
                              ToLTSV(token, kLTSVCorpusSentenceFlags));
        ABSL_RETURN_IF_ERROR(output->WriteLine(ltsv));
      }
      ABSL_RETURN_IF_ERROR(output->Write("\n"));
    } break;
    case CorpusFormat::MCORPUS: {
      std::ostringstream out;
      ABSL_RETURN_IF_ERROR(SerializeMcorpusLine(sentence, &out));
      ABSL_RETURN_IF_ERROR(output->Write(out.str()));
    } break;
  }
  return absl::OkStatus();
}

template <typename AnalyzerT>
absl::Status ProcessPlainText(const AnalyzerT& analyzer, const Config& config) {
  ABSL_ASSIGN_OR_RETURN(auto input, NewReadableFile(config.input_path));
  ABSL_ASSIGN_OR_RETURN(auto output, NewWritableFile(config.output_path));
  {
    thread::TreeOptions tree_options;
    tree_options.set_max_cpu_slots(thread::DefaultDomain()->max_concurrency());
    thread::NewTree(tree_options, [&]() {
      thread::Channel<Result> results_channel(kChannelCapacity);

      thread::Fiber consumer([&]() {
        absl::flat_hash_map<size_t, absl::StatusOr<AnnotatedSentence>> buffer;
        size_t next_expected_index = 0;
        Result res;
        while (results_channel.reader()->Read(&res)) {
          buffer[res.index] = std::move(res.sentence);
          decltype(buffer.begin()) it;
          while ((it = buffer.find(next_expected_index)) != buffer.end()) {
            const absl::StatusOr<AnnotatedSentence>& result = it->second;
            CHECK_OK(result.status());
            CHECK_OK(WriteSentence(*result, config, output.get()));
            buffer.erase(it);
            ++next_expected_index;
          }
        }
      });

      thread::BoundedBundle tasks(NumCPUs());
      std::string line;
      size_t current_index = 0;
      while (true) {
        const auto has_line = input->ReadLine(line);
        CHECK_OK(has_line.status());
        if (!*has_line) break;
        if (line.empty()) continue;
        size_t index = current_index++;
        tasks.Add([&analyzer, &config, line = std::move(line), &results_channel,
                   index] {
          results_channel.writer()->Write(
              {index, ProcessLine(analyzer, config, std::move(line))});
        });
      }
      tasks.JoinAll();
      results_channel.writer()->Close();
      consumer.Join();
    })->Join();
  }
  return output->Close();
}

template <typename AnalyzerT>
absl::Status ProcessCorpus(const AnalyzerT& analyzer, const Config& config) {
  TrainingCorpus corpus;
  // TODO: The input file(s) should be streamed in.
  CHECK_OK(io::LoadTrainingCorpusFromFile(config.input_path, &corpus));
  ABSL_ASSIGN_OR_RETURN(auto output, NewWritableFile(config.output_path));
  {
    thread::TreeOptions tree_options;
    tree_options.set_max_cpu_slots(thread::DefaultDomain()->max_concurrency());
    thread::NewTree(tree_options, [&]() {
      thread::Channel<Result> results_channel(kChannelCapacity);

      thread::Fiber consumer([&]() {
        absl::flat_hash_map<size_t, absl::StatusOr<AnnotatedSentence>> buffer;
        size_t next_expected_index = 0;
        Result res;
        while (results_channel.reader()->Read(&res)) {
          buffer[res.index] = std::move(res.sentence);
          decltype(buffer.begin()) it;
          while ((it = buffer.find(next_expected_index)) != buffer.end()) {
            const absl::StatusOr<AnnotatedSentence>& result = it->second;
            CHECK_OK(result.status());
            CHECK_OK(WriteSentence(*result, config, output.get()));
            buffer.erase(it);
            ++next_expected_index;
          }
        }
      });

      thread::BoundedBundle tasks(NumCPUs());
      size_t current_index = 0;
      for (const auto& input_sentence : corpus.sentences()) {
        size_t index = current_index++;
        tasks.Add([&analyzer, &config, &input_sentence, &results_channel,
                   index] {
          absl::StatusOr<AnnotatedSentence> result;
          if (config.apply_markup_constraints) {
            result = ProcessLineWithMarkupConstraints(analyzer, config,
                                                      input_sentence);
          } else {
            result = ProcessLine(analyzer, config, Detokenize(input_sentence));
          }
          results_channel.writer()->Write({index, std::move(result)});
        });
      }
      tasks.JoinAll();
      results_channel.writer()->Close();
      consumer.Join();
    })->Join();
  }
  return output->Close();
}

}  // namespace
}  // namespace mecari

int main(int argc, char* argv[]) {
  InitGoogle(argv[0], &argc, &argv, true);

  std::string input_path = absl::GetFlag(FLAGS_input);
  QCHECK(!input_path.empty()) << "--input is required";
  std::string output_path = absl::GetFlag(FLAGS_output);
  QCHECK(!output_path.empty()) << "--output is required";

  const std::string input_format_flag = absl::GetFlag(FLAGS_input_format);
  bool input_is_plain = false;
  if (input_format_flag == "plain") {
    input_is_plain = true;
  } else if (input_format_flag == "corpus") {
    input_is_plain = false;
  } else if (input_format_flag == "detect") {
    input_is_plain =
        !mecari::CorpusFormatFromFlags("input", input_path, input_format_flag)
             .ok();
  } else {
    LOG(FATAL) << "Invalid --input_format " << input_format_flag;
  }

  std::string output_format_flag = absl::GetFlag(FLAGS_output_format);
  if (output_format_flag.empty()) {
    output_format_flag =
        absl::StartsWith(output_path, "/dev/") ? "mcorpus" : "detect";
  }
  const auto output_format = mecari::GetCorpusFormatFromFlagsOrDie(
      "output", output_path, output_format_flag);

  mecari::Config config = {input_path,
                           output_path,
                           absl::GetFlag(FLAGS_normalize_input),
                           absl::GetFlag(FLAGS_predict_accents),
                           absl::GetFlag(FLAGS_apply_markup_constraints),
                           absl::GetFlag(FLAGS_ignore_markup_pitch_accent),
                           output_format};

  CHECK_OK(mecari::LoadJapaneseAnalyzer(
      absl::GetFlag(FLAGS_model), [&](auto analyzer) {
        if (input_is_plain) {
          return mecari::ProcessPlainText(analyzer, config);
        } else {
          return mecari::ProcessCorpus(analyzer, config);
        }
      }));

  return 0;
}
