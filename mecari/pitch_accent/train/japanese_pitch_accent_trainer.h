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

#ifndef MECARI_PITCH_ACCENT_TRAIN_JAPANESE_PITCH_ACCENT_TRAINER_H_
#define MECARI_PITCH_ACCENT_TRAIN_JAPANESE_PITCH_ACCENT_TRAINER_H_

#include <cstddef>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "absl/log/log.h"
#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "flatbuffers/flatbuffer_builder.h"
#include "gloop/base/sysinfo.h"
#include "gloop/strings/numbers.h"
#include "gloop/thread/fiber/contrib/bounded_bundle/bounded_bundle.h"
#include "mecari/corpus.pb.h"
#include "mecari/corpus/concatenate_corpora.h"
#include "mecari/corpus/resegment_sentence.h"
#include "mecari/corpus/sentence_has_accents.h"
#include "mecari/japanese_lattice_mecari.h"
#include "mecari/japanese_lattice_populator_resources.h"
#include "mecari/japanese_model.pb.h"
#include "mecari/japanese_node_mecari.h"
#include "mecari/pitch_accent/japanese_accent_feature_extractor.h"
#include "mecari/pitch_accent/japanese_accent_feature_extractor.lite.fbs.h"
#include "mecari/pitch_accent/train/japanese_analyzer_with_linear_accent_scorer_for_train.h"
#include "mecari/trainer_common.h"
#include "mecari/trainer_lattice_builder.h"
#include "subako_nlp/structured_perceptron/concurrent_feature_collector.h"
#include "subako_nlp/structured_perceptron/evaluation.pb.h"
#include "subako_nlp/structured_perceptron/feature.h"
#include "subako_nlp/structured_perceptron/mutable_feature_weights.h"
#include "subako_nlp/structured_perceptron/trainer/instance.h"
#include "subako_nlp/structured_perceptron/trainer/online_trainer.h"

namespace mecari {

// Builds lattices. Owns the allocator.
template <typename AnalyzerT>
class PitchAccentTrainerLatticeBuilder
    : public BaseTrainerLatticeBuilder<AnalyzerT> {
  using Base = BaseTrainerLatticeBuilder<AnalyzerT>;

 public:
  using Base::BaseTrainerLatticeBuilder;
  using typename Base::analyzer_type;
  using typename Base::LatticeT;

  PitchAccentTrainerLatticeBuilder(
      PitchAccentTrainerLatticeBuilder&&) noexcept = default;

  // Builds a lattice for the pitch accent trainer.
  // The builder must outlive the lattice.
  absl::Status Build(const AnnotatedSentence& sentence, LatticeT& lattice,
                     TextDictionary* unknown_tokens) {
    ABSL_RETURN_IF_ERROR(BaseTrainerLatticeBuilder<AnalyzerT>::Build(
        sentence, lattice, unknown_tokens));
    const AnalyzerT& analyzer = Base::analyzer();

    lattice.set_annotation_mismatch_allowed(false);
    lattice.set_annotation_inserted_allowed(true);
    ABSL_RETURN_IF_ERROR(analyzer.PrepareForFindBestPath(
        sentence, &lattice, unknown_tokens, /*diagnostics=*/nullptr));
    lattice.ShrinkToFit();
    return absl::OkStatus();
  }
};

class AccentStructuredLearningInstance : public subako_nlp::InstanceInterface {
 public:
  AccentStructuredLearningInstance(
      bool is_test,
      JapaneseAnalyzerWithLinearAccentScorerForTrain<JapaneseLatticeMecari>*
          analyzer,
      JapaneseLatticeMecari lattice, std::size_t shard_id = 0);

  AccentStructuredLearningInstance() = delete;
  ~AccentStructuredLearningInstance() override = default;

  void ThreadSafeInit();
  void AllocateOracleAccentLabelFeatureVectors();
  void PopulateFeatureVectors();
  void SortFeatureVectors();

  std::size_t shard_id() const { return shard_id_; }

  // Decode methods perform Viterbi search with `weights` and
  // Returns gradient, loss, and per-instance metric.
  Result Decode(
      const subako_nlp::FloatFeatureWeightVector& weight_vector) override;

  // Computes ConfusionMatrix from the `oracle` and `predicted` node
  // sequence.
  static void Evaluate(const std::vector<JapaneseNodeMecari*>& oracle,
                       subako_nlp::evaluation::ConfusionMatrix* cmatrix);

 private:
  void DecodeEdges();

  const bool is_test_;
  JapaneseAnalyzerWithLinearAccentScorerForTrain<JapaneseLatticeMecari>*
      analyzer_ = nullptr;
  JapaneseLatticeMecari lattice_;
  std::size_t shard_id_ = 0;
  std::vector<JapaneseNodeMecari*> oracle_nodes_;
  subako_nlp::InstanceInterface::Result result_;
};

class PitchAccentTrainer {
 public:
  using AnalyzerT =
      JapaneseAnalyzerWithLinearAccentScorerForTrain<JapaneseLatticeMecari>;

  PitchAccentTrainer(
      const JapaneseLatticePopulatorResources& lattice_populator_resources,
      const JapaneseTrainerSpec& trainer_spec,
      const JapaneseAccentFeatureExtractorData* initial_model_data);

  void set_analyzer(AnalyzerT* analyzer) { analyzer_ = analyzer; }

  absl::Status AddCorpus(bool is_test, TrainingCorpus&& corpus);

  absl::StatusOr<flatbuffers::FlatBufferBuilder> Train(
      const JapaneseTrainerSpec& trainer_spec,
      std::size_t num_lattice_builder_threads,
      JapaneseModelMetadata* metadata_proto);

  JapaneseAccentFeatureExtractor* mutable_feature_extractor() {
    return feature_extractor_.get();
  }

  bool has_training_examples() const { return HasPitchLabels(train_corpus_); }

  bool has_validation_examples() const { return HasPitchLabels(test_corpus_); }

  std::size_t num_examples() const {
    return train_corpus_.sentences_size() + test_corpus_.sentences_size();
  }

  static constexpr char kTrainTimerName[] = "train-accent";

 private:
  // Resegmentation can leave unlabeled fragments around a failed span.
  static bool HasPitchLabels(const TrainingCorpus& corpus) {
    for (const auto& sentence : corpus.sentences()) {
      if (SentenceHasAccents(sentence)) return true;
    }
    return false;
  }

  void RepopulateFeatureVectors();
  absl::Status BuildLearningInstances(bool is_test);

  TrainingCorpus train_corpus_;
  TrainingCorpus test_corpus_;

  std::unique_ptr<subako_nlp::OnlineTrainer> online_trainer_;
  std::unique_ptr<subako_nlp::ConcurrentFeatureCollector>
      concurrent_feature_collector_;
  std::unique_ptr<subako_nlp::MutableFeatureWeights> mutable_feature_weights_;
  std::unique_ptr<JapaneseAccentFeatureExtractor> feature_extractor_;
  JapaneseAnalyzerWithLinearAccentScorerForTrain<JapaneseLatticeMecari>*
      analyzer_ = nullptr;
  const JapaneseAccentFeatureExtractorData* initial_model_data_ = nullptr;
  std::optional<BaseParallelTrainerLatticeBuilder<
      PitchAccentTrainerLatticeBuilder<AnalyzerT>>>
      lattice_builder_;
};

std::vector<const AnnotatedSentence*> GetPitchAccentExamples(
    const TrainingCorpus& corpus);
std::vector<const AnnotatedSentence*> GetPitchAccentExamples(
    const std::vector<const AnnotatedSentence*>& examples);

template <typename AnalyzerT>
absl::Status ResegmentPitchAccentExamples(
    const AnalyzerT& analyzer,
    const std::vector<const AnnotatedSentence*>& accent_examples,
    TrainingCorpus& output_corpus, TrainingCorpus& failed_output_corpus) {
  const std::size_t num_inputs = accent_examples.size();
  std::vector<absl::StatusOr<TrainingCorpus>> outputs(num_inputs);
  std::vector<TrainingCorpus> failed_outputs(num_inputs);
  LOG(INFO) << "Re-segmenting " << strings::SimpleItoaWithCommas(num_inputs)
            << " pitch accent examples...";
  {
    thread::BoundedBundle bundle(NumCPUs());
    for (std::size_t i = 0; i < num_inputs; ++i) {
      bundle.Add([&outputs, &failed_outputs, &analyzer, &accent_examples, i]() {
        TrainingCorpus output, failed_output;
        auto status = ResegmentSentence(
            analyzer, *accent_examples[i], /*summary_prefix=*/"",
            /*fallback_without_accents=*/false, &output, &failed_output);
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
  ABSL_RETURN_IF_ERROR(ConcatenateCorpora(outputs, &output_corpus));
  ConcatenateCorpora(failed_outputs, &failed_output_corpus);
  return absl::OkStatus();
}

template <typename AnalyzerT, typename CorpusT>
absl::Status GetAndResegmentPitchAccentExamples(
    const AnalyzerT& analyzer, const CorpusT& input_corpus,
    TrainingCorpus& output_corpus, TrainingCorpus& failed_output_corpus) {
  return ResegmentPitchAccentExamples(analyzer,
                                      GetPitchAccentExamples(input_corpus),
                                      output_corpus, failed_output_corpus);
}

}  // namespace mecari

#endif  // MECARI_PITCH_ACCENT_TRAIN_JAPANESE_PITCH_ACCENT_TRAINER_H_
