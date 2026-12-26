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

#include "mecari/corpus/resegment_sentence.h"

#include "absl/status/status_matchers.h"
#include "absl/strings/string_view.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "mecari/base_japanese_analyzer.h"
#include "mecari/corpus.pb.h"
#include "mecari/japanese_analyzer_linear.h"
#include "mecari/japanese_analyzer_linear_file_loader.h"
#include "mecari/japanese_lattice_mecari.h"
#include "mecari/japanese_lattice_populator_resources.h"
#include "mecari/pron_type.h"
#include "mecari/testing/get_runfiles_dir.h"
#include "mecari/testing/parse_text_proto.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"

namespace mecari {
namespace {

using ::mecari::ParseTextProtoOrDie;
using ::protobuf_matchers::EqualsProto;

constexpr char kTestModelPath[] = "mecari/mecari/corpus/testdata/test.model";

const JapaneseAnalyzerLinear<JapaneseLatticeMecari>& TestAnalyzer() {
  static const auto* const kAnalyzer =
      new JapaneseAnalyzerLinear<JapaneseLatticeMecari>(
          LoadJapaneseAnalyzerLinear(
              ::mecari::testing::GetDataDependencyFilepath(kTestModelPath)));
  return *kAnalyzer;
}

const BaseJapaneseAnalyzer<JapaneseLatticeMecari>& TenjiTestAnalyzer() {
  static const auto* const kAnalyzer = [] {
    JapaneseLatticePopulatorResources resources;
    resources.dictionary = &TestAnalyzer().dictionary();
    resources.suffix_word_verbalizer = &TestAnalyzer().suffix_word_verbalizer();
    resources.monetary_data = TestAnalyzer().monetary_data();
    resources.time_zone_data = TestAnalyzer().time_zone_data();
    resources.pron_type = PronType::kTenji;
    return new BaseJapaneseAnalyzer<JapaneseLatticeMecari>(resources);
  }();
  return *kAnalyzer;
}

Token MakeToken(absl::string_view surface, absl::string_view pron) {
  Token token;
  token.set_surface(surface);
  token.add_pron_parts()->set_pron(pron);
  return token;
}

TEST(ResegmentSentenceTest, Basic) {
  const AnnotatedSentence input_sentence = ParseTextProtoOrDie(R"pb(
    tokens {
      surface: "Drカー"
      pron_parts {
        pron: "どくたー"
        accent { begin_group: true }
      }
      pron_parts {
        pron: "かー"
        accent { type: 1 }
      }
    }
  )pb");
  TrainingCorpus output, failed;
  ABSL_ASSERT_OK(ResegmentSentence(TestAnalyzer(), input_sentence, "",
                                   /*fallback_without_accents=*/false, &output,
                                   &failed));
  EXPECT_THAT(output, EqualsProto(R"pb(
                sentences {
                  tokens {
                    surface: "Dr"
                    pron_parts {
                      pron: "どくたー"
                      lex_accent_type: 1
                      accent { begin_group: true }
                    }
                    summary: "Drカー:^どくたー >か!ー"
                  }
                  tokens {
                    surface: "カー"
                    pron_parts {
                      pron: "かー"
                      lex_accent_type: 1
                      accent { type: 1 }
                    }
                  }
                }
              )pb"));
  EXPECT_THAT(failed, EqualsProto(R"pb()pb"));
}

TEST(ResegmentSentenceTest, Basic2) {
  const AnnotatedSentence input_sentence = ParseTextProtoOrDie(R"pb(
    tokens {
      surface: "Drカー"
      pron_parts {
        pron: "どくたー"
        accent { begin_group: true type: 3 }
      }
      pron_parts {
        pron: "かー"
        accent {}
      }
    }
  )pb");
  TrainingCorpus output, failed;
  ABSL_ASSERT_OK(ResegmentSentence(TestAnalyzer(), input_sentence, "",
                                   /*fallback_without_accents=*/false, &output,
                                   &failed));
  EXPECT_THAT(output, EqualsProto(R"pb(
                sentences {
                  tokens {
                    surface: "Dr"
                    pron_parts {
                      pron: "どくたー"
                      lex_accent_type: 1
                      accent { begin_group: true type: 3 }
                    }
                    summary: "Drカー:^どくた!ー >かー"
                  }
                  tokens {
                    surface: "カー"
                    pron_parts {
                      pron: "かー"
                      lex_accent_type: 1
                      accent {}
                    }
                  }
                }
              )pb"));
  EXPECT_THAT(failed, EqualsProto(R"pb()pb"));
}

TEST(ResegmentSentenceTest, OovEmptyPronEmitsLiteralToken) {
  const AnnotatedSentence input_sentence = ParseTextProtoOrDie(R"pb(
    tokens {
      surface: "Dr"
      pron_parts { pron: "どくたー" }
    }
    tokens {
      surface: "†"
      pron_parts { pron: "∅" }
    }
    tokens {
      surface: "‡"
      pron_parts { pron: "∅" }
    }
    tokens {
      surface: "カー"
      pron_parts { pron: "かー" }
    }
  )pb");
  TrainingCorpus output, failed;
  ABSL_ASSERT_OK(ResegmentSentence(TestAnalyzer(), input_sentence, "",
                                   /*fallback_without_accents=*/false, &output,
                                   &failed));
  EXPECT_THAT(output, EqualsProto(R"pb(
                sentences {
                  tokens {
                    surface: "Dr"
                    pron_parts { pron: "どくたー" lex_accent_type: 1 }
                    summary: "Dr†‡カー:どくたー ∅ ∅ かー"
                  }
                  tokens {
                    surface: "†‡"
                    pron_parts { pron: "*" }
                    token_type: LITERAL
                  }
                  tokens {
                    surface: "カー"
                    pron_parts { pron: "かー" lex_accent_type: 1 }
                  }
                }
              )pb"));
  EXPECT_THAT(failed, EqualsProto(R"pb()pb"));
}

TEST(ResegmentSentenceTest, OovImplicitEmptyPronInCompoundEmitsLiteralToken) {
  const AnnotatedSentence input_sentence = ParseTextProtoOrDie(R"pb(
    tokens {
      surface: "Dr†カー"
      pron_parts { pron: "どくたー" }
      pron_parts { pron: "かー" }
    }
  )pb");
  TrainingCorpus output, failed;
  ABSL_ASSERT_OK(ResegmentSentence(TestAnalyzer(), input_sentence, "",
                                   /*fallback_without_accents=*/false, &output,
                                   &failed));
  EXPECT_THAT(output, EqualsProto(R"pb(
                sentences {
                  tokens {
                    surface: "Dr"
                    pron_parts { pron: "どくたー" lex_accent_type: 1 }
                    summary: "Dr†カー:どくたー かー"
                  }
                  tokens {
                    surface: "†"
                    pron_parts { pron: "*" }
                    token_type: LITERAL
                  }
                  tokens {
                    surface: "カー"
                    pron_parts { pron: "かー" lex_accent_type: 1 }
                  }
                }
              )pb"));
  EXPECT_THAT(failed, EqualsProto(R"pb()pb"));
}

TEST(ResegmentSentenceTest, DictionaryEmptyPronStaysToken) {
  const AnnotatedSentence input_sentence = ParseTextProtoOrDie(R"pb(
    tokens {
      surface: "Dr"
      pron_parts { pron: "どくたー" }
    }
    tokens {
      surface: "・"
      pron_parts { pron: "∅" }
    }
    tokens {
      surface: "カー"
      pron_parts { pron: "かー" }
    }
  )pb");
  TrainingCorpus output, failed;
  ABSL_ASSERT_OK(ResegmentSentence(TestAnalyzer(), input_sentence, "",
                                   /*fallback_without_accents=*/false, &output,
                                   &failed));
  EXPECT_THAT(output, EqualsProto(R"pb(
                sentences {
                  tokens {
                    surface: "Dr"
                    pron_parts { pron: "どくたー" lex_accent_type: 1 }
                    summary: "Dr・カー:どくたー ∅ かー"
                  }
                  tokens {
                    surface: "・"
                    pron_parts { pron: "∅" }
                  }
                  tokens {
                    surface: "カー"
                    pron_parts { pron: "かー" lex_accent_type: 1 }
                  }
                }
              )pb"));
  EXPECT_THAT(failed, EqualsProto(R"pb()pb"));
}

TEST(ResegmentSentenceTest, FailedEmptyPronCompoundStillFails) {
  const AnnotatedSentence input_sentence = ParseTextProtoOrDie(R"pb(
    tokens {
      surface: "Drカー"
      pron_parts { pron: "∅" }
    }
  )pb");
  TrainingCorpus output, failed;
  ABSL_ASSERT_OK(ResegmentSentence(TestAnalyzer(), input_sentence, "",
                                   /*fallback_without_accents=*/false, &output,
                                   &failed));
  EXPECT_THAT(output, EqualsProto(R"pb()pb"));
  EXPECT_THAT(failed, EqualsProto(R"pb(
                sentences {
                  tokens {
                    surface: "Drカー"
                    pron_parts { pron: "∅" }
                    token_type: COMPOUND
                    eos: true
                    summary: "!error_compound_node:Drカー:∅"
                  }
                }
              )pb"));
}

TEST(ResegmentSentenceTest, AnnotationInsertedEmptyPronStaysToken) {
  const AnnotatedSentence input_sentence = ParseTextProtoOrDie(R"pb(
    tokens {
      surface: "Dr"
      pron_parts { pron: "∅" }
    }
  )pb");
  TrainingCorpus output, failed;
  ABSL_ASSERT_OK(ResegmentSentence(TestAnalyzer(), input_sentence, "",
                                   /*fallback_without_accents=*/false, &output,
                                   &failed));
  EXPECT_THAT(output, EqualsProto(R"pb(
                sentences {
                  tokens {
                    surface: "Dr"
                    pron_parts { pron: "∅" }
                    summary: "Dr:∅"
                  }
                }
              )pb"));
  EXPECT_THAT(failed, EqualsProto(R"pb()pb"));
}

TEST(ResegmentSentenceTenjiHelpersTest, RelaxNonKanaOrKanjiTokensForTenji) {
  AnnotatedSentence sentence = ParseTextProtoOrDie(R"pb(
    tokens {
      surface: "Dr"
      pron_parts { pron: "どくたー" }
      semiotic_types: DIGITS_EN
    }
    tokens {
      surface: "カー"
      pron_parts { pron: "かー" }
      has_preceding_space: true
    }
    tokens {
      surface: "α"
      pron_parts { pron: "あるふぁ" }
      has_preceding_space: true
    }
    tokens {
      surface: "ABC"
      pron_parts { pron: "*" }
      token_type: LITERAL
    }
    tokens {
      surface: "。"
      pron_parts { pron: "sil-m" }
    }
    tokens {
      surface: "XYZ"
      pron_parts { pron: "*" }
    }
  )pb");

  EXPECT_EQ(
      resegment_sentence_internal::RelaxNonKanaOrKanjiTokensForTenji(sentence),
      2);
  EXPECT_THAT(sentence, EqualsProto(R"pb(
                tokens {
                  surface: "Dr"
                  pron_parts { pron: "*" }
                  token_type: LITERAL
                }
                tokens {
                  surface: "カー"
                  pron_parts { pron: "かー" }
                  has_preceding_space: true
                }
                tokens {
                  surface: "α"
                  pron_parts { pron: "*" }
                  has_preceding_space: true
                  token_type: LITERAL
                }
                tokens {
                  surface: "ABC"
                  pron_parts { pron: "*" }
                  token_type: LITERAL
                }
                tokens {
                  surface: "。"
                  pron_parts { pron: "sil-m" }
                }
                tokens {
                  surface: "XYZ"
                  pron_parts { pron: "*" }
                }
              )pb"));
}

TEST(ResegmentSentenceTenjiHelpersTest, HasNonLiteralToken) {
  EXPECT_FALSE(
      resegment_sentence_internal::HasNonLiteralToken(AnnotatedSentence()));
  EXPECT_FALSE(
      resegment_sentence_internal::HasNonLiteralToken(ParseTextProtoOrDie(R"pb(
        tokens {
          surface: "ABC"
          pron_parts { pron: "*" }
          token_type: LITERAL
        }
        tokens {
          surface: "。"
          pron_parts { pron: "*" }
          token_type: LITERAL
        }
      )pb")));
  EXPECT_TRUE(
      resegment_sentence_internal::HasNonLiteralToken(ParseTextProtoOrDie(R"pb(
        tokens {
          surface: "左折する"
          pron_parts { pron: "*" }
          token_type: LITERAL
        }
        tokens {
          surface: "。"
          pron_parts { pron: "sil-m" }
          token_type: TOKEN
        }
      )pb")));
}

TEST(ResegmentSentenceTenjiHelpersTest, IsTenjiUnsupportedSemioticToken) {
  using resegment_sentence_internal::IsTenjiUnsupportedSemioticToken;

  // Currency symbols.
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(MakeToken("$100", "ひゃくどる")));
  EXPECT_TRUE(
      IsTenjiUnsupportedSemioticToken(MakeToken("＄50", "ごじゅーどる")));
  EXPECT_TRUE(
      IsTenjiUnsupportedSemioticToken(MakeToken("€10", "じゅーゆーろ")));
  EXPECT_TRUE(
      IsTenjiUnsupportedSemioticToken(MakeToken("£20", "にじゅーぽんど")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(MakeToken("¥100", "ひゃくえん")));
  EXPECT_TRUE(
      IsTenjiUnsupportedSemioticToken(MakeToken("￥500", "ごひゃくえん")));

  // Colons and slashes with digits (times, ratios, fractions, slash dates).
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(
      MakeToken("14:15", "じゅーよじじゅーごふん")));
  EXPECT_TRUE(
      IsTenjiUnsupportedSemioticToken(MakeToken("１：１０", "いったいじゅー")));
  EXPECT_TRUE(
      IsTenjiUnsupportedSemioticToken(MakeToken("1/2", "にぶんのいち")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(
      MakeToken("2020/5/1", "にせんにじゅーねんごがつついたち")));
  EXPECT_TRUE(
      IsTenjiUnsupportedSemioticToken(MakeToken("１／４", "よんぶんのいち")));
  EXPECT_TRUE(
      IsTenjiUnsupportedSemioticToken(MakeToken("1\u20442", "にぶんのいち")));

  // Dot decimals/dates without てん/こんま (money subunits, dot dates).
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(
      MakeToken("13.37米ドル", "じゅーさんべーどるさんじゅーななせんと")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(
      MakeToken("89.49円", "はちじゅーきゅーえんよんじゅーきゅーせん")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(
      MakeToken("0.36元", "さんじゅーろくふぇん")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(
      MakeToken("明10.10.10", "めーじじゅーねんじゅーがつとーか")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(
      MakeToken("9.27", "くがつにじゅーしちにち")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(
      MakeToken("9．27", "くがつにじゅーしちにち")));

  // Digit-dash-digit (hyphen dates, numeric scores/ranges).
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(
      MakeToken("21-44", "にじゅーいったいよんじゅーよん")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(
      MakeToken("2012-1-1", "にせんじゅーにねんいちがつついたち")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(
      MakeToken("大11-10-09", "たいしょーじゅーいちねんじゅーがつここのか")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(MakeToken("1−2", "いちからに")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(MakeToken("1‐2", "いちからに")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(MakeToken("1‑2", "いちからに")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(MakeToken("1‒2", "いちからに")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(MakeToken("1–2", "いちからに")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(MakeToken("1—2", "いちからに")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(MakeToken("1―2", "いちからに")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(MakeToken("1ー2", "いちからに")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(MakeToken("1﹣2", "いちからに")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(MakeToken("1－2", "いちからに")));

  // English digit readings.
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(MakeToken("1", "わん")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(MakeToken("2", "つー")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(MakeToken("2", "とぅー")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(MakeToken("3", "すりー")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(MakeToken("4", "ふぉー")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(MakeToken("5", "ふぁいぶ")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(MakeToken("6", "しっくす")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(MakeToken("7", "せぶん")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(MakeToken("8", "えーと")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(MakeToken("8", "えいと")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(MakeToken("9", "ないん")));
  EXPECT_TRUE(
      IsTenjiUnsupportedSemioticToken(MakeToken("911", "ないんいれぶん")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(
      MakeToken("マルーン5", "まるーんふぁいぶ")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(
      MakeToken("乃木坂46", "のぎざかふぉーてぃーしっくす")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(
      MakeToken("3ポイント", "すりーぽいんと")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(MakeToken("0", "おー")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(MakeToken("０", "おー")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(MakeToken("10", "てん")));
  EXPECT_TRUE(
      IsTenjiUnsupportedSemioticToken(MakeToken("トップ10", "とっぷてん")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(MakeToken("#1", "なんばーわん")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(MakeToken("00", "だぶるおー")));
  EXPECT_TRUE(
      IsTenjiUnsupportedSemioticToken(MakeToken("000", "とりぷるおー")));
  EXPECT_TRUE(IsTenjiUnsupportedSemioticToken(MakeToken(".5", "ぽいんとご")));

  // Negative guards: valid Japanese numbers/counters and genuine typos must
  // NOT be treated as unsupported semiotic tokens.
  EXPECT_FALSE(
      IsTenjiUnsupportedSemioticToken(MakeToken("3.14", "さんてんいちよん")));
  EXPECT_FALSE(
      IsTenjiUnsupportedSemioticToken(MakeToken("3.14", "さんこんまいちよん")));
  EXPECT_FALSE(IsTenjiUnsupportedSemioticToken(
      MakeToken("0.2ポイント", "れーてんにぽいんと")));
  EXPECT_FALSE(
      IsTenjiUnsupportedSemioticToken(MakeToken("10点", "じゅってん")));
  EXPECT_FALSE(
      IsTenjiUnsupportedSemioticToken(MakeToken("10店", "じゅってん")));
  EXPECT_FALSE(
      IsTenjiUnsupportedSemioticToken(MakeToken("10天", "じゅってん")));
  EXPECT_FALSE(
      IsTenjiUnsupportedSemioticToken(MakeToken("10展", "じゅってん")));
  EXPECT_FALSE(
      IsTenjiUnsupportedSemioticToken(MakeToken("10.5", "じゅってんご")));
  EXPECT_FALSE(
      IsTenjiUnsupportedSemioticToken(MakeToken("10．5", "じゅってんご")));
  EXPECT_FALSE(
      IsTenjiUnsupportedSemioticToken(MakeToken("10・5", "じゅってんご")));
  EXPECT_FALSE(IsTenjiUnsupportedSemioticToken(MakeToken("2通", "につー")));
  EXPECT_FALSE(IsTenjiUnsupportedSemioticToken(
      MakeToken("2万1000通", "にまんいっせんつー")));
  EXPECT_FALSE(IsTenjiUnsupportedSemioticToken(MakeToken("1椀", "ひとわん")));
  EXPECT_FALSE(IsTenjiUnsupportedSemioticToken(
      MakeToken("1組の夫婦茶碗", "ひとくみのめおとじゃわん")));
  EXPECT_FALSE(IsTenjiUnsupportedSemioticToken(MakeToken("1湾", "いちわん")));
  EXPECT_FALSE(
      IsTenjiUnsupportedSemioticToken(MakeToken("7インチ", "なないんち")));
  EXPECT_FALSE(IsTenjiUnsupportedSemioticToken(
      MakeToken("17インチ", "じゅーなないんち")));
  EXPECT_FALSE(IsTenjiUnsupportedSemioticToken(
      MakeToken("97インチ", "きゅーじゅーなないんち")));
  EXPECT_FALSE(
      IsTenjiUnsupportedSemioticToken(MakeToken("1ミリオン", "いちみりおん")));
  EXPECT_FALSE(
      IsTenjiUnsupportedSemioticToken(MakeToken("7イレブン", "なないれぶん")));
  EXPECT_FALSE(IsTenjiUnsupportedSemioticToken(
      MakeToken("二・二六事件", "ににろくじけん")));
  EXPECT_FALSE(IsTenjiUnsupportedSemioticToken(
      MakeToken("東京-大阪", "とーきょーおーさか")));
  EXPECT_FALSE(IsTenjiUnsupportedSemioticToken(MakeToken("100", "ひゃく")));
  EXPECT_FALSE(IsTenjiUnsupportedSemioticToken(MakeToken("カー", "ぎゃく")));
}

TEST(ResegmentSentenceTenjiHelpersTest, RelaxFailedTenjiSemioticTokens) {
  AnnotatedSentence sentence = ParseTextProtoOrDie(R"pb(
    tokens {
      surface: "14:15"
      pron_parts { pron: "じゅーよじじゅーごふん" }
    }
    tokens {
      surface: "カー"
      pron_parts { pron: "かー" }
      has_preceding_space: true
    }
    tokens {
      surface: "1/2"
      pron_parts { pron: "にぶんのいち" }
      has_preceding_space: true
    }
  )pb");

  // Only the second span ("1/2") failed as a COMPOUND token.
  const AnnotatedSentence full_sentence = ParseTextProtoOrDie(R"pb(
    tokens {
      surface: "14:15"
      pron_parts { pron: "じゅーよじじゅーごふん" }
      token_type: TOKEN
    }
    tokens {
      surface: "カー"
      pron_parts { pron: "かー" }
      has_preceding_space: true
      token_type: TOKEN
    }
    tokens {
      surface: "1/2"
      pron_parts { pron: "にぶんのいち" }
      has_preceding_space: true
      token_type: COMPOUND
    }
  )pb");

  EXPECT_EQ(resegment_sentence_internal::RelaxFailedTenjiSemioticTokens(
                full_sentence, /*analyze_failed=*/false, sentence),
            1);
  // 14:15 did not overlap the failed range, so it stayed untouched; 1/2 was
  // relaxed to LITERAL.
  EXPECT_EQ(sentence.tokens(0).token_type(), Token::TOKEN);
  EXPECT_EQ(sentence.tokens(1).token_type(), Token::TOKEN);
  EXPECT_EQ(sentence.tokens(2).token_type(), Token::LITERAL);
  EXPECT_EQ(sentence.tokens(2).pron_parts(0).pron(), "*");

  // When analyze_failed is true, all unsupported semiotic tokens are relaxed.
  EXPECT_EQ(resegment_sentence_internal::RelaxFailedTenjiSemioticTokens(
                AnnotatedSentence(), /*analyze_failed=*/true, sentence),
            1);
  EXPECT_EQ(sentence.tokens(0).token_type(), Token::LITERAL);
  EXPECT_EQ(sentence.tokens(1).token_type(), Token::TOKEN);
}

TEST(ResegmentSentenceTest, TenjiRelaxesLatinTokenAndKeepsJapanese) {
  const AnnotatedSentence input_sentence = ParseTextProtoOrDie(R"pb(
    tokens {
      surface: "Dr"
      pron_parts { pron: "どくたー" }
    }
    tokens {
      surface: "カー"
      pron_parts { pron: "かー" }
    }
  )pb");
  TrainingCorpus output, failed;
  ResegmentStats stats;
  ABSL_ASSERT_OK(ResegmentSentence(TenjiTestAnalyzer(), input_sentence, "",
                                   /*fallback_without_accents=*/true, &output,
                                   &failed, /*report_inserted_nodes=*/false,
                                   &stats));
  EXPECT_EQ(stats.relaxed_tenji_tokens, 1);
  EXPECT_EQ(stats.skipped_non_tenji, 0);
  EXPECT_THAT(failed, EqualsProto(R"pb()pb"));
  EXPECT_THAT(output, EqualsProto(R"pb(
                sentences {
                  tokens {
                    surface: "Dr"
                    pron_parts { pron: "*" }
                    token_type: LITERAL
                    summary: "Drカー:どくたー かー"
                  }
                  tokens {
                    surface: "カー"
                    pron_parts { pron: "かー" lex_accent_type: 1 }
                  }
                }
              )pb"));
}

TEST(ResegmentSentenceTest, TenjiSkipsPureLatinSentence) {
  const AnnotatedSentence input_sentence = ParseTextProtoOrDie(R"pb(
    tokens {
      surface: "Dr"
      pron_parts { pron: "どくたー" }
    }
  )pb");
  TrainingCorpus output, failed;
  ResegmentStats stats;
  ABSL_ASSERT_OK(ResegmentSentence(TenjiTestAnalyzer(), input_sentence, "",
                                   /*fallback_without_accents=*/true, &output,
                                   &failed, /*report_inserted_nodes=*/false,
                                   &stats));
  EXPECT_EQ(stats.relaxed_tenji_tokens, 1);
  EXPECT_EQ(stats.skipped_non_tenji, 1);
  EXPECT_THAT(output, EqualsProto(R"pb()pb"));
  EXPECT_THAT(failed, EqualsProto(R"pb()pb"));
}

TEST(ResegmentSentenceTest,
     TenjiPass2RelaxesUnsupportedSemioticAndKeepsAccent) {
  const AnnotatedSentence input_sentence = ParseTextProtoOrDie(R"pb(
    tokens {
      surface: "カー"
      pron_parts {
        pron: "かー"
        accent { begin_group: true type: 1 }
      }
    }
    tokens {
      surface: "14:15"
      pron_parts {
        pron: "じゅーよじじゅーごふん"
        accent { begin_group: true type: 1 }
      }
    }
    tokens {
      surface: "カー"
      pron_parts {
        pron: "かー"
        accent { begin_group: true type: 1 }
      }
    }
  )pb");
  TrainingCorpus output, failed;
  ResegmentStats stats;
  ABSL_ASSERT_OK(ResegmentSentence(TenjiTestAnalyzer(), input_sentence, "",
                                   /*fallback_without_accents=*/true, &output,
                                   &failed, /*report_inserted_nodes=*/false,
                                   &stats));
  EXPECT_EQ(stats.relaxed_tenji_tokens, 1);
  EXPECT_EQ(stats.skipped_non_tenji, 0);
  EXPECT_THAT(failed, EqualsProto(R"pb()pb"));
  EXPECT_THAT(
      output, EqualsProto(R"pb(
        sentences {
          tokens {
            surface: "カー"
            pron_parts {
              pron: "かー"
              lex_accent_type: 1
              accent { begin_group: true type: 1 }
            }
            summary: "カー14:15カー:^か!ー ^じゅ!ーよじじゅーごふん ^か!ー"
          }
          tokens {
            surface: "14:15"
            pron_parts { pron: "*" }
            token_type: LITERAL
          }
          tokens {
            surface: "カー"
            pron_parts {
              pron: "かー"
              lex_accent_type: 1
              accent { begin_group: true type: 1 }
            }
          }
        }
      )pb"));
}

TEST(ResegmentSentenceTest, TenjiPass2SkipsPureSemioticSentence) {
  const AnnotatedSentence input_sentence = ParseTextProtoOrDie(R"pb(
    tokens {
      surface: "14:15"
      pron_parts { pron: "じゅーよじじゅーごふん" }
    }
    tokens {
      surface: "。"
      pron_parts { pron: "*" }
      token_type: LITERAL
    }
  )pb");
  TrainingCorpus output, failed;
  ResegmentStats stats;
  ABSL_ASSERT_OK(ResegmentSentence(TenjiTestAnalyzer(), input_sentence, "",
                                   /*fallback_without_accents=*/true, &output,
                                   &failed, /*report_inserted_nodes=*/false,
                                   &stats));
  EXPECT_EQ(stats.relaxed_tenji_tokens, 1);
  EXPECT_EQ(stats.skipped_non_tenji, 1);
  EXPECT_THAT(output, EqualsProto(R"pb()pb"));
  EXPECT_THAT(failed, EqualsProto(R"pb()pb"));
}

TEST(ResegmentSentenceTest, TenjiPostFilterSkipsAllLiteralOutputAfterOovEmpty) {
  const AnnotatedSentence input_sentence = ParseTextProtoOrDie(R"pb(
    tokens {
      surface: "Dr"
      pron_parts { pron: "どくたー" }
    }
    tokens {
      surface: "†"
      pron_parts { pron: "∅" }
    }
  )pb");
  TrainingCorpus output, failed;
  ResegmentStats stats;
  ABSL_ASSERT_OK(ResegmentSentence(TenjiTestAnalyzer(), input_sentence, "",
                                   /*fallback_without_accents=*/true, &output,
                                   &failed, /*report_inserted_nodes=*/false,
                                   &stats));
  EXPECT_EQ(stats.relaxed_tenji_tokens, 1);
  EXPECT_EQ(stats.skipped_non_tenji, 1);
  EXPECT_THAT(output, EqualsProto(R"pb()pb"));
  EXPECT_THAT(failed, EqualsProto(R"pb()pb"));
}

TEST(ResegmentSentenceTest, TenjiGenuineJapaneseMismatchStillFails) {
  const AnnotatedSentence input_sentence = ParseTextProtoOrDie(R"pb(
    tokens {
      surface: "カーカー"
      pron_parts { pron: "ぎゃくぎゃく" }
    }
  )pb");
  TrainingCorpus output, failed;
  ResegmentStats stats;
  ABSL_ASSERT_OK(ResegmentSentence(TenjiTestAnalyzer(), input_sentence, "",
                                   /*fallback_without_accents=*/true, &output,
                                   &failed, /*report_inserted_nodes=*/false,
                                   &stats));
  EXPECT_EQ(stats.relaxed_tenji_tokens, 0);
  EXPECT_EQ(stats.skipped_non_tenji, 0);
  EXPECT_THAT(output, EqualsProto(R"pb()pb"));
  EXPECT_EQ(failed.sentences_size(), 1);
}

TEST(ResegmentSentenceTest, TenjiEmptySurfaceTokenBetweenSilAndLatin) {
  const AnnotatedSentence input_sentence = ParseTextProtoOrDie(R"pb(
    tokens {
      surface: "カー"
      pron_parts { pron: "かー" }
    }
    tokens {
      surface: "、"
      pron_parts { pron: "sil" }
    }
    tokens {
      surface: ""
      pron_parts { pron: "∅" }
      has_preceding_space: true
    }
    tokens {
      surface: "J1"
      pron_parts { pron: "じぇーわん" }
    }
    tokens {
      surface: ""
      pron_parts { pron: "∅" }
      has_preceding_space: true
    }
    tokens {
      surface: "カー"
      pron_parts { pron: "かー" }
    }
  )pb");
  TrainingCorpus output, failed;
  ResegmentStats stats;
  ABSL_ASSERT_OK(ResegmentSentence(TenjiTestAnalyzer(), input_sentence, "",
                                   /*fallback_without_accents=*/true, &output,
                                   &failed, /*report_inserted_nodes=*/false,
                                   &stats));
  EXPECT_EQ(stats.relaxed_tenji_tokens, 1);
  EXPECT_EQ(stats.skipped_non_tenji, 0);
  EXPECT_THAT(failed, EqualsProto(R"pb()pb"));
  EXPECT_THAT(output, EqualsProto(R"pb(
                sentences {
                  tokens {
                    surface: "カー"
                    pron_parts { pron: "かー" lex_accent_type: 1 }
                    summary: "カー、 J1 カー:かー sil ∅ じぇーわん ∅ かー"
                  }
                  tokens {
                    surface: "、"
                    pron_parts { pron: "sil" }
                  }
                  tokens {
                    surface: "J1"
                    pron_parts { pron: "*" }
                    has_preceding_space: true
                    token_type: LITERAL
                  }
                  tokens {
                    surface: "カー"
                    pron_parts { pron: "かー" lex_accent_type: 1 }
                    has_preceding_space: true
                  }
                }
              )pb"));
}

TEST(ResegmentSentenceTest, EmptySurfaceOnlySentenceSkipsCleanly) {
  const AnnotatedSentence input_sentence = ParseTextProtoOrDie(R"pb(
    tokens {
      surface: ""
      pron_parts { pron: "∅" }
    }
    tokens {
      surface: ""
      pron_parts { pron: "∅" }
      has_preceding_space: true
    }
  )pb");

  TrainingCorpus tenji_output, tenji_failed;
  ResegmentStats stats;
  ABSL_ASSERT_OK(ResegmentSentence(TenjiTestAnalyzer(), input_sentence, "",
                                   /*fallback_without_accents=*/true,
                                   &tenji_output, &tenji_failed,
                                   /*report_inserted_nodes=*/false, &stats));
  EXPECT_EQ(stats.skipped_non_tenji, 1);
  EXPECT_EQ(stats.relaxed_tenji_tokens, 0);
  EXPECT_THAT(tenji_output, EqualsProto(R"pb()pb"));
  EXPECT_THAT(tenji_failed, EqualsProto(R"pb()pb"));

  TrainingCorpus prons_output, prons_failed;
  ABSL_ASSERT_OK(ResegmentSentence(TestAnalyzer(), input_sentence, "",
                                   /*fallback_without_accents=*/true,
                                   &prons_output, &prons_failed));
  EXPECT_THAT(prons_output, EqualsProto(R"pb()pb"));
  EXPECT_THAT(prons_failed, EqualsProto(R"pb()pb"));
}

TEST(ResegmentSentenceTest,
     PopulateSentenceForResegmentationDropsLeadingEmptyWithoutLeadingSpace) {
  const AnnotatedSentence input_sentence = ParseTextProtoOrDie(R"pb(
    tokens {
      surface: ""
      pron_parts { pron: "∅" }
      has_preceding_space: true
    }
    tokens {
      surface: "カー"
      pron_parts { pron: "かー" }
    }
  )pb");
  AnnotatedSentence output;
  PopulateSentenceForResegmentation(input_sentence, &output);
  EXPECT_THAT(output, EqualsProto(R"pb(
                tokens {
                  surface: "カー"
                  pron_parts { pron: "かー" }
                  token_type: COMPOUND
                }
              )pb"));
}

TEST(ResegmentSentenceTest,
     PopulateSentenceForResegmentationPreservesEmptySurfaceWithSpokenPron) {
  const AnnotatedSentence input_sentence = ParseTextProtoOrDie(R"pb(
    tokens {
      surface: "、"
      pron_parts { pron: "sil" }
    }
    tokens {
      surface: ""
      pron_parts { pron: "あんど" }
      has_preceding_space: true
    }
    tokens {
      surface: "J1"
      pron_parts { pron: "*" }
      token_type: LITERAL
    }
  )pb");
  AnnotatedSentence output;
  PopulateSentenceForResegmentation(input_sentence, &output);
  EXPECT_THAT(output, EqualsProto(R"pb(
                tokens {
                  surface: "、"
                  pron_parts { pron: "sil" }
                  token_type: COMPOUND
                }
                tokens {
                  surface: ""
                  pron_parts { pron: "あんど" }
                  has_preceding_space: true
                  token_type: COMPOUND
                }
                tokens {
                  surface: "J1"
                  pron_parts { pron: "*" }
                  token_type: LITERAL
                }
              )pb"));
}

TEST(ResegmentSentenceTest,
     PopulateSentenceForResegmentationKeepsMergedSpaceAfterLeadingDrop) {
  const AnnotatedSentence input_sentence = ParseTextProtoOrDie(R"pb(
    tokens {
      surface: ""
      pron_parts { pron: "*" }
    }
    tokens {
      surface: ""
      pron_parts { pron: "あんど" }
      has_preceding_space: true
    }
    tokens {
      surface: "カー"
      pron_parts { pron: "かー" }
      has_preceding_space: true
    }
  )pb");
  AnnotatedSentence output;
  PopulateSentenceForResegmentation(input_sentence, &output);
  EXPECT_THAT(output, EqualsProto(R"pb(
                tokens {
                  surface: "カー"
                  pron_parts { pron: "あんど" }
                  pron_parts { pron: "かー" }
                  has_preceding_space: true
                  token_type: COMPOUND
                }
              )pb"));
}

}  // namespace
}  // namespace mecari
