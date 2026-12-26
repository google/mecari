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

#ifndef MECARI_UPTRAINING_H_
#define MECARI_UPTRAINING_H_

#include "absl/status/statusor.h"
#include "flatbuffers/flatbuffer_builder.h"
#include "mecari/base_japanese_analyzer.h"
#include "mecari/corpus.pb.h"
#include "mecari/japanese_lattice_mecari.h"
#include "mecari/lexicon/japanese_lexicon.h"
#include "mecari/model.pb.h"

namespace mecari::uptraining {

// Keeps the initial model and the aligned path corpora alive through training
// and evaluation. The effective spec reflects the loaded model's output type.
struct Inputs {
  TrainerSpec spec;
  flatbuffers::FlatBufferBuilder model;
  TrainingCorpus training;
  TrainingCorpus validation;
};

// Merges uptraining dictionary additions into an exported base lexicon.
// Brand-new case-sensitive groups are case-folded to match scratch training,
// while additions that introduce an exact-case key over a base case-folded
// entry inherit the base readings so runtime lookup does not shadow them.
absl::StatusOr<TextDictionary> MergeLexiconWithAdditions(
    const HamlexJapaneseLexicon& base_lexicon, const TextDictionary& additions);

// Loads a released linear model, merges optional dictionary additions and
// aligns pronunciation labels against the resulting model. Pitch-only updates
// do not need these path corpora.
absl::StatusOr<Inputs> Prepare(const TrainerSpec& spec);

// Aligns the original pitch annotations using the updated path scorer. Applies
// the same failure policy as Prepare, including for dedicated pitch corpora.
absl::StatusOr<TrainingCorpus> ResegmentPitchExamples(
    const BaseJapaneseAnalyzer<JapaneseLatticeMecari>& analyzer,
    const TrainingCorpus& corpus, const TrainerSpec& spec, bool is_test);

}  // namespace mecari::uptraining

#endif  // MECARI_UPTRAINING_H_
