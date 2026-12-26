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

#include "mecari/uptraining.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "absl/algorithm/container.h"
#include "absl/container/btree_map.h"
#include "absl/container/btree_set.h"
#include "absl/log/log.h"
#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/escaping.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/str_join.h"
#include "absl/strings/string_view.h"
#include "flatbuffers/base.h"
#include "flatbuffers/buffer.h"
#include "flatbuffers/flatbuffer_builder.h"
#include "flatbuffers/vector.h"
#include "flatbuffers/verifier.h"
#include "gloop/base/sysinfo.h"
#include "gloop/thread/fiber/contrib/bounded_bundle/bounded_bundle.h"
#include "gloop/util/status/ret_check.h"
#include "google/protobuf/any.pb.h"
#include "mecari/base_analyzer.h"
#include "mecari/corpus.pb.h"
#include "mecari/corpus/concatenate_corpora.h"
#include "mecari/corpus/resegment_sentence.h"
#include "mecari/corpus/sentence_has_accents.h"
#include "mecari/corpus_to_ltsv.h"
#include "mecari/filesystem.h"
#include "mecari/io.h"
#include "mecari/japanese_analyzer_linear_pron_only.h"
#include "mecari/japanese_analyzer_linear_pron_only_resources.h"
#include "mecari/japanese_feature_extractor.h"
#include "mecari/japanese_feature_extractor.lite.fbs.h"
#include "mecari/japanese_lattice_mecari.h"
#include "mecari/japanese_lattice_populator.h"
#include "mecari/japanese_lattice_populator.lite.fbs.h"
#include "mecari/japanese_lattice_populator_data_builder.h"
#include "mecari/japanese_lattice_populator_resources.h"
#include "mecari/japanese_linear_model_manip.h"
#include "mecari/japanese_model.pb.h"
#include "mecari/japanese_model_linear.lite.fbs.h"
#include "mecari/japanese_model_linear_pron_only.lite.fbs.h"
#include "mecari/lexicon/builder/japanese_dictionary_builder.h"
#include "mecari/lexicon/dictionary_prune.h"
#include "mecari/lexicon/japanese_lexicon.h"
#include "mecari/lexicon/japanese_lexicon_data.lite.fbs.h"
#include "mecari/lexicon/japanese_lexicon_export.h"
#include "mecari/model.pb.h"
#include "mecari/pitch_accent/japanese_accent_feature_extractor.h"
#include "mecari/pitch_accent/japanese_accent_feature_extractor.lite.fbs.h"
#include "mecari/pitch_accent/japanese_accent_feature_extractor_config.lite.fbs.h"
#include "mecari/pron_converter/pron_aligner_data_file_loader.h"
#include "mecari/pron_type.h"
#include "mecari/text.h"
#include "mecari/trainer_common.h"
#include "mecari/util.h"
#include "subako_nlp/flatbuffers/flatbuffers_build.h"
#include "subako_nlp/hamlex/entry_list_trie.lite.fbs.h"
#include "subako_nlp/unicode/utf8_decode.h"
#include "subako_nlp/unicode/utf8_fold_case.h"

namespace mecari::uptraining {
namespace {

using Analyzer = BaseJapaneseAnalyzer<JapaneseLatticeMecari>;
using Blob = flatbuffers::Offset<flatbuffers::Vector<std::uint8_t>>;

enum class Labels { kPronunciation, kPitch };

bool HasPathLabels(const AnnotatedSentence& sentence) {
  return absl::c_any_of(sentence.tokens(), [](const Token& token) {
    return token.token_type() != Token::LITERAL &&
           token.token_type() != Token::PASSTHROUGH &&
           !token.pron_parts().empty();
  });
}

// Both scorers use the same failure policy. Never retry with weaker labels:
// the pitch pass reads the original annotations, not the path pass's output.
absl::StatusOr<TrainingCorpus> Resegment(const Analyzer& analyzer,
                                         const TrainingCorpus& input,
                                         Labels labels, bool is_test,
                                         bool allow_failures) {
  const absl::string_view split = is_test ? "validation" : "training";
  const bool pitch = labels == Labels::kPitch;
  const absl::string_view kind = pitch ? "pitch" : "pronunciation";
  std::vector<absl::StatusOr<TrainingCorpus>> outputs(input.sentences_size());
  std::vector<TrainingCorpus> failures(input.sentences_size());
  thread::BoundedBundle bundle(NumCPUs());
  for (int i = 0; i < input.sentences_size(); ++i) {
    const auto& source = input.sentences(i);
    if (source.tokens().empty() || (pitch && !SentenceHasAccents(source))) {
      outputs[i].emplace();
      continue;
    }
    bundle.Add([&, i]() {
      AnnotatedSentence sentence = input.sentences(i);
      if (!pitch) {
        for (Token& token : *sentence.mutable_tokens()) {
          for (auto& part : *token.mutable_pron_parts()) part.clear_accent();
        }
      }
      TrainingCorpus aligned;
      const absl::Status status = ResegmentSentence(
          analyzer, sentence, sentence.tokens(0).summary(),
          /*fallback_without_accents=*/false, &aligned, &failures[i],
          /*report_inserted_nodes=*/true);
      if (status.ok()) {
        outputs[i] = std::move(aligned);
      } else {
        outputs[i] = status;
      }
    });
  }
  bundle.JoinAll();

  // Report errors in input order, regardless of worker scheduling.
  for (int i = 0; i < input.sentences_size(); ++i) {
    ABSL_RETURN_IF_ERROR(outputs[i].status())
        << " while aligning " << split << " " << kind << " example " << i + 1;
    if (failures[i].sentences().empty()) continue;
    ABSL_ASSIGN_OR_RETURN(const std::string spans,
                          ToLTSV(failures[i], kLTSVCorpusSentenceFlags));
    const std::string message = absl::StrCat(
        "Could not align ", split, " ", kind, " example ", i + 1,
        ". Check the annotation or add the missing dictionary entry:\n", spans);
    if (!allow_failures) return absl::InvalidArgumentError(message);
    LOG(WARNING) << message;
  }

  TrainingCorpus corpus;
  ABSL_RETURN_IF_ERROR(ConcatenateCorpora(std::move(outputs), &corpus));
  // A failed span can leave only unlabeled context on either side. It has no
  // gradient and would count as an exact match during checkpoint selection.
  auto& sentences = *corpus.mutable_sentences();
  const auto end = std::remove_if(
      sentences.begin(), sentences.end(), [pitch](const AnnotatedSentence& s) {
        return pitch ? !SentenceHasAccents(s) : !HasPathLabels(s);
      });
  sentences.erase(end, sentences.end());
  if (!pitch && sentences.empty()) {
    return absl::InvalidArgumentError(absl::StrCat(
        "No aligned pronunciation labels in the ", split,
        " corpus. Check annotations and add missing dictionary entries."));
  }
  return corpus;
}

JapaneseTrainerSpec::PronType TrainerPronType(PronType type) {
  switch (type) {
    case PronType::kProns:
      return JapaneseTrainerSpec::PRON_TYPE_PRONS;
    case PronType::kReadings:
      return JapaneseTrainerSpec::PRON_TYPE_READINGS;
    case PronType::kTenji:
      return JapaneseTrainerSpec::PRON_TYPE_TENJI;
  }
}

absl::StatusOr<Blob> MergeDictionary(
    const JapaneseLatticePopulatorData& populator, const TrainerSpec& spec,
    const JapaneseTrainerSpec& ja, flatbuffers::FlatBufferBuilder& model) {
  const PronType type = JapaneseOutputTypeToPronType(populator.output_type());
  std::optional<japanese_pron_aligner::OwnedPronAlignerData> aligner;
  if (type == PronType::kTenji && !ja.pron_aligner_data_path().empty()) {
    ABSL_ASSIGN_OR_RETURN(aligner,
                          japanese_pron_aligner::LoadPronAlignerDataFromFile(
                              ja.pron_aligner_data_path()));
  }
  ABSL_ASSIGN_OR_RETURN(TextDictionary additions,
                        io::LoadTextDictionaryFromFile(
                            absl::StrJoin(spec.dictionary_data(), ","), type,
                            aligner ? &aligner->data() : nullptr));
  if (!ja.populate_lexical_accents()) {
    for (auto& entry : *additions.mutable_entries()) {
      for (auto& part : *entry.mutable_pron_parts()) {
        part.clear_lex_accent_type();
      }
    }
  }

  // Never prune the base lexicon against a small domain-specific corpus.
  if (populator.dictionary_nested_root() == nullptr) {
    return absl::InvalidArgumentError(
        "Initial model lacks a compiled dictionary.");
  }
  ABSL_ASSIGN_OR_RETURN(auto lexicon, HamlexJapaneseLexicon::From(
                                          populator.dictionary_nested_root()));
  ABSL_ASSIGN_OR_RETURN(const TextDictionary dictionary,
                        MergeLexiconWithAdditions(lexicon, additions));
  flatbuffers::FlatBufferBuilder compiled;
  ABSL_ASSIGN_OR_RETURN(
      const auto root, JapaneseDictionaryBuilder::Build(dictionary, &compiled));
  compiled.Finish(root);
  return BuildNestedJapaneseLatticePopulatorDataWithDictionary(populator,
                                                               compiled, model);
}

absl::Status VerifyInitialModelBuffer(absl::string_view buffer,
                                      absl::string_view path) {
  if (buffer.size() <
      flatbuffers::FlatBufferBuilder::kFileIdentifierLength + 4) {
    return absl::InvalidArgumentError(
        absl::StrCat("Initial model FlatBuffer is too small: ", path));
  }
  if (buffer.size() >= FLATBUFFERS_MAX_BUFFER_SIZE) {
    return absl::InvalidArgumentError(absl::StrCat(
        "Initial model FlatBuffer exceeds maximum allowed size: ", path));
  }
  const absl::string_view id(
      flatbuffers::GetBufferIdentifier(buffer.data()),
      flatbuffers::FlatBufferBuilder::kFileIdentifierLength);
  flatbuffers::Verifier::Options verifier_opts;
  verifier_opts.max_tables = 10'000'000;
  flatbuffers::Verifier verifier(
      reinterpret_cast<const std::uint8_t*>(buffer.data()), buffer.size(),
      verifier_opts);
  if (id == JapaneseAnalyzerWithLinearNodeScorerDataIdentifier()) {
    if (!VerifyJapaneseAnalyzerWithLinearNodeScorerDataBuffer(verifier)) {
      return absl::InvalidArgumentError(absl::StrCat(
          "Corrupted or invalid Mecari linear model FlatBuffer: ", path));
    }
    return absl::OkStatus();
  }
  if (id == JapaneseAnalyzerWithLinearNodeAndAccentScorerDataIdentifier()) {
    if (!VerifyJapaneseAnalyzerWithLinearNodeAndAccentScorerDataBuffer(
            verifier)) {
      return absl::InvalidArgumentError(absl::StrCat(
          "Corrupted or invalid Mecari linear+accent model FlatBuffer: ",
          path));
    }
    return absl::OkStatus();
  }
  return absl::InvalidArgumentError(absl::StrCat(
      "Not a linear model identifier (", absl::CHexEscape(id), "): ", path));
}

absl::StatusOr<flatbuffers::FlatBufferBuilder> LoadModel(
    const TrainerSpec& spec, JapaneseTrainerSpec& ja) {
  ABSL_ASSIGN_OR_RETURN(const auto path,
                        filesystem::ExpandUserHome(spec.initial_model()));
  ABSL_ASSIGN_OR_RETURN(const auto bytes,
                        filesystem::GetContents(path, /*is_binary=*/true));
  ABSL_RETURN_IF_ERROR(VerifyInitialModelBuffer(bytes, path));
  ABSL_ASSIGN_OR_RETURN(const auto base, LoadMecariModelData(bytes));
  if (!base.lattice_populator || base.lattice_populator->empty() ||
      !base.node_scorer_root || !base.node_scorer_root->config() ||
      !base.node_scorer_root->indexer()) {
    return absl::InvalidArgumentError(absl::StrCat(
        "Initial model lacks lattice resources or path weights: ", path));
  }
  const auto& populator = *flatbuffers::GetRoot<JapaneseLatticePopulatorData>(
      base.lattice_populator->data());
  const auto* dict_root = populator.dictionary_nested_root();
  const auto* entry_list_trie =
      dict_root != nullptr ? dict_root->entry_list_trie() : nullptr;
  if (entry_list_trie == nullptr || entry_list_trie->trie_data() == nullptr ||
      entry_list_trie->entry_list_data() == nullptr ||
      entry_list_trie->entry_list_offsets() == nullptr) {
    return absl::InvalidArgumentError(
        absl::StrCat("Initial model lacks a compiled dictionary: ", path));
  }
  if (populator.suffix_word_verbalizer_nested_root() == nullptr) {
    return absl::InvalidArgumentError(absl::StrCat(
        "Initial model lacks suffix word verbalizer data: ", path));
  }
  if (base.accent_scorer != nullptr &&
      (base.accent_scorer_root == nullptr ||
       base.accent_scorer_root->config() == nullptr)) {
    return absl::InvalidArgumentError(
        absl::StrCat("Initial model lacks accent scorer config: ", path));
  }
  ja.set_pron_type(
      TrainerPronType(JapaneseOutputTypeToPronType(populator.output_type())));
  if (!base.accent_scorer ||
      ja.output_model_type() == JapaneseTrainerSpec::OUTPUT_LINEAR_PRON_ONLY) {
    ja.set_output_model_type(JapaneseTrainerSpec::OUTPUT_LINEAR_PRON_ONLY);
    ja.mutable_pitch_accent_trainer_spec()->set_skip_train(true);
  } else {
    ja.set_output_model_type(JapaneseTrainerSpec::OUTPUT_LINEAR);
  }
  if (ja.path_trainer_spec().skip_train() &&
      ja.pitch_accent_trainer_spec().skip_train()) {
    return absl::InvalidArgumentError(
        "No scorer selected for uptraining. Enable --train_best_path or "
        "use a pitch model with --ja_train_accent.");
  }
  if (!ja.path_trainer_spec().skip_train()) {
    ABSL_RETURN_IF_ERROR(ValidateLookupCacheSize(
        ja.path_trainer_spec().lookup_cache_size(), "--lookup_cache_size"));
  }
  if (!ja.pitch_accent_trainer_spec().skip_train()) {
    ABSL_RETURN_IF_ERROR(ValidateLookupCacheSize(
        ja.pitch_accent_trainer_spec().lookup_cache_size(),
        "--ja_accent_lookup_cache_size"));
  }

  flatbuffers::FlatBufferBuilder model;
  MecariModelOffsets offsets;
  if (spec.dictionary_data().empty()) {
    offsets.lattice_populator =
        subako_nlp::CreateVectorFromVector(base.lattice_populator, &model);
  } else {
    ABSL_ASSIGN_OR_RETURN(offsets.lattice_populator,
                          MergeDictionary(populator, spec, ja, model));
  }
  // Nested scorer buffers may contain 16-byte aligned lookup caches.
  offsets.node_scorer = subako_nlp::CreateVectorFromVector(
      base.node_scorer, &model, /*alignment=*/16);
  if (base.accent_scorer) {
    offsets.accent_scorer = subako_nlp::CreateVectorFromVector(
        base.accent_scorer, &model, /*alignment=*/16);
  } else {
    // Trainer always expects both configs, even for pronunciation-only output.
    flatbuffers::FlatBufferBuilder empty;
    const auto config = CreateJapaneseAccentFeatureExtractorConfig(
        empty, JapaneseAccentFeatureExtractor::kLatestVersion);
    empty.Finish(CreateJapaneseAccentFeatureExtractorData(empty, config));
    offsets.accent_scorer =
        subako_nlp::CreateVectorFromFlatBufferBuilder(empty, &model);
  }
  CreateAndFinishMecariModelData(model, offsets);
  return model;
}

}  // namespace

absl::StatusOr<TextDictionary> MergeLexiconWithAdditions(
    const HamlexJapaneseLexicon& base_lexicon,
    const TextDictionary& additions) {
  TextDictionary dictionary =
      ExportJapaneseLexiconToTextDictionary(base_lexicon);
  if (additions.entries().empty()) return dictionary;
  const int base_entry_count = dictionary.entries_size();

  absl::btree_map<std::string, std::vector<const Token*>> folded_groups;
  for (const Token& token : additions.entries()) {
    if (!subako_nlp::IsStructurallyValidUtf8(token.surface())) {
      return absl::InvalidArgumentError(
          "Dictionary addition surface is not valid UTF-8.");
    }
    if (!mecari_util::IsCaseSensitive(token.surface())) {
      *dictionary.add_entries() = token;
      continue;
    }
    std::string folded;
    ABSL_RETURN_IF_ERROR(subako_nlp::Utf8FoldCase(token.surface(), folded));
    folded_groups[std::move(folded)].push_back(&token);
  }

  // Detect any base entry sharing a case-folded key with an addition, including
  // other cased siblings (e.g., base "mA" when adding "MA").
  absl::btree_set<std::string> base_folded_surfaces;
  if (!folded_groups.empty()) {
    for (int i = 0; i < base_entry_count; ++i) {
      const absl::string_view surface = dictionary.entries(i).surface();
      if (!mecari_util::IsCaseSensitive(surface)) continue;
      std::string folded;
      ABSL_RETURN_IF_ERROR(subako_nlp::Utf8FoldCase(surface, folded));
      if (folded_groups.contains(folded)) {
        base_folded_surfaces.insert(std::move(folded));
      }
    }
  }

  TextDictionary brand_new_case_sensitive;
  std::vector<const Token*> colliding_case_sensitive;
  absl::btree_set<std::string> surfaces_to_inherit_from_folded;
  Text text;
  for (const auto& [folded, tokens] : folded_groups) {
    if (!base_folded_surfaces.contains(folded)) {
      for (const Token* token : tokens) {
        *brand_new_case_sensitive.add_entries() = *token;
      }
      continue;
    }
    const bool base_has_folded = !base_lexicon[folded].empty();
    for (const Token* token : tokens) {
      colliding_case_sensitive.push_back(token);
      if (base_has_folded && token->surface() != folded &&
          base_lexicon[token->surface()].empty()) {
        ABSL_RETURN_IF_ERROR(text.Set(token->surface()));
        if (token->surface().size() == FindOovSpan(text).size()) {
          surfaces_to_inherit_from_folded.insert(token->surface());
        }
      }
    }
  }

  if (!brand_new_case_sensitive.entries().empty()) {
    ABSL_RETURN_IF_ERROR(CaseFoldDictionary(&brand_new_case_sensitive));
    dictionary.mutable_entries()->Add(
        brand_new_case_sensitive.entries().begin(),
        brand_new_case_sensitive.entries().end());
  }

  // Exact-case dictionary entries suppress case-folded OOV fallback at
  // runtime, so copy shadowed base folded readings onto newly introduced
  // exact-case surfaces.
  if (!surfaces_to_inherit_from_folded.empty()) {
    absl::btree_map<std::string, std::vector<std::string>> folded_to_targets;
    for (const std::string& surface : surfaces_to_inherit_from_folded) {
      std::string folded;
      ABSL_RETURN_IF_ERROR(subako_nlp::Utf8FoldCase(surface, folded));
      folded_to_targets[std::move(folded)].push_back(surface);
    }
    for (int i = 0; i < base_entry_count; ++i) {
      const auto it = folded_to_targets.find(dictionary.entries(i).surface());
      if (it == folded_to_targets.end()) continue;
      for (const std::string& target_surface : it->second) {
        Token inherited = dictionary.entries(i);
        inherited.set_surface(target_surface);
        *dictionary.add_entries() = std::move(inherited);
      }
    }
  }

  for (const Token* token : colliding_case_sensitive) {
    *dictionary.add_entries() = *token;
  }

  return dictionary;
}

absl::StatusOr<Inputs> Prepare(const TrainerSpec& spec) {
  JapaneseTrainerSpec ja;
  if (!spec.language_spec().UnpackTo(&ja)) {
    return absl::InvalidArgumentError("Expected a JapaneseTrainerSpec");
  }
  Inputs inputs;
  inputs.spec = spec;
  ABSL_ASSIGN_OR_RETURN(inputs.model, LoadModel(spec, ja));
  RET_CHECK(inputs.spec.mutable_language_spec()->PackFrom(ja));
  const auto* model = GetJapaneseAnalyzerWithLinearNodeAndAccentScorerData(
      inputs.model.GetBufferPointer());
  ABSL_ASSIGN_OR_RETURN(auto resources,
                        OwnedJapaneseLatticePopulatorResources::Build(
                            model->lattice_populator_nested_root()));
  if (ja.path_trainer_spec().skip_train()) return inputs;
  if (spec.training_data().empty() || spec.test_data().empty()) {
    return absl::InvalidArgumentError(
        "Path uptraining requires both --training_data and --test_data.");
  }

  JapaneseFeatureExtractor extractor(model->node_scorer_nested_root());
  ABSL_RETURN_IF_ERROR(extractor.status());
  JapaneseAnalyzerLinearPronOnly<JapaneseLatticeMecari> analyzer(
      OwnedJapaneseAnalyzerLinearPronOnlyResources{
          nullptr, std::move(resources), std::move(extractor)});
  const auto load_split = [&](absl::string_view paths,
                              bool is_test) -> absl::StatusOr<TrainingCorpus> {
    ABSL_ASSIGN_OR_RETURN(const auto corpus,
                          io::LoadTrainingCorpusFromFile(paths));
    return Resegment(analyzer, corpus, Labels::kPronunciation, is_test,
                     spec.allow_uptraining_alignment_failures());
  };
  ABSL_ASSIGN_OR_RETURN(inputs.training,
                        load_split(absl::StrJoin(spec.training_data(), ","),
                                   /*is_test=*/false));
  ABSL_ASSIGN_OR_RETURN(inputs.validation,
                        load_split(absl::StrJoin(spec.test_data(), ","),
                                   /*is_test=*/true));
  return inputs;
}

absl::StatusOr<TrainingCorpus> ResegmentPitchExamples(
    const Analyzer& analyzer, const TrainingCorpus& corpus,
    const TrainerSpec& spec, bool is_test) {
  return Resegment(analyzer, corpus, Labels::kPitch, is_test,
                   spec.allow_uptraining_alignment_failures());
}

}  // namespace mecari::uptraining
