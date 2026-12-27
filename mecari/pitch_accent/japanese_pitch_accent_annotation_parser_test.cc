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

#include "mecari/pitch_accent/japanese_pitch_accent_annotation_parser.h"

#include "absl/status/status_matchers.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "google/protobuf/repeated_ptr_field.h"
#include "gtest/gtest.h"
#include "mecari/corpus.pb.h"
#include "mecari/japanese_pron_and_lex_accent.h"
#include "mecari/pitch_accent/japanese_corpus_pitch_accent.h"
#include "mecari/testing/parse_text_proto.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"

namespace mecari {
namespace {

using ::absl_testing::IsOk;
using ::mecari::ParseTextProtoOrDie;
using ::protobuf_matchers::EqualsProto;
using ::testing::IsEmpty;
using ::testing::Not;

TEST(ParsePronWithLexicalAccentsTest, SinglePart_NoAccent) {
  Token token;
  ABSL_ASSERT_OK(
      ParsePronWithLexicalAccents("のう", token.mutable_pron_parts()));
  EXPECT_THAT(token, EqualsProto(R"pb(
                pron_parts { pron: "のう" }
              )pb"));
}

TEST(ParsePronWithLexicalAccentsTest, SinglePart_NoAccent_Spelling) {
  Token token;
  ABSL_ASSERT_OK(
      ParsePronWithLexicalAccents("のう/ノウ", token.mutable_pron_parts()));
  EXPECT_THAT(token, EqualsProto(R"pb(
                pron_parts { pron: "のう" spelling: "ノウ" }
              )pb"));
}

TEST(ParsePronPartWithLexicalAccentsTest, SinglePart_NoAccent_Spelling) {
  PronAndLexAccents out;
  ABSL_ASSERT_OK(ParsePronPartWithLexicalAccents("ひゃくとー/百十", &out));
  EXPECT_EQ(out.pron, "ひゃくとー");
  EXPECT_THAT(out.accents, IsEmpty());
  EXPECT_EQ(out.spelling, "百十");
}

TEST(ParsePronWithLexicalAccentsTest, SinglePart_SingleAccent) {
  Token token;
  ABSL_ASSERT_OK(
      ParsePronWithLexicalAccents("のう_1", token.mutable_pron_parts()));
  EXPECT_THAT(token, EqualsProto(R"pb(
                pron_parts { pron: "のう" lex_accent_type: 1 }
              )pb"));
}

TEST(ParsePronWithLexicalAccentsTest, SinglePart_SingleAccent_Spelling) {
  Token token;
  ABSL_ASSERT_OK(
      ParsePronWithLexicalAccents("のう_1/ノウ", token.mutable_pron_parts()));
  EXPECT_THAT(token, EqualsProto(R"pb(
                pron_parts { pron: "のう" lex_accent_type: 1 spelling: "ノウ" }
              )pb"));
}

TEST(ParsePronWithLexicalAccentsTest, SinglePart_TwoAccents) {
  Token token;
  ABSL_ASSERT_OK(
      ParsePronWithLexicalAccents("のう_1,3", token.mutable_pron_parts()));
  EXPECT_THAT(token, EqualsProto(R"pb(
                pron_parts {
                  pron: "のう"
                  lex_accent_type: [ 1, 3 ]
                }
              )pb"));
}

TEST(ParsePronWithLexicalAccentsTest, MultipleParts_NoAccents) {
  Token token;
  ABSL_ASSERT_OK(ParsePronWithLexicalAccents("のう あっせんと",
                                             token.mutable_pron_parts()));
  EXPECT_THAT(token, EqualsProto(R"pb(
                pron_parts { pron: "のう" }
                pron_parts { pron: "あっせんと" }
              )pb"));
}

TEST(ParsePronWithLexicalAccentsTest, MultipleParts_OnePartHasAccent) {
  Token token;
  ABSL_ASSERT_OK(ParsePronWithLexicalAccents("のう あっせんと_3,4",
                                             token.mutable_pron_parts()));
  EXPECT_THAT(token, EqualsProto(R"pb(
                pron_parts { pron: "のう" }
                pron_parts {
                  pron: "あっせんと"
                  lex_accent_type: [ 3, 4 ]
                }
              )pb"));
}

TEST(ParsePronWithLexicalAccentsTest, MultipleParts_AllPartsHaveAccent) {
  Token token;
  ABSL_ASSERT_OK(ParsePronWithLexicalAccents("のう_0,1 あっせんと_3,4",
                                             token.mutable_pron_parts()));
  EXPECT_THAT(token, EqualsProto(R"pb(
                pron_parts {
                  pron: "のう"
                  lex_accent_type: [ 0, 1 ]
                }
                pron_parts {
                  pron: "あっせんと"
                  lex_accent_type: [ 3, 4 ]
                }
              )pb"));
}

TEST(ParsePronWithLexicalAccentsTest, Invalid_UnderscoreWithoutAccents) {
  Token token;
  EXPECT_THAT(ParsePronWithLexicalAccents("のう_", token.mutable_pron_parts()),
              Not(IsOk()));
}

TEST(ParsePronWithLexicalAccentsTest, Invalid_NonNumberAfterUnderscore) {
  Token token;
  EXPECT_THAT(ParsePronWithLexicalAccents("のう_x", token.mutable_pron_parts()),
              Not(IsOk()));
}

TEST(ParsePronWithLexicalAccentsTest, Invalid_NonNumberAfterAccent) {
  Token token;
  EXPECT_THAT(
      ParsePronWithLexicalAccents("のう_1x", token.mutable_pron_parts()),
      Not(IsOk()));
  EXPECT_THAT(
      ParsePronWithLexicalAccents("のう_1,x", token.mutable_pron_parts()),
      Not(IsOk()));
}

TEST(ParsePronWithLexicalAccentsTest, Invalid_InlineAccent) {
  Token token;
  EXPECT_THAT(
      ParsePronWithLexicalAccents("^きょう!と", token.mutable_pron_parts()),
      Not(IsOk()));
}

TEST(ParsePronWithInlineAccentsTest, SinglePart_Flat) {
  Token token;
  ABSL_ASSERT_OK(
      ParsePronWithInlineAccents("はし", token.mutable_pron_parts()));
  EXPECT_THAT(token, EqualsProto(R"pb(pron_parts { pron: "はし" })pb"));
}

TEST(ParsePronWithInlineAccentsTest, SinglePart_FlatBegin) {
  Token token;
  ABSL_ASSERT_OK(
      ParsePronWithInlineAccents("^はし", token.mutable_pron_parts()));
  EXPECT_THAT(token, EqualsProto(R"pb(pron_parts {
                                        pron: "はし"
                                        accent { begin_group: true }
                                      })pb"));
}

TEST(ParsePronWithInlineAccentsTest, SinglePart_FirstMora) {
  Token token;
  ABSL_ASSERT_OK(
      ParsePronWithInlineAccents("^は!し", token.mutable_pron_parts()));
  EXPECT_THAT(token, EqualsProto(R"pb(pron_parts {
                                        pron: "はし"
                                        accent { begin_group: true type: 1 }
                                      })pb"));
}

TEST(ParsePronWithInlineAccentsTest, SinglePart_FirstMora_Spelling) {
  Token token;
  ABSL_ASSERT_OK(
      ParsePronWithInlineAccents("^は!し/橋", token.mutable_pron_parts()));
  EXPECT_THAT(token, EqualsProto(R"pb(pron_parts {
                                        pron: "はし"
                                        accent { begin_group: true type: 1 }
                                        spelling: "橋"
                                      })pb"));
}

TEST(ParsePronWithInlineAccentsTest, SinglePart_LastMora) {
  Token token;
  ABSL_ASSERT_OK(
      ParsePronWithInlineAccents("^はし!", token.mutable_pron_parts()));
  EXPECT_THAT(token, EqualsProto(R"pb(pron_parts {
                                        pron: "はし"
                                        accent { begin_group: true type: 2 }
                                      })pb"));
}

TEST(ParsePronWithInlineAccentsTest, SinglePart_ThreeMora) {
  Token token;
  ABSL_ASSERT_OK(
      ParsePronWithInlineAccents("^きょう!と", token.mutable_pron_parts()));
  EXPECT_THAT(token, EqualsProto(R"pb(pron_parts {
                                        pron: "きょうと"
                                        accent { begin_group: true type: 2 }
                                      })pb"));
}

TEST(ParsePronWithInlineAccentsTest, MultipleParts) {
  Token token;
  ABSL_ASSERT_OK(
      ParsePronWithInlineAccents("^きょう! と", token.mutable_pron_parts()));
  EXPECT_THAT(token, EqualsProto(R"pb(pron_parts {
                                        pron: "きょう"
                                        accent { begin_group: true type: 2 }
                                      }
                                      pron_parts { pron: "と" })pb"));
}

TEST(ParsePronWithInlineAccentsTest, MultiplePartsBeginGroupWithoutSpace) {
  Token token;
  ABSL_ASSERT_OK(ParsePronWithInlineAccents("^きょう!^と はし",
                                            token.mutable_pron_parts()));
  EXPECT_THAT(token, EqualsProto(R"pb(pron_parts {
                                        pron: "きょう"
                                        accent { begin_group: true type: 2 }
                                      }
                                      pron_parts {
                                        pron: "と"
                                        accent { begin_group: true }

                                      }
                                      pron_parts { pron: "はし" })pb"));
}

TEST(ParsePronWithInlineAccentsTest, Paralinguistic) {
  Token token;
  ABSL_ASSERT_OK(
      ParsePronWithInlineAccents("<laugh>", token.mutable_pron_parts()));
  EXPECT_THAT(token, EqualsProto(R"pb(pron_parts { pron: "<laugh>" })pb"));
}

TEST(ParsePronWithInlineAccentsTest, Invalid_HasLexicalAccent) {
  Token token;
  EXPECT_THAT(
      ParsePronWithInlineAccents("^は!し_1", token.mutable_pron_parts()),
      Not(IsOk()));
}

TEST(ParsePronWithInlineAccentsTest, Invalid_HasMultipleDownPitchPositions) {
  Token token;
  EXPECT_THAT(ParsePronWithInlineAccents("^は!し!", token.mutable_pron_parts()),
              Not(IsOk()));
}

TEST(ParsePronWithInlineAccentsTest, Invalid_EmptyPronPart) {
  for (const absl::string_view input : {"/", "/a", "/ 東京", "^/a"}) {
    Token token;
    EXPECT_THAT(ParsePronWithInlineAccents(input, token.mutable_pron_parts()),
                Not(IsOk()))
        << input;
  }
}

TEST(ParsePronWithInlineAccentsTest, MultiplePartsWithSpellingOnLaterPart) {
  Token token;
  ABSL_ASSERT_OK(
      ParsePronWithInlineAccents("^あ^い/胃", token.mutable_pron_parts()));
  EXPECT_THAT(token, EqualsProto(R"pb(
                pron_parts {
                  pron: "あ"
                  accent { begin_group: true }
                }
                pron_parts {
                  pron: "い"
                  accent { begin_group: true }
                  spelling: "胃"
                }
              )pb"));
}

TEST(ParsePronWithInlineAccentsTest, ManyMarkersDoNotOverflowStack) {
  {
    Token token;
    const std::string repeated_markers(10000, '^');
    EXPECT_THAT(ParsePronWithInlineAccents(repeated_markers,
                                           token.mutable_pron_parts()),
                Not(IsOk()));
  }
  {
    Token token;
    std::string many_parts;
    many_parts.reserve(5000 * 4);
    for (int i = 0; i < 5000; ++i) {
      many_parts.append("^あ");
    }
    ABSL_ASSERT_OK(
        ParsePronWithInlineAccents(many_parts, token.mutable_pron_parts()));
    EXPECT_EQ(token.pron_parts_size(), 5000);
  }
}

TEST(PopulateFlatAccentsInPronPartsTest, BasicTest) {
  Token token = ParseTextProtoOrDie(
      R"pb(pron_parts {
             pron: "きょう"
             accent { begin_group: true type: 2 }
           }
           pron_parts { pron: "と" }
           pron_parts { pron: "sil" }
      )pb");
  const Token expected = ParseTextProtoOrDie(
      R"pb(pron_parts {
             pron: "きょう"
             accent { begin_group: true type: 2 }
           }
           pron_parts {
             pron: "と"
             accent {}
           }
           pron_parts { pron: "sil" }
      )pb");
  PopulateFlatAccentsInPronParts(token.mutable_pron_parts());
  EXPECT_THAT(token, EqualsProto(expected));
}

TEST(ValidateSingleDownPitchPerAccentPhrase, BasicOk) {
  google::protobuf::RepeatedPtrField<Token::PronPart> parts;
  ABSL_ASSERT_OK(ParsePronWithInlineAccents("^は! は ^は!", &parts));
  ABSL_EXPECT_OK(ValidateSingleDownPitchPerAccentPhrase(parts));
}

TEST(ValidateSingleDownPitchPerAccentPhrase, BasicNotOk) {
  google::protobuf::RepeatedPtrField<Token::PronPart> parts;
  ABSL_ASSERT_OK(ParsePronWithInlineAccents("^は! は は!", &parts));
  EXPECT_THAT(ValidateSingleDownPitchPerAccentPhrase(parts), Not(IsOk()));
}

TEST(ValidateDownPitchMoras, BasicOk) {
  google::protobuf::RepeatedPtrField<Token::PronPart> parts;
  ABSL_ASSERT_OK(ParsePronWithInlineAccents("^あ!", &parts));
  ABSL_EXPECT_OK(ValidateDownPitchMoras(parts));
}

TEST(ValidateDownPitchMoras, BasicNotOk) {
  google::protobuf::RepeatedPtrField<Token::PronPart> parts;
  ABSL_ASSERT_OK(ParsePronWithInlineAccents("^あん!", &parts));
  EXPECT_THAT(ValidateDownPitchMoras(parts), Not(IsOk()));
}

}  // namespace
}  // namespace mecari
