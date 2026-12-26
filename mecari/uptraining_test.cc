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

#include <cstdint>
#include <string>

#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/status/statusor.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "flatbuffers/buffer.h"
#include "flatbuffers/flatbuffer_builder.h"
#include "flatbuffers/vector.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "google/protobuf/any.pb.h"
#include "gtest/gtest.h"
#include "mecari/corpus.pb.h"
#include "mecari/filesystem.h"
#include "mecari/japanese_analyzer_linear_file_loader.h"
#include "mecari/japanese_analyzer_linear_resources.h"
#include "mecari/japanese_lattice_populator.lite.fbs.h"
#include "mecari/japanese_mcorpus_format.h"
#include "mecari/japanese_model.pb.h"
#include "mecari/japanese_model_linear.lite.fbs.h"
#include "mecari/lexicon/builder/japanese_dictionary_builder.h"
#include "mecari/lexicon/japanese_lexicon.h"
#include "mecari/lexicon/japanese_lexicon_data.lite.fbs.h"
#include "mecari/model.pb.h"
#include "mecari/testing/corpus.h"
#include "mecari/testing/get_runfiles_dir.h"
#include "mecari/testing/parse_text_proto.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"
#include "subako_nlp/flatbuffers/flatbuffers_build.h"

namespace mecari::uptraining {
namespace {

using ::mecari::ParseTextProtoOrDie;
using ::testing::HasSubstr;

absl::StatusOr<HamlexJapaneseLexicon> CompileLexicon(
    const TextDictionary& dictionary) {
  flatbuffers::FlatBufferBuilder fbb;
  const auto root = JapaneseDictionaryBuilder::Build(dictionary, &fbb);
  if (!root.ok()) return root.status();
  fbb.Finish(*root);
  return HamlexJapaneseLexicon::From(fbb.Release());
}

// Use the same small model as the resegmentation tests. Its lexicon includes
// Dr (どくたー) and カー (かー), but not the compound Drカー.
std::string TestModelPath() {
  return ::mecari::testing::GetDataDependencyFilepath(
      "mecari/mecari/corpus/testdata/test.model");
}

class PrepareTest : public ::testing::Test {
 protected:
  void SetUp() override {
    spec_.set_initial_model(TestModelPath());
    spec_.add_training_data(
        absl::StrCat(::testing::TempDir(), "/train.mcorpus"));
    spec_.add_test_data(absl::StrCat(::testing::TempDir(), "/dev.mcorpus"));
    ABSL_ASSERT_OK(filesystem::SetContents(spec_.training_data(0),
                                           "Drカー(^どくたーか!ー)\n"));
    ABSL_ASSERT_OK(
        filesystem::SetContents(spec_.test_data(0), "Dr{どくたー}\n"));
    JapaneseTrainerSpec ja;
    ja.set_populate_lexical_accents(true);
    ASSERT_TRUE(spec_.mutable_language_spec()->PackFrom(ja));
  }

  TrainerSpec spec_;
};

TEST_F(PrepareTest, InfersModelTypeAndAlignsPathWithoutPitch) {
  ABSL_ASSERT_OK_AND_ASSIGN(const auto inputs, Prepare(spec_));
  JapaneseTrainerSpec ja;
  ASSERT_TRUE(inputs.spec.language_spec().UnpackTo(&ja));
  EXPECT_EQ(ja.pron_type(), JapaneseTrainerSpec::PRON_TYPE_PRONS);
  EXPECT_EQ(ja.output_model_type(), JapaneseTrainerSpec::OUTPUT_LINEAR);
  EXPECT_FALSE(ja.pitch_accent_trainer_spec().skip_train());

  ASSERT_EQ(inputs.training.sentences_size(), 1);
  const auto& train = inputs.training.sentences(0);
  ASSERT_EQ(train.tokens_size(), 2);
  EXPECT_EQ(train.tokens(0).surface(), "Dr");
  EXPECT_EQ(train.tokens(1).surface(), "カー");
  ASSERT_EQ(train.tokens(1).pron_parts_size(), 1);
  EXPECT_EQ(train.tokens(1).pron_parts(0).pron(), "かー");
  EXPECT_FALSE(train.tokens(1).pron_parts(0).has_accent());
  ASSERT_EQ(inputs.validation.sentences_size(), 1);
  ASSERT_EQ(inputs.validation.sentences(0).tokens_size(), 1);
  EXPECT_EQ(inputs.validation.sentences(0).tokens(0).surface(), "Dr");
}

TEST_F(PrepareTest, MergesDictionaryBeforeAlignmentAndKeepsOriginalReading) {
  spec_.add_dictionary_data(absl::StrCat(::testing::TempDir(), "/extra.ltsv"));
  ABSL_ASSERT_OK(filesystem::SetContents(spec_.dictionary_data(0),
                                         "surface:Dr\tpron:どら_1\n"));
  ABSL_ASSERT_OK(filesystem::SetContents(spec_.training_data(0), "Dr{どら}\n"));
  ABSL_ASSERT_OK_AND_ASSIGN(const auto inputs, Prepare(spec_));
  ABSL_ASSERT_OK_AND_ASSIGN(auto resources,
                            OwnedJapaneseAnalyzerLinearResources::BuildFromRoot(
                                inputs.model.GetBufferPointer()));
  const auto* dictionary =
      resources.lattice_populator_resources.AsResources().dictionary;
  ASSERT_NE(dictionary, nullptr);
  EXPECT_TRUE(dictionary->Contains("Dr", "どら"));
  EXPECT_TRUE(dictionary->Contains("Dr", "どくたー"));
  ASSERT_EQ(inputs.training.sentences_size(), 1);
  ASSERT_EQ(inputs.training.sentences(0).tokens_size(), 1);
  const Token& token = inputs.training.sentences(0).tokens(0);
  ASSERT_EQ(token.pron_parts_size(), 1);
  EXPECT_EQ(token.pron_parts(0).pron(), "どら");
  EXPECT_THAT(token.pron_parts(0).lex_accent_type(), ::testing::ElementsAre(1));
}

TEST_F(PrepareTest, BrandNewCasedAdditionMatchesOtherCasingsDuringAlignment) {
  spec_.add_dictionary_data(absl::StrCat(::testing::TempDir(), "/extra.ltsv"));
  ABSL_ASSERT_OK(filesystem::SetContents(spec_.dictionary_data(0),
                                         "surface:Wasm\tpron:わずむ_1\n"));
  ABSL_ASSERT_OK(filesystem::SetContents(spec_.training_data(0),
                                         "wasm{わずむ}\nWASM{わずむ}\n"));
  ABSL_ASSERT_OK_AND_ASSIGN(const auto inputs, Prepare(spec_));
  ASSERT_EQ(inputs.training.sentences_size(), 2);
  EXPECT_EQ(inputs.training.sentences(0).tokens(0).surface(), "wasm");
  EXPECT_EQ(inputs.training.sentences(1).tokens(0).surface(), "WASM");
}

TEST(MergeLexiconWithAdditionsTest, HandlesBaseAndAdditionCasingCombinations) {
  TextDictionary base_dict;
  // Base case-folded word (like Dr -> dr in test.model).
  AddEntry("dr", "どくたー", &base_dict);
  // Base exact-case entry without a lowercase entry (like an LSEQ).
  AddEntry("SQL", "えすきゅーえる", &base_dict);
  // Base entry that must stay untouched by uptraining additions.
  AddEntry("API", "えーぴーあい", &base_dict);
  // Base exact-case + folded entries with distinct readings.
  AddEntry("DR", "でぃーあーる", &base_dict);
  // Base punctuation entry (not a single unknown node).
  AddEntry("dr.", "どくたー", &base_dict);
  // Base mixed-case sibling without a lowercase entry.
  AddEntry("mA", "みりあんぺあ", &base_dict);
  ABSL_ASSERT_OK_AND_ASSIGN(const auto base_lexicon, CompileLexicon(base_dict));

  TextDictionary additions;
  // Quadrant 1: brand-new single-OOV words fold to lowercase; mixed-case and
  // multi-script stay exact; keep:true retains exact casing alongside folded.
  AddEntry("SIMD", "しむど", &additions);
  AddEntry("Wasm", "わずむ", &additions);
  AddEntry("LoRA", "ろーら", &additions);
  AddEntry("kΩ", "きろおーむ", &additions);
  Token& kept = *additions.add_entries();
  kept.set_surface("Keepme");
  kept.add_pron_parts()->set_pron("きーぷみー");
  kept.set_keep(true);
  // Quadrant 2: exact-case addition over base folded entry inherits base
  // readings without polluting lowercase.
  AddEntry("Dr", "どら", &additions);
  // Non-single-OOV punctuation does not inherit base folded entry.
  AddEntry("Dr.", "どら", &additions);
  // Base exact-case sibling prevents folding MA into ma.
  AddEntry("MA", "えむえー", &additions);
  // Quadrant 3: exact-case base entry keeps its surface and merges readings.
  AddEntry("SQL", "しーくえる", &additions);
  // Quadrant 4: exact-case addition on DR merges into DR without changing dr.
  AddEntry("DR", "どらあーる", &additions);
  // Non-case-sensitive addition merges directly.
  AddEntry("焼鈍", "やきなまし", &additions);

  ABSL_ASSERT_OK_AND_ASSIGN(const TextDictionary merged_dict,
                            MergeLexiconWithAdditions(base_lexicon, additions));
  ABSL_ASSERT_OK_AND_ASSIGN(const auto merged, CompileLexicon(merged_dict));

  // Brand-new additions follow CaseFoldDictionary rules.
  EXPECT_TRUE(merged.Contains("simd", "しむど"));
  EXPECT_FALSE(merged.Contains("SIMD", "しむど"));
  EXPECT_TRUE(merged.Contains("wasm", "わずむ"));
  EXPECT_FALSE(merged.Contains("Wasm", "わずむ"));
  EXPECT_TRUE(merged.Contains("LoRA", "ろーら"));
  EXPECT_FALSE(merged.Contains("lora", "ろーら"));
  EXPECT_TRUE(merged.Contains("kΩ", "きろおーむ"));
  EXPECT_FALSE(merged.Contains("kω", "きろおーむ"));
  EXPECT_TRUE(merged.Contains("Keepme", "きーぷみー"));
  EXPECT_TRUE(merged.Contains("keepme", "きーぷみー"));

  // Base folded readings are inherited onto newly added exact-case Dr, while
  // lowercase dr stays untouched.
  EXPECT_TRUE(merged.Contains("Dr", "どら"));
  EXPECT_TRUE(merged.Contains("Dr", "どくたー"));
  EXPECT_TRUE(merged.Contains("dr", "どくたー"));
  EXPECT_FALSE(merged.Contains("dr", "どら"));

  // Non-single-OOV surface does not inherit folded base punctuation entry.
  EXPECT_TRUE(merged.Contains("Dr.", "どら"));
  EXPECT_FALSE(merged.Contains("Dr.", "どくたー"));

  // Base cased sibling mA keeps MA exact without folding into ma.
  EXPECT_TRUE(merged.Contains("mA", "みりあんぺあ"));
  EXPECT_TRUE(merged.Contains("MA", "えむえー"));
  EXPECT_FALSE(merged.Contains("ma", "えむえー"));

  // Existing exact-case entries are preserved and never folded away.
  EXPECT_TRUE(merged.Contains("SQL", "えすきゅーえる"));
  EXPECT_TRUE(merged.Contains("SQL", "しーくえる"));
  EXPECT_FALSE(merged.Contains("sql", "しーくえる"));
  EXPECT_TRUE(merged.Contains("API", "えーぴーあい"));
  EXPECT_FALSE(merged.Contains("api", "えーぴーあい"));

  // Existing DR merges cleanly without touching dr.
  EXPECT_TRUE(merged.Contains("DR", "でぃーあーる"));
  EXPECT_TRUE(merged.Contains("DR", "どらあーる"));
  EXPECT_FALSE(merged.Contains("dr", "どらあーる"));

  EXPECT_TRUE(merged.Contains("焼鈍", "やきなまし"));
}

TEST(MergeLexiconWithAdditionsTest,
     InheritedFoldedEntriesPreserveAccentsPartsSpellingsAndTags) {
  const TextDictionary base_dict = ParseTextProtoOrDie(R"pb(
    entries {
      surface: "ab"
      pron_parts { pron: "えー" lex_accent_type: 1 spelling: "a" }
      pron_parts { pron: "びー" lex_accent_type: 0 spelling: "b" }
      tags: TAG_VERBATIM
    }
  )pb");
  ABSL_ASSERT_OK_AND_ASSIGN(const auto base_lexicon, CompileLexicon(base_dict));

  TextDictionary additions;
  AddEntry("Ab", "あぶ", &additions);
  ABSL_ASSERT_OK_AND_ASSIGN(const TextDictionary merged,
                            MergeLexiconWithAdditions(base_lexicon, additions));

  const Token expected_inherited = ParseTextProtoOrDie(R"pb(
    surface: "Ab"
    pron_parts { pron: "えー" lex_accent_type: 1 spelling: "a" }
    pron_parts { pron: "びー" lex_accent_type: 0 spelling: "b" }
    tags: TAG_VERBATIM
  )pb");
  EXPECT_THAT(
      merged.entries(),
      ::testing::Contains(protobuf_matchers::EqualsProto(expected_inherited)));
}

TEST(MergeLexiconWithAdditionsTest, RejectsInvalidUtf8Surface) {
  TextDictionary base_dict;
  AddEntry("dr", "どくたー", &base_dict);
  ABSL_ASSERT_OK_AND_ASSIGN(const auto base_lexicon, CompileLexicon(base_dict));

  TextDictionary additions;
  AddEntry(std::string("A\xff", 2), "あ", &additions);
  EXPECT_EQ(MergeLexiconWithAdditions(base_lexicon, additions).status().code(),
            absl::StatusCode::kInvalidArgument);
}

TEST_F(PrepareTest, ClearsLexicalAccentsOnAdditionsWhenDisabled) {
  JapaneseTrainerSpec ja;
  ja.set_populate_lexical_accents(false);
  ASSERT_TRUE(spec_.mutable_language_spec()->PackFrom(ja));
  spec_.add_dictionary_data(absl::StrCat(::testing::TempDir(), "/no_acc.ltsv"));
  ABSL_ASSERT_OK(filesystem::SetContents(spec_.dictionary_data(0),
                                         "surface:Wasm\tpron:わずむ_1\n"));
  ABSL_ASSERT_OK(
      filesystem::SetContents(spec_.training_data(0), "Wasm{わずむ}\n"));
  ABSL_ASSERT_OK_AND_ASSIGN(const auto inputs, Prepare(spec_));
  ASSERT_EQ(inputs.training.sentences_size(), 1);
  ASSERT_EQ(inputs.training.sentences(0).tokens_size(), 1);
  const Token& token = inputs.training.sentences(0).tokens(0);
  ASSERT_EQ(token.pron_parts_size(), 1);
  EXPECT_TRUE(token.pron_parts(0).lex_accent_type().empty());
}

TEST_F(PrepareTest, InfersReadingsPronTypeAndLoadsReadingColumn) {
  ABSL_ASSERT_OK_AND_ASSIGN(
      const std::string base_bytes,
      filesystem::GetContents(TestModelPath(), /*is_binary=*/true));
  const auto* base_model =
      GetJapaneseAnalyzerWithLinearNodeAndAccentScorerData(base_bytes.data());
  const auto* base_pop = base_model->lattice_populator_nested_root();

  // Re-pack test.model with HIRAGANA_READING output_type.
  flatbuffers::FlatBufferBuilder pop_fbb;
  const auto copy_vec = [&pop_fbb](const flatbuffers::Vector<std::uint8_t>* v)
      -> flatbuffers::Offset<flatbuffers::Vector<std::uint8_t>> {
    return v == nullptr
               ? flatbuffers::Offset<flatbuffers::Vector<std::uint8_t>>{0}
               : subako_nlp::CreateVectorFromVector(v, &pop_fbb);
  };
  pop_fbb.Finish(CreateJapaneseLatticePopulatorData(
      pop_fbb, copy_vec(base_pop->suffix_word_verbalizer()),
      copy_vec(base_pop->monetary_data()), copy_vec(base_pop->time_zone_data()),
      copy_vec(base_pop->dictionary()), JapaneseOutputType::HIRAGANA_READING,
      copy_vec(base_pop->foreign_to_kana_model_data())));

  flatbuffers::FlatBufferBuilder model_fbb;
  const auto pop_vec =
      subako_nlp::CreateVectorFromFlatBufferBuilder(pop_fbb, &model_fbb);
  const auto node_vec = subako_nlp::CreateVectorFromVector(
      base_model->node_scorer(), &model_fbb, /*alignment=*/16);
  const auto accent_vec = subako_nlp::CreateVectorFromVector(
      base_model->accent_scorer(), &model_fbb, /*alignment=*/16);
  FinishJapaneseAnalyzerWithLinearNodeAndAccentScorerDataBuffer(
      model_fbb, CreateJapaneseAnalyzerWithLinearNodeAndAccentScorerData(
                     model_fbb, pop_vec, node_vec, accent_vec));

  const std::string readings_model_path =
      absl::StrCat(::testing::TempDir(), "/readings.model");
  ABSL_ASSERT_OK(filesystem::SetContents(
      readings_model_path, model_fbb.GetBufferPointer(), model_fbb.GetSize()));

  spec_.set_initial_model(readings_model_path);
  spec_.add_dictionary_data(
      absl::StrCat(::testing::TempDir(), "/readings.ltsv"));
  ABSL_ASSERT_OK(filesystem::SetContents(
      spec_.dictionary_data(0),
      "surface:LoRA\tpron:ろーら_1\treading:ろうら_1\n"));
  ABSL_ASSERT_OK(
      filesystem::SetContents(spec_.training_data(0), "LoRA{ろうら}\n"));

  ABSL_ASSERT_OK_AND_ASSIGN(const auto inputs, Prepare(spec_));
  JapaneseTrainerSpec ja;
  ASSERT_TRUE(inputs.spec.language_spec().UnpackTo(&ja));
  EXPECT_EQ(ja.pron_type(), JapaneseTrainerSpec::PRON_TYPE_READINGS);
  ASSERT_EQ(inputs.training.sentences_size(), 1);
  ASSERT_EQ(inputs.training.sentences(0).tokens_size(), 1);
  EXPECT_EQ(inputs.training.sentences(0).tokens(0).pron_parts(0).pron(),
            "ろうら");
}

TEST_F(PrepareTest, RejectsCorruptInitialModel) {
  const std::string bad_path = absl::StrCat(::testing::TempDir(), "/bad.bin");
  spec_.set_initial_model(bad_path);
  for (absl::string_view payload :
       {absl::string_view("1234"), absl::string_view("not a flatbuffer"),
        absl::string_view("\x10\x00\x00\x00MJLL\xff\xff\xff\xff", 12)}) {
    ABSL_ASSERT_OK(
        filesystem::SetContents(bad_path, payload, /*is_binary=*/true));
    EXPECT_EQ(Prepare(spec_).status().code(),
              absl::StatusCode::kInvalidArgument);
  }
}

TEST_F(PrepareTest, RejectsInitialModelWithMissingRequiredSubtables) {
  ABSL_ASSERT_OK_AND_ASSIGN(
      const std::string base_bytes,
      filesystem::GetContents(TestModelPath(), /*is_binary=*/true));
  const auto* base_model =
      GetJapaneseAnalyzerWithLinearNodeAndAccentScorerData(base_bytes.data());
  const auto* base_pop = base_model->lattice_populator_nested_root();

  const auto write_model_with_populator =
      [&](const flatbuffers::FlatBufferBuilder& pop_fbb,
          absl::string_view filename) {
        flatbuffers::FlatBufferBuilder model_fbb;
        const auto pop_vec =
            subako_nlp::CreateVectorFromFlatBufferBuilder(pop_fbb, &model_fbb);
        const auto node_vec = subako_nlp::CreateVectorFromVector(
            base_model->node_scorer(), &model_fbb, /*alignment=*/16);
        const auto accent_vec = subako_nlp::CreateVectorFromVector(
            base_model->accent_scorer(), &model_fbb, /*alignment=*/16);
        FinishJapaneseAnalyzerWithLinearNodeAndAccentScorerDataBuffer(
            model_fbb, CreateJapaneseAnalyzerWithLinearNodeAndAccentScorerData(
                           model_fbb, pop_vec, node_vec, accent_vec));
        const std::string out_path =
            absl::StrCat(::testing::TempDir(), "/", filename);
        ABSL_EXPECT_OK(filesystem::SetContents(
            out_path, model_fbb.GetBufferPointer(), model_fbb.GetSize()));
        return out_path;
      };

  // 1. Missing dictionary.
  {
    flatbuffers::FlatBufferBuilder pop_fbb;
    pop_fbb.Finish(CreateJapaneseLatticePopulatorData(pop_fbb));
    spec_.set_initial_model(write_model_with_populator(pop_fbb, "no_dict.bin"));
    EXPECT_EQ(Prepare(spec_).status().code(),
              absl::StatusCode::kInvalidArgument);
  }

  // 2. Dictionary present with missing entry_list_trie.
  {
    flatbuffers::FlatBufferBuilder dict_fbb;
    dict_fbb.Finish(CreateHamlexJapaneseLexiconDataFb(dict_fbb));
    flatbuffers::FlatBufferBuilder pop_fbb;
    const auto dict_vec =
        subako_nlp::CreateVectorFromFlatBufferBuilder(dict_fbb, &pop_fbb);
    const auto suffix_vec = subako_nlp::CreateVectorFromVector(
        base_pop->suffix_word_verbalizer(), &pop_fbb);
    pop_fbb.Finish(CreateJapaneseLatticePopulatorData(
        pop_fbb, suffix_vec, /*monetary_data=*/0, /*time_zone_data=*/0,
        dict_vec));
    spec_.set_initial_model(write_model_with_populator(pop_fbb, "no_trie.bin"));
    EXPECT_EQ(Prepare(spec_).status().code(),
              absl::StatusCode::kInvalidArgument);
  }

  // 3. Missing suffix_word_verbalizer (even for pitch-only uptraining).
  {
    flatbuffers::FlatBufferBuilder pop_fbb;
    const auto dict_vec =
        subako_nlp::CreateVectorFromVector(base_pop->dictionary(), &pop_fbb);
    pop_fbb.Finish(CreateJapaneseLatticePopulatorData(
        pop_fbb, /*suffix_word_verbalizer=*/0, /*monetary_data=*/0,
        /*time_zone_data=*/0, dict_vec));
    spec_.set_initial_model(
        write_model_with_populator(pop_fbb, "no_suffix.bin"));
    JapaneseTrainerSpec ja;
    ja.mutable_path_trainer_spec()->set_skip_train(true);
    ASSERT_TRUE(spec_.mutable_language_spec()->PackFrom(ja));
    EXPECT_EQ(Prepare(spec_).status().code(),
              absl::StatusCode::kInvalidArgument);
  }
}

TEST_F(PrepareTest, PitchOnlySkipsPathInputs) {
  JapaneseTrainerSpec ja;
  ja.mutable_path_trainer_spec()->set_skip_train(true);
  ASSERT_TRUE(spec_.mutable_language_spec()->PackFrom(ja));
  spec_.clear_training_data();
  spec_.clear_test_data();
  ABSL_ASSERT_OK_AND_ASSIGN(const auto inputs, Prepare(spec_));
  EXPECT_TRUE(inputs.training.sentences().empty());
  EXPECT_TRUE(inputs.validation.sentences().empty());
}

TEST_F(PrepareTest, RejectsDisablingBothScorers) {
  JapaneseTrainerSpec ja;
  ja.mutable_path_trainer_spec()->set_skip_train(true);
  ja.mutable_pitch_accent_trainer_spec()->set_skip_train(true);
  ASSERT_TRUE(spec_.mutable_language_spec()->PackFrom(ja));
  EXPECT_EQ(Prepare(spec_).status().code(), absl::StatusCode::kInvalidArgument);
}

TEST_F(PrepareTest, RequiresValidationForPathUpdates) {
  spec_.clear_test_data();
  const auto result = Prepare(spec_);
  EXPECT_EQ(result.status().code(), absl::StatusCode::kInvalidArgument);
  EXPECT_THAT(result.status().message(), HasSubstr("--test_data"));
}

TEST_F(PrepareTest, ReportsFirstBadValidationLineInInputOrder) {
  ABSL_ASSERT_OK(filesystem::SetContents(spec_.test_data(0),
                                         "Dr{どくたー}\nDr{ねこ}\nDr{いぬ}\n"));
  const auto result = Prepare(spec_);
  EXPECT_EQ(result.status().code(), absl::StatusCode::kInvalidArgument);
  EXPECT_THAT(result.status().message(), HasSubstr("validation"));
  EXPECT_THAT(result.status().message(), HasSubstr("dev.mcorpus:2"));
  EXPECT_THAT(result.status().message(), HasSubstr("ねこ"));
}

TEST_F(PrepareTest, PermissiveModeDropsUnlabeledFragmentsButKeepsContext) {
  spec_.set_allow_uptraining_alignment_failures(true);
  ABSL_ASSERT_OK(filesystem::SetContents(
      spec_.training_data(0), "前[Dr]{ねこ}後\n前[Dr]{どくたー}後\n"));
  ABSL_ASSERT_OK_AND_ASSIGN(const auto inputs, Prepare(spec_));
  ASSERT_EQ(inputs.training.sentences_size(), 1);
  const auto& sentence = inputs.training.sentences(0);
  ASSERT_EQ(sentence.tokens_size(), 3);
  EXPECT_EQ(sentence.tokens(0).token_type(), Token::LITERAL);
  EXPECT_EQ(sentence.tokens(1).surface(), "Dr");
  EXPECT_EQ(sentence.tokens(2).token_type(), Token::LITERAL);
}

TEST(ResegmentPitchExamplesTest, RetainsPitchButSkipsPronunciationOnlyLines) {
  const auto analyzer = LoadJapaneseAnalyzerLinear(TestModelPath());
  TrainingCorpus input;
  ABSL_ASSERT_OK(ParseMcorpus("Dr{どくたー}\nDr(^どくたー)カー(か!ー)\n",
                              /*add_line_summary=*/false, "", &input));
  ABSL_ASSERT_OK_AND_ASSIGN(
      const auto aligned, ResegmentPitchExamples(analyzer, input, TrainerSpec{},
                                                 /*is_test=*/false));
  ASSERT_EQ(aligned.sentences_size(), 1);
  const auto& sentence = aligned.sentences(0);
  ASSERT_EQ(sentence.tokens_size(), 2);
  ASSERT_EQ(sentence.tokens(0).pron_parts_size(), 1);
  ASSERT_EQ(sentence.tokens(1).pron_parts_size(), 1);
  EXPECT_TRUE(sentence.tokens(0).pron_parts(0).accent().begin_group());
  const auto& second = sentence.tokens(1).pron_parts(0);
  ASSERT_TRUE(second.has_accent());
  EXPECT_FALSE(second.accent().begin_group());
  EXPECT_EQ(second.accent().type(), 1);
}

TEST(ResegmentPitchExamplesTest, StrictModeReportsUnmatchedPause) {
  const auto analyzer = LoadJapaneseAnalyzerLinear(TestModelPath());
  TrainingCorpus input;
  ABSL_ASSERT_OK(ParseMcorpus("カー(^か!ー)Dr{sil}\n",
                              /*add_line_summary=*/true, "dev", &input));
  const auto result = ResegmentPitchExamples(analyzer, input, TrainerSpec{},
                                             /*is_test=*/true);
  EXPECT_EQ(result.status().code(), absl::StatusCode::kInvalidArgument);
  EXPECT_THAT(result.status().message(), HasSubstr("validation pitch"));
  EXPECT_THAT(result.status().message(), HasSubstr("dev:1"));
  EXPECT_THAT(result.status().message(), HasSubstr("Dr"));
}

TEST(ResegmentPitchExamplesTest, PermissiveModeKeepsOnlyLabeledFragments) {
  const auto analyzer = LoadJapaneseAnalyzerLinear(TestModelPath());
  TrainingCorpus input;
  ABSL_ASSERT_OK(ParseMcorpus("カー(^か!ー)Dr{sil}カー{かー}\n",
                              /*add_line_summary=*/false, "", &input));
  TrainerSpec spec;
  spec.set_allow_uptraining_alignment_failures(true);
  ABSL_ASSERT_OK_AND_ASSIGN(
      const auto aligned,
      ResegmentPitchExamples(analyzer, input, spec, /*is_test=*/false));
  ASSERT_EQ(aligned.sentences_size(), 1);
  const auto& sentence = aligned.sentences(0);
  ASSERT_EQ(sentence.tokens_size(), 1);
  EXPECT_EQ(sentence.tokens(0).surface(), "カー");
  ASSERT_EQ(sentence.tokens(0).pron_parts_size(), 1);
  EXPECT_TRUE(sentence.tokens(0).pron_parts(0).has_accent());
}

}  // namespace
}  // namespace mecari::uptraining
