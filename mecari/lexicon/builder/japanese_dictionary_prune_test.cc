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

#include "mecari/lexicon/builder/japanese_dictionary_prune.h"

#include "absl/status/status_matchers.h"
#include "absl/strings/string_view.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "mecari/corpus.pb.h"
#include "mecari/testing/corpus.h"
#include "mecari/testing/parse_text_proto.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"

namespace mecari {
namespace {

using ::mecari::ParseTextProtoOrDie;
using ::protobuf_matchers::EqualsProto;

TEST(JapaneseDictionaryPruneTest, BasicTest) {
  TextDictionary dictionary;

  // Unambiguous LSEQs.
  AddEntry("baba", "びーえーびーえー", &dictionary);
  AddEntry("ABABABAB", "えーびーえーびーえーびーえーびー", &dictionary);

  // Ambiguous LSEQ.
  AddEntry("KOA", "けーおーえー", &dictionary);
  AddEntry("KOA", "こあ", &dictionary);

  // Not an LSEQ or an LSEQ candidate.
  // Should be kept in dictionary and a case-folded version should be added.
  AddEntry("Dr.", "どくたー", &dictionary);

  // Mixed-case LSEQs keep their spelling.
  AddEntry("iOS", "あいおーえす", &dictionary);

  TrainingCorpus corpus;
  TextDictionary lseq_dictionary;
  ABSL_ASSERT_OK(DictionaryPrune(dictionary, corpus, lseq_dictionary));
  EXPECT_THAT(
      dictionary,
      EqualsProto(
          R"pb(entries {
                 surface: "KOA"
                 pron_parts { pron: "けー" lex_accent_type: 1 spelling: "K" }
                 pron_parts { pron: "おー" lex_accent_type: 1 spelling: "O" }
                 pron_parts { pron: "えー" lex_accent_type: 1 spelling: "A" }
               }
               entries {
                 surface: "KOA"
                 pron_parts { pron: "こあ" }
               }
               entries {
                 surface: "Dr."
                 pron_parts { pron: "どくたー" }
               }
               entries {
                 surface: "iOS"
                 pron_parts { pron: "あい" lex_accent_type: 1 spelling: "i" }
                 pron_parts { pron: "おー" lex_accent_type: 1 spelling: "O" }
                 pron_parts { pron: "えす" lex_accent_type: 1 spelling: "S" }
               }
               entries {
                 surface: "dr."
                 pron_parts { pron: "どくたー" }
               })pb"));
  EXPECT_THAT(
      corpus,
      EqualsProto(
          R"pb(sentences {
                 tokens {
                   surface: "ABABABAB"
                   pron_parts { pron: "えーびーえーびーえーびーえーびー" }
                   token_type: COMPOUND
                 }
               }
               sentences {
                 tokens {
                   surface: "baba"
                   pron_parts { pron: "びーえーびーえー" }
                   token_type: COMPOUND
                 }
               })pb"));
  EXPECT_THAT(
      lseq_dictionary,
      EqualsProto(
          R"pb(entries {
                 surface: "ABABABAB"
                 pron_parts { pron: "えー" lex_accent_type: 1 spelling: "A" }
                 pron_parts { pron: "びー" lex_accent_type: 1 spelling: "B" }
                 pron_parts { pron: "えー" lex_accent_type: 1 spelling: "A" }
                 pron_parts { pron: "びー" lex_accent_type: 1 spelling: "B" }
                 pron_parts { pron: "えー" lex_accent_type: 1 spelling: "A" }
                 pron_parts { pron: "びー" lex_accent_type: 1 spelling: "B" }
                 pron_parts { pron: "えー" lex_accent_type: 1 spelling: "A" }
                 pron_parts { pron: "びー" lex_accent_type: 1 spelling: "B" }
               }
               entries {
                 surface: "baba"
                 pron_parts { pron: "びー" lex_accent_type: 1 spelling: "b" }
                 pron_parts { pron: "えー" lex_accent_type: 1 spelling: "a" }
                 pron_parts { pron: "びー" lex_accent_type: 1 spelling: "b" }
                 pron_parts { pron: "えー" lex_accent_type: 1 spelling: "a" }
               })pb"));
}

TEST(JapaneseDictionaryPruneTest, PitchAccentTest) {
  TextDictionary dictionary;
  Token& hdmi = *dictionary.add_entries();
  hdmi.set_surface("HDMI");
  {
    Token::PronPart& part = *hdmi.add_pron_parts();
    part.set_pron("えいちでぃーえむあい");
    part.add_lex_accent_type(8);
  }

  TrainingCorpus corpus;
  TextDictionary lseq_dictionary;
  ABSL_ASSERT_OK(DictionaryPrune(dictionary, corpus, lseq_dictionary));
  EXPECT_THAT(dictionary, EqualsProto(R"pb()pb"));
  EXPECT_THAT(corpus,
              EqualsProto(R"pb(sentences {
                                 tokens {
                                   surface: "HDMI"
                                   pron_parts {
                                     pron: "えいちでぃーえむあい"
                                     accent { begin_group: true type: 8 }
                                   }
                                   token_type: COMPOUND
                                 }
                               })pb"));
  EXPECT_THAT(
      lseq_dictionary,
      EqualsProto(
          R"pb(entries {
                 surface: "HDMI"
                 pron_parts { pron: "えいち" lex_accent_type: 1 spelling: "H" }
                 pron_parts { pron: "でぃー" lex_accent_type: 1 spelling: "D" }
                 pron_parts { pron: "えむ" lex_accent_type: 1 spelling: "M" }
                 pron_parts { pron: "あい" lex_accent_type: 1 spelling: "I" }
               })pb"));
}

TEST(JapaneseDictionaryPruneTest, PruneForTenjiTest) {
  TextDictionary dictionary = ParseTextProtoOrDie(R"pb(
    entries {
      surface: "hello"
      pron_parts { pron: "はろー" }
    }
    entries {
      surface: "P太"
      pron_parts { pron: "ぴーた" }
    }
    entries {
      surface: "寝る"
      pron_parts { pron: "ねる" }
    }
  )pb");
  TrainingCorpus corpus = ParseTextProtoOrDie(R"pb(
    sentences {
      tokens {
        surface: "hello"
        pron_parts { pron: "はろー" }
        semiotic_types: DIGITS_EN
      }
      tokens {
        surface: "日本"
        pron_parts { pron: "にほん" }
      }
    }
  )pb");
  TrainingCorpus test_corpus;
  ABSL_ASSERT_OK(DictionaryPruneForTenji(dictionary, corpus, test_corpus));
  EXPECT_THAT(dictionary, EqualsProto(R"pb(entries {
                                             surface: "寝る"
                                             pron_parts { pron: "ねる" }
                                           })pb"));
  EXPECT_THAT(corpus, EqualsProto(R"pb(sentences {
                                         tokens {
                                           surface: "hello"
                                           pron_parts { pron: "*" }
                                           token_type: LITERAL
                                         }
                                         tokens {
                                           surface: "日本"
                                           pron_parts { pron: "にほん" }
                                         }
                                       })pb"));
}

}  // namespace
}  // namespace mecari
