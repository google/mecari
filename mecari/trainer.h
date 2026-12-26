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

#ifndef MECARI_TRAINER_H_
#define MECARI_TRAINER_H_

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "absl/base/nullability.h"
#include "absl/container/flat_hash_set.h"
#include "absl/log/check.h"
#include "absl/log/log.h"
#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "absl/synchronization/mutex.h"
#include "absl/types/span.h"
#include "flatbuffers/flatbuffer_builder.h"
#include "mecari/corpus.pb.h"
#include "mecari/evaluator.h"
#include "mecari/japanese_analyzer_linear_for_train.h"
#include "mecari/japanese_feature_extractor.h"
#include "mecari/japanese_lattice_mecari.h"
#include "mecari/japanese_lattice_populator_resources.h"
#include "mecari/japanese_model.pb.h"
#include "mecari/japanese_model_linear.lite.fbs.h"
#include "mecari/japanese_nodes_to_sentence.h"
#include "mecari/model.pb.h"
#include "mecari/pitch_accent/train/japanese_pitch_accent_trainer.h"
#include "mecari/trainer_common.h"
#include "mecari/trainer_lattice_builder.h"
#include "subako_nlp/structured_perceptron/concurrent_feature_collector.h"
#include "subako_nlp/structured_perceptron/evaluation.pb.h"
#include "subako_nlp/structured_perceptron/feature.h"
#include "subako_nlp/structured_perceptron/feature_indexer.h"
#include "subako_nlp/structured_perceptron/mutable_feature_weights.h"
#include "subako_nlp/structured_perceptron/trainer/instance.h"
#include "subako_nlp/structured_perceptron/trainer/online_trainer.h"

namespace mecari {

template <typename AnalyzerT>
class TrainerLatticeBuilder : public BaseTrainerLatticeBuilder<AnalyzerT> {
  using Base = BaseTrainerLatticeBuilder<AnalyzerT>;

 public:
  using typename Base::analyzer_type;
  using typename Base::LatticeT;

  explicit TrainerLatticeBuilder(const AnalyzerT* analyzer,
                                 bool populate_best_path_features = true)
      : Base(analyzer),
        populate_best_path_features_(populate_best_path_features) {}

  // Builds a lattice. The builder must outlive the lattice.
  //
  // `unknown_tokens` stores the UNK tokens that are added to the lattice to
  // keep lattice consistent.
  absl::Status Build(const AnnotatedSentence& sentence, LatticeT& lattice,
                     TextDictionary* unknown_tokens) {
    ABSL_RETURN_IF_ERROR(BaseTrainerLatticeBuilder<AnalyzerT>::Build(
        sentence, lattice, unknown_tokens));
    const AnalyzerT& analyzer = Base::analyzer();
    ABSL_RETURN_IF_ERROR(
        analyzer.PopulateNodes(sentence, &lattice, unknown_tokens));

    lattice.ShrinkToFit();  // Reduces the total memory usage.
    return absl::OkStatus();
  }

 private:
  bool populate_best_path_features_;
};

// Template deduction guide.
template <typename AnalyzerT>
explicit TrainerLatticeBuilder(const AnalyzerT*, bool = true, bool = true)
    -> TrainerLatticeBuilder<AnalyzerT>;

template <typename AnalyzerT>
using ParallelTrainerLatticeBuilder =
    BaseParallelTrainerLatticeBuilder<TrainerLatticeBuilder<AnalyzerT>>;

// Data shared among all training instances.
struct StructuredLearningInstanceSharedData {
  bool populate_best_path_features;
  TrainerSharedTransientBuffer* transient;
};

// One instance corresponds to one annotated sentence.
template <typename AnalyzerT = JapaneseAnalyzerLinearForTrain<
              JapaneseLatticeMecari, JapaneseFeatureExtractor>>
class StructuredLearningInstance : public subako_nlp::InstanceInterface {
 public:
  using LatticeT = typename AnalyzerT::lattice_type;
  using NodeT = typename LatticeT::value_type;

  StructuredLearningInstance(bool is_test, const AnalyzerT& analyzer,
                             const AnnotatedSentence& oracle,
                             JapaneseLatticeMecari&& lattice,
                             std::size_t shard_id,
                             StructuredLearningInstanceSharedData* shared,
                             std::size_t instance_index)
      : is_test_(is_test),
        analyzer_(&analyzer),
        shared_(shared),
        lattice_(std::move(lattice)),
        shard_id_(shard_id),
        example_summary_(oracle.tokens(0).summary()),
        instance_index_(instance_index) {}

  StructuredLearningInstance() = delete;
  ~StructuredLearningInstance() override = default;

  // The thread-safe part of initialization.
  void ThreadSafeInit() {
    if (shared_->populate_best_path_features) PopulateFeatureVectors();
    InitOraclePath();
    if (shared_->populate_best_path_features && !is_test_) InitMarginBonus();
    lattice_.ClearSettings();
  }

  // Decode methods perform Viterbi search with `weights` and
  // Returns gradient, loss, and per-instance metric.
  Result Decode(
      const subako_nlp::FloatFeatureWeightVector& weight_vector) override {
    if (oracle_nodes_.empty()) return result_;

    // Decode without the annotation constraint to obtain the predicted
    // nodes.
    lattice_.set_annotation_mismatch_allowed(true);

    // Calculate loss and gradient with margin bonus.
    if (!is_test_) {
      analyzer_->PopulateScoreWithMarginBonus(&lattice_);
      const auto predicted_nodes = analyzer_->FindBestPath(lattice_);
      QCHECK(!predicted_nodes.empty()) << "Predicted node unreachable";

      // The loss takes the recall and precision trade-off into account.
      // To ignore the effect of sentence length, we use the raw false positive
      // and false negative numbers.
      Evaluate(oracle_nodes_, predicted_nodes, &result_.cmatrix,
               shared_->transient);
      result_.loss =
          result_.cmatrix.false_positive() + result_.cmatrix.false_negative();

      if (result_.loss > 0) {
        GetGradientVector(oracle_nodes_, predicted_nodes, &result_.gradient);
      } else {
        result_.gradient.clear();
      }
    }

    // Calculate accuracy without margin bonus.
    CHECK_OK(analyzer_->PopulateScore(&lattice_));
    const auto predicted_nodes = analyzer_->FindBestPath(lattice_);
    Evaluate(oracle_nodes_, predicted_nodes, &result_.cmatrix,
             shared_->transient);

    return result_;
  }

  // Populates predicted sentence at the end of training.
  //
  // This method is called in parallel across instances.
  // For thread-safety, the feature indexers must be frozen first.
  void PopulatePredictedAndOracle(AnnotatedSentence* predicted_sentence,
                                  AnnotatedSentence* oracle_sentence) {
    // This shouldn't normally happen but is possible in dev mode where
    // the dictionary may not contain the data present in the corpus.
    if (oracle_nodes_.empty()) return;

    // Obtain predicted best path.
    {
      // We assume that scores and feature vectors are already populated
      // for all nodes.

      lattice_.set_annotation_inserted_allowed(false);
      lattice_.set_annotation_mismatch_allowed(true);

      const auto best_path = analyzer_->FindBestPath(lattice_);
      QCHECK(!best_path.empty()) << "Predicted node unreachable:\n"
                                 << example_summary_ << "\n"
                                 << lattice_.text().str() << "\n"
                                 << lattice_.DebugString();
      CHECK_OK(PopulateAnalyzerResult(lattice_.text(), best_path,
                                      predicted_sentence,
                                      /*use_oracle_accent=*/false));
    }

    // Obtain the best path under oracle constraints.
    {
      // No need to call `PopulateScore` because the scores are already there
      // from the last round of decoding.
      CHECK_OK(PopulateAnalyzerResult(lattice_.text(), oracle_nodes_,
                                      oracle_sentence,
                                      /*use_oracle_accent=*/false));
      if (!oracle_sentence->tokens().empty())
        oracle_sentence->mutable_tokens(0)->set_summary(example_summary_);
    }
  }

  // Computes ConfusionMatrix from the `oracle` and `predicted` node
  // sequence.
  static void Evaluate(const std::vector<NodeT*>& oracle,
                       const std::vector<NodeT*>& predicted,
                       subako_nlp::evaluation::ConfusionMatrix* cmatrix,
                       TrainerSharedTransientBuffer* transient) {
    CHECK(!oracle.empty());
    CHECK(!predicted.empty());

    int oracle_size = 0;
    int predicted_size = 0;
    int true_positive_size = 0;
    auto& in_oracle = *transient->nodeset_buffer();

    for (const auto* node : oracle) {
      if (node->has_attribute(NodeT::PARTIAL_NODE)) continue;
      ++oracle_size;
      in_oracle.insert(node);
    }

    for (const auto* node : predicted) {
      if (node->has_attribute(NodeT::PARTIAL_NODE)) continue;
      ++predicted_size;
      if (in_oracle.contains(node)) ++true_positive_size;
    }

    cmatrix->Clear();
    cmatrix->set_true_positive(true_positive_size);
    cmatrix->set_false_negative(oracle_size - true_positive_size);
    cmatrix->set_false_positive(predicted_size - true_positive_size);
    if (cmatrix->false_positive() == 0 && cmatrix->false_negative() == 0)
      cmatrix->set_exact(1);
  }

  // Computes the gradient vector from the `oracle` and `predicted` node
  // sequence.
  static void GetGradientVector(const std::vector<NodeT*>& oracle,
                                const std::vector<NodeT*>& predicted,
                                subako_nlp::IndexedFloatFeatureVector* grad) {
    CHECK(!oracle.empty());
    CHECK(!predicted.empty());

    grad->clear();

    // Merge-walk both paths by position. Skip shared nodes (true positives)
    // entirely; only accumulate gradient for differing nodes.
    // Do not populate gradient from PARTIAL nodes.
    size_t p_i = 0;
    size_t o_i = 0;
    while (p_i < predicted.size() && o_i < oracle.size()) {
      const NodeT& p_node = *predicted[p_i];
      const NodeT& o_node = *oracle[o_i];

      if (&p_node == &o_node) {
        // Shared node: true positive, no gradient contribution.
        ++p_i;
        ++o_i;
      } else if (p_node.begin() < o_node.begin()) {
        if (!p_node.has_attribute(NodeT::PARTIAL_NODE)) {
          for (const auto [index, value] : p_node.feature_vector) {
            grad->push_back({index, -value});
          }
        }
        ++p_i;
      } else if (p_node.begin() > o_node.begin()) {
        if (!o_node.has_attribute(NodeT::PARTIAL_NODE)) {
          for (const auto [index, value] : o_node.feature_vector) {
            grad->push_back({index, value});
          }
        }
        ++o_i;
      } else {
        // Same begin(), different node.
        if (!p_node.has_attribute(NodeT::PARTIAL_NODE)) {
          for (const auto [index, value] : p_node.feature_vector) {
            grad->push_back({index, -value});
          }
        }
        if (!o_node.has_attribute(NodeT::PARTIAL_NODE)) {
          for (const auto [index, value] : o_node.feature_vector) {
            grad->push_back({index, value});
          }
        }
        ++p_i;
        ++o_i;
      }
    }
    while (p_i < predicted.size()) {
      const NodeT& p_node = *predicted[p_i++];
      if (p_node.has_attribute(NodeT::PARTIAL_NODE)) continue;
      for (const auto [index, value] : p_node.feature_vector) {
        grad->push_back({index, -value});
      }
    }
    while (o_i < oracle.size()) {
      const NodeT& o_node = *oracle[o_i++];
      if (o_node.has_attribute(NodeT::PARTIAL_NODE)) continue;
      for (const auto [index, value] : o_node.feature_vector) {
        grad->push_back({index, value});
      }
    }

    grad->Compress();
  }

  void set_analyzer(const AnalyzerT* absl_nonnull analyzer) {
    analyzer_ = analyzer;
  }
  std::vector<NodeT*>* oracle_nodes() { return &oracle_nodes_; }
  LatticeT* mutable_lattice() { return &lattice_; }
  std::size_t shard_id() const { return shard_id_; }

  // Populates all the feature vectors. Thread-safe when sharded by builder.
  // Requires: Analyzer's feature indexer `id` method is thread-safe.
  void PopulateFeatureVectors() {
    // Temporally disable partial parsing mode to obtain complete feature
    // vector.
    lattice_.set_annotation_mismatch_allowed(true);
    lattice_.set_annotation_inserted_allowed(true);

    // Populate feature vectors for all the nodes that are used for training.
    // The feature vectors will not change until the end of the training.
    CHECK_OK(analyzer_->PopulateFeatureVectorsForTrain(&lattice_));
  }

  // Sorts feature vectors by index for consistent training outcomes.
  void SortFeatureVectors() {
    analyzer_->SortFeatureVectorsForTrain(&lattice_);
  }

  // Sets `oracle_nodes` to the best path under oracle constraints. Thread-safe.
  void UpdateOraclePath() {
    // Obtain the oracle nodes.
    lattice_.set_annotation_mismatch_allowed(false);
    lattice_.set_annotation_inserted_allowed(true);
    oracle_nodes_ = analyzer_->FindBestPath(lattice_);
  }

 private:
  void InitOraclePath() {
    UpdateOraclePath();

    // TODO: oracle_nodes_ should not be empty. constraint_node causes
    // empty results.
    LOG_IF(WARNING, oracle_nodes_.empty()) << "Oracle node unreachable:\n"
                                           << example_summary_ << "\nLattice:\n"
                                           << lattice_.DebugString();
  }

  // Adds margin bonus to all non-oracle nodes. Thread-safe.
  void InitMarginBonus() {
    // Here we use a margin-based structured training to make the model more
    // robust. The idea is simple. Given all the nodes in the lattice, adds an
    // extra bonus to the node score when the node is NOT oracle. The trainer
    // needs to find the weights so that the score exceeds this bonus score.
    absl::flat_hash_set<const NodeT*> best(oracle_nodes_.begin(),
                                           oracle_nodes_.end());
    for (auto& node : lattice_.each_begin_node()) {
      if (best.contains(&node))
        node.remove_attribute(NodeT::MARGIN_BONUS_NODE);
      else
        node.add_attribute(NodeT::MARGIN_BONUS_NODE);
    }
  }

  const bool is_test_;
  const AnalyzerT* analyzer_ = nullptr;
  StructuredLearningInstanceSharedData* shared_ = nullptr;
  LatticeT lattice_;
  std::size_t shard_id_ = 0;
  std::string example_summary_;
  subako_nlp::InstanceInterface::Result result_;
  std::vector<NodeT*> oracle_nodes_;

  // only set if populate_best_path_features is true
  std::size_t instance_index_;
};

// Template deduction guide.
template <typename AnalyzerT>
StructuredLearningInstance(bool, const AnalyzerT&, const AnnotatedSentence&,
                           JapaneseLatticeMecari&&, std::size_t,
                           StructuredLearningInstanceSharedData*, std::size_t)
    -> StructuredLearningInstance<AnalyzerT>;

class Trainer {
 public:
  using AnalyzerT = JapaneseAnalyzerLinearForTrain<>;

  explicit Trainer(const TrainerSpec* initial_trainer_spec,
                   const JapaneseAnalyzerWithLinearNodeAndAccentScorerData*
                       initial_model_data);
  virtual ~Trainer();

  // As proto3 has no default value support, here feeds default values.
  static void MaybePopulateDefaultTrainerSpec(
      JapaneseTrainerSpec* japanese_trainer_spec);

  // Returns the current status.
  absl::Status status() const;

  // Adds annotated sentence to the trainer.
  // The trainer takes ownership of the lattice.
  // The lattice's allocator must outlive the lattice.
  absl::Status Add(bool is_test, std::size_t index,
                   const AnnotatedSentence& oracle,
                   JapaneseLatticeMecari&& lattice, std::size_t shard_id,
                   StructuredLearningInstanceSharedData* shared_data);

  // Performs training with the current data and returns
  // new trained model.
  struct TrainResult {
    std::optional<flatbuffers::FlatBufferBuilder> node_scorer;
    std::optional<flatbuffers::FlatBufferBuilder> accent_scorer;
    ModelMetadata model_metadata;
    subako_nlp::evaluation::Metrics eval_metrics;
    subako_nlp::evaluation::Metrics test_eval_metrics;
    std::string eval_diff;
    std::string test_eval_diff;
  };
  absl::StatusOr<TrainResult> Train(
      const TrainerSpec& trainer_spec, std::size_t num_lattice_builder_threads,
      const TextDictionary& dictionary_entries_to_add_after_path_training,
      TextDictionary& text_dictionary);

  absl::StatusOr<flatbuffers::FlatBufferBuilder> BuildModelData(
      const TrainResult& train_result, const TextDictionary& text_dictionary);

  // Populates predicted and oracle train/test corpora.
  // `Train` must be called first.
  absl::Status PopulatePredictedAndOracleCorpora(
      TrainResult* result, const TrainerSpec& trainer_spec);

  void Resize(std::size_t num_sentences);
  void ResizeTest(std::size_t num_sentences);

  void InitLatticeBuilder(std::size_t num_lattice_builder_threads);

  // Prepares a dataset for training, in parallel.
  absl::Status PrepareDataset(TrainingCorpus& corpus, bool is_test,
                              TextDictionary& unknown_tokens,
                              StructuredLearningInstanceSharedData& shared_data,
                              std::size_t warmup_size = 0);

  // Return the size of training data.
  int size() const;

  // Return the size of test data.
  int test_size() const;

  const AnalyzerT& analyzer() const { return *analyzer_; }

  bool populate_best_path_features() const {
    return !japanese_trainer_spec_.path_trainer_spec().skip_train();
  }

  StructuredLearningInstanceSharedData MakeSharedData();
  StructuredLearningInstanceSharedData MakeSharedTestData();

  // Performs training with `trainer_spec`.
  // trainer_spec.(training_data|dictionary_data|model_prefix) are used.
  static absl::Status RunTrainPipeline(
      const TrainerSpec& trainer_spec,
      std::size_t num_lattice_builder_threads = 8);

  void SetAccentOnlyTrainingData(const TrainingCorpus& corpus) {
    accent_only_training_data_ = &corpus;
  }
  void SetAccentOnlyTestData(const TrainingCorpus& corpus) {
    accent_only_test_data_ = &corpus;
  }

  template <typename Iter>
  void SetPrunedSentences(Iter begin, Iter end) {
    pruned_sentences_.assign(begin, end);
  }

  void SetEvaluationCorpora(const TrainingCorpus* train_corpus,
                            const TrainingCorpus* test_corpus) {
    eval_train_corpus_ = train_corpus;
    eval_test_corpus_ = test_corpus;
  }

 private:
  absl::Status ProcessCorpusForEvaluation(
      absl::Span<const std::unique_ptr<subako_nlp::InstanceInterface>>
          instances,
      const TrainingCorpus& oracle_corpus, absl::string_view prefix,
      subako_nlp::evaluation::Metrics* out_metrics, std::string* out_diff);

  void ProcessInstanceForEvaluation(
      subako_nlp::InstanceInterface* instance, std::size_t sentence_index,
      const AnnotatedSentence& oracle_sentence,
      mecari::evaluation::AllMetricAggregator* metric_aggregator,
      std::string* out_diff_entry);

  absl::Status AddPitchAccentExamplesFromCommonCorpora(
      bool is_test, const TrainerSpec& trainer_spec);
  absl::Status AddPitchAccentOnlyExamples(bool is_test);
  absl::Status AddPitchAccentCorpus(bool is_test, const TrainingCorpus& corpus);

  void RepopulateFeatureVectors();

  TrainerSpec trainer_spec_;
  const JapaneseAnalyzerWithLinearNodeAndAccentScorerData* initial_model_data_ =
      nullptr;
  OwnedJapaneseLatticePopulatorResources lattice_populator_resources_;

  // Pitch-accent only corpora.
  const TrainingCorpus* accent_only_training_data_ = nullptr;
  const TrainingCorpus* accent_only_test_data_ = nullptr;

  // Optional in-memory corpora for post-path-training evaluation (used when
  // inputs were re-segmented in memory during uptraining).
  const TrainingCorpus* eval_train_corpus_ = nullptr;
  const TrainingCorpus* eval_test_corpus_ = nullptr;

  std::vector<AnnotatedSentence> pruned_sentences_;

  std::unique_ptr<subako_nlp::ConcurrentFeatureCollector>
      concurrent_feature_collector_;
  std::unique_ptr<subako_nlp::MutableFeatureWeights> mutable_feature_weights_;
  std::unique_ptr<subako_nlp::FeatureIndexer> final_feature_indexer_;

  std::unique_ptr<JapaneseFeatureExtractor> feature_extractor_;
  std::unique_ptr<subako_nlp::OnlineTrainer> online_trainer_;
  std::unique_ptr<AnalyzerT> analyzer_;
  std::optional<ParallelTrainerLatticeBuilder<AnalyzerT>> lattice_builder_;
  TrainerSharedTransientBuffer transient_buffer_;

  JapaneseTrainerSpec japanese_trainer_spec_;
  std::unique_ptr<PitchAccentTrainer> japanese_pitch_accent_trainer_;
};

}  // namespace mecari
#endif  // MECARI_TRAINER_H_
