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

#ifndef MECARI_IMPORTERS_RESEGMENT_CORPUS_H_
#define MECARI_IMPORTERS_RESEGMENT_CORPUS_H_

#include <algorithm>
#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "gloop/base/sysinfo.h"
#include "gloop/thread/fiber/contrib/bounded_bundle/bounded_bundle.h"
#include "gloop/util/gtl/value_or_die.h"
#include "mecari/corpus.pb.h"
#include "mecari/corpus/concatenate_corpora.h"
#include "mecari/corpus/resegment_sentence.h"
#include "mecari/input_normalization.h"
#include "mecari/japanese_analyzer_file_loader.h"

namespace mecari::import {

// Re-segments the given corpus using the given `analyzer`.
//
// This method may also canonicalize prons if a fuzzy match is present
// in the lattice.
//
// `summary_prefix` is added to the summary field for debugging purpose.
template <typename AnalyzerT>
absl::Status ResegmentCorpus(const AnalyzerT& analyzer,
                             const TrainingCorpus& input_corpus,
                             absl::string_view summary_prefix,
                             TrainingCorpus* output_corpus,
                             TrainingCorpus* failed_output_corpus,
                             ResegmentStats* stats = nullptr) {
  const std::size_t num_inputs = input_corpus.sentences_size();
  std::vector<absl::StatusOr<TrainingCorpus>> outputs(num_inputs);
  std::vector<TrainingCorpus> failed_outputs(num_inputs);
  std::vector<ResegmentStats> sentence_stats(stats != nullptr ? num_inputs : 0);
  {
    {
      thread::BoundedBundle bundle(NumCPUs());
      for (std::size_t i = 0; i < num_inputs; ++i) {
        bundle.Add([&outputs, &failed_outputs, &sentence_stats, &analyzer,
                    &input_corpus, summary_prefix, stats, i]() {
          TrainingCorpus output, failed_output;
          ResegmentStats* local_stats =
              stats != nullptr ? &sentence_stats[i] : nullptr;
          auto status = ResegmentSentence(
              analyzer, input_corpus.sentences(i), summary_prefix,
              /*fallback_without_accents=*/true, &output, &failed_output,
              /*report_inserted_nodes=*/false, local_stats);
          if (status.ok()) {
            outputs[i] = std::move(output);
            failed_outputs[i] = std::move(failed_output);
          } else {
            outputs[i] = std::move(status);
          }
        });
      }
      bundle.JoinAll();
    }
  }
  ABSL_RETURN_IF_ERROR(ConcatenateCorpora(outputs, output_corpus));
  ConcatenateCorpora(failed_outputs, failed_output_corpus);
  if (stats != nullptr) {
    for (const ResegmentStats& s : sentence_stats) *stats += s;
  }
  return absl::OkStatus();
}

// Re-segments the corpus using an Analyzer constructed from `model_proto`.
inline absl::Status ResegmentCorpus(std::string model_data,
                                    const TrainingCorpus& input_corpus,
                                    absl::string_view summary_prefix,
                                    TrainingCorpus* output_corpus,
                                    TrainingCorpus* failed_output_corpus,
                                    ResegmentStats* stats = nullptr) {
  return LoadJapaneseAnalyzer(
      std::make_unique<std::string>(std::move(model_data)), [=](auto analyzer) {
        return ResegmentCorpus(analyzer, input_corpus, summary_prefix,
                               output_corpus, failed_output_corpus, stats);
      });
}

inline void NormalizeCorpus(TrainingCorpus* corpus) {
  for (auto& sentence : *corpus->mutable_sentences()) {
    for (auto& token : *sentence.mutable_tokens()) {
      token.set_surface(gtl::ValueOrDie(NormalizeAndRewrite(token.surface())));
    }
  }
}

}  // namespace mecari::import

#endif  // MECARI_IMPORTERS_RESEGMENT_CORPUS_H_
