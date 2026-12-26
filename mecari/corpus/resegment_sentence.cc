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

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "absl/algorithm/container.h"
#include "absl/log/check.h"
#include "absl/strings/match.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/str_join.h"
#include "absl/strings/string_view.h"
#include "google/protobuf/message.h"
#include "google/protobuf/repeated_ptr_field.h"
#include "mecari/corpus.pb.h"
#include "mecari/corpus_to_ltsv.h"
#include "mecari/detokenizer.h"
#include "mecari/japanese_util.h"
#include "mecari/special_prons.h"
#include "subako_nlp/unicode/utf8_decode.h"
#include "unicode/uchar.h"

namespace mecari {
namespace resegment_sentence_internal {
namespace {

bool IsRelaxableToken(const Token& token) {
  return token.token_type() != Token::LITERAL && !IsSilToken(token) &&
         !IsUnkToken(token);
}

void RelaxTokenToLiteral(Token& token) {
  token.set_token_type(Token::LITERAL);
  token.clear_pron_parts();
  token.add_pron_parts()->set_pron(kUnkPron);
  token.clear_semiotic_types();
}

int AsciiOrFullwidthDigitValue(char32_t cp) {
  if (cp >= U'0' && cp <= U'9') return static_cast<int>(cp - U'0');
  if (cp >= U'０' && cp <= U'９') return static_cast<int>(cp - U'０');
  return -1;
}

bool IsDashSeparator(char32_t cp) {
  switch (cp) {
    case U'-':
    case U'\u2212':  // MINUS SIGN −
    case U'\u2010':  // HYPHEN ‐
    case U'\u2011':  // NON-BREAKING HYPHEN ‑
    case U'\u2012':  // FIGURE DASH ‒
    case U'\u2013':  // EN DASH –
    case U'\u2014':  // EM DASH —
    case U'\u2015':  // HORIZONTAL BAR ―
    case U'\u30FC':  // KATAKANA-HIRAGANA PROLONGED SOUND MARK ー
    case U'\uFE63':  // SMALL HYPHEN-MINUS ﹣
    case U'\uFF0D':  // FULLWIDTH HYPHEN-MINUS －
      return true;
    default:
      return false;
  }
}

std::size_t NonWhitespaceByteLength(absl::string_view text) {
  std::size_t len = 0;
  while (!text.empty()) {
    std::size_t cp_len = 0;
    const char32_t cp = subako_nlp::DecodeUtf8(text, &cp_len);
    if (!u_isUWhiteSpace(cp)) len += cp_len;
    text.remove_prefix(cp_len);
  }
  return len;
}

}  // namespace

void ClearAccents(AnnotatedSentence* sentence) {
  for (auto& token : *sentence->mutable_tokens())
    for (auto& pron_part : *token.mutable_pron_parts())
      pron_part.clear_accent();
}

std::string SentenceForSummary(const AnnotatedSentence& sentence) {
  return absl::StrCat(
      Detokenize(sentence), ":",
      absl::StrJoin(sentence.tokens(), " ",
                    [&](std::string* out, const Token& token) {
                      CHECK_OK(ToString(token.pron_parts(), out,
                                        LTSV_OUTPUT_SKIP_LEXICAL_ACCENTS))
                          << "in sentence:\n"
                          << google::protobuf::Utf8Format(sentence);
                    }));
}

std::string MakeSummary(absl::string_view summary_prefix,
                        absl::string_view sentence_summary,
                        absl::string_view error_message) {
  std::string result;
  absl::StrAppend(&result, summary_prefix);
  if (!error_message.empty()) {
    absl::StrAppend(&result, "!", error_message, ":");
  } else if (!result.empty()) {
    result += ':';
  }
  absl::StrAppend(&result, sentence_summary);
  return result;
}

std::size_t RelaxNonKanaOrKanjiTokensForTenji(AnnotatedSentence& sentence) {
  std::size_t relaxed = 0;
  for (Token& token : *sentence.mutable_tokens()) {
    if (!IsRelaxableToken(token)) continue;
    if (japanese_util::ContainsNonKanaOrKanjiLetter(token.surface())) {
      RelaxTokenToLiteral(token);
      ++relaxed;
    }
  }
  return relaxed;
}

bool HasNonLiteralToken(const AnnotatedSentence& sentence) {
  return absl::c_any_of(sentence.tokens(), [](const Token& token) {
    return token.token_type() != Token::LITERAL;
  });
}

bool IsTenjiUnsupportedSemioticToken(const Token& token) {
  const absl::string_view surface = token.surface();
  bool has_currency_symbol = false;
  bool has_digit = false;
  bool has_colon = false;
  bool has_slash = false;
  bool has_digit_dot_digit = false;
  bool has_digit_dash_digit = false;
  std::uint16_t digit_mask = 0;

  bool prev_digit = false;
  bool prev_digit_dot = false;
  bool prev_digit_dash = false;
  absl::string_view remaining = surface;
  while (!remaining.empty()) {
    std::size_t cp_len = 0;
    const char32_t cp = subako_nlp::DecodeUtf8(remaining, &cp_len);
    remaining.remove_prefix(cp_len);

    if (u_charType(cp) == U_CURRENCY_SYMBOL) has_currency_symbol = true;
    if (cp == U':' || cp == U'：') has_colon = true;
    if (cp == U'/' || cp == U'／' || cp == U'\u2044') has_slash = true;

    const int digit = AsciiOrFullwidthDigitValue(cp);
    if (digit >= 0) {
      has_digit = true;
      digit_mask |= static_cast<std::uint16_t>(1u << digit);
      if (prev_digit_dot) has_digit_dot_digit = true;
      if (prev_digit_dash) has_digit_dash_digit = true;
      prev_digit = true;
      prev_digit_dot = false;
      prev_digit_dash = false;
    } else if (cp == U'.' || cp == U'．') {
      prev_digit_dot = prev_digit;
      prev_digit = false;
      prev_digit_dash = false;
    } else if (IsDashSeparator(cp)) {
      prev_digit_dash = prev_digit;
      prev_digit = false;
      prev_digit_dot = false;
    } else {
      prev_digit = false;
      prev_digit_dot = false;
      prev_digit_dash = false;
    }
  }

  if (has_currency_symbol) return true;
  if (!has_digit) return false;
  if (has_colon || has_slash) return true;

  std::string pron;
  for (const auto& part : token.pron_parts()) {
    absl::StrAppend(&pron, part.pron());
  }

  if (has_digit_dot_digit && !absl::StrContains(pron, "てん") &&
      !absl::StrContains(pron, "こんま")) {
    return true;
  }
  if (has_digit_dash_digit) return true;

  const auto has_digit_val = [digit_mask](int d) {
    return (digit_mask & static_cast<std::uint16_t>(1u << d)) != 0;
  };

  // Single-digit English readings, paired with the corresponding digit and
  // guarded against Japanese words/counters sharing the same kana substring
  // (e.g. 2通{につー}, 1椀{ひと わん}, 97インチ{きゅーじゅーなないんち}).
  if (has_digit_val(1) && absl::StrContains(pron, "わん") &&
      !absl::StrContains(surface, "椀") && !absl::StrContains(surface, "碗") &&
      !absl::StrContains(surface, "湾") && !absl::StrContains(surface, "腕") &&
      !absl::StrContains(surface, "ワン")) {
    return true;
  }
  if (has_digit_val(2) &&
      (absl::StrContains(pron, "つー") || absl::StrContains(pron, "とぅー")) &&
      !absl::StrContains(surface, "通") &&
      !absl::StrContains(surface, "ツー")) {
    return true;
  }
  if (has_digit_val(3) && absl::StrContains(pron, "すりー") &&
      !absl::StrContains(surface, "スリー")) {
    return true;
  }
  if (has_digit_val(4) && absl::StrContains(pron, "ふぉー") &&
      !absl::StrContains(surface, "フォー")) {
    return true;
  }
  if (has_digit_val(5) && absl::StrContains(pron, "ふぁいぶ") &&
      !absl::StrContains(surface, "ファイブ")) {
    return true;
  }
  if (has_digit_val(6) && absl::StrContains(pron, "しっくす") &&
      !absl::StrContains(surface, "シックス")) {
    return true;
  }
  if (has_digit_val(7) && absl::StrContains(pron, "せぶん") &&
      !absl::StrContains(surface, "セブン")) {
    return true;
  }
  if (has_digit_val(8) &&
      (absl::StrContains(pron, "えーと") ||
       absl::StrContains(pron, "えいと")) &&
      !absl::StrContains(surface, "エイト")) {
    return true;
  }
  if (has_digit_val(9) && absl::StrContains(pron, "ないん") &&
      !absl::StrContains(surface, "ナイン") &&
      !absl::StrContains(surface, "インチ")) {
    return true;
  }

  struct EnglishPronGuard {
    absl::string_view pron;
    absl::string_view surface_guard;
    absl::string_view alt_surface_guard = "";
  };
  static constexpr EnglishPronGuard kEnglishPronGuards[] = {
      {"いれぶん", "イレブン"},
      {"とぅえるぶ", "トゥエルブ"},
      {"とぅえんてぃ", "トゥエンティ"},
      {"さーてぃ", "サーティ"},
      {"ふぉーてぃ", "フォーティ"},
      {"ふぃふてぃ", "フィフティ"},
      {"しっくすてぃ", "シックスティ"},
      {"せぶんてぃ", "セブンティ"},
      {"えーてぃ", "エーティ", "エイティ"},
      {"えいてぃ", "エイティ", "エーティ"},
      {"ないんてぃ", "ナインティ"},
      {"はんどれっど", "ハンドレッド"},
      {"さうざんど", "サウザンド"},
      {"みりおん", "ミリオン"},
      {"びりおん", "ビリオン"},
      {"だぶる", "ダブル"},
      {"とりぷる", "トリプル"},
      {"なんばー", "ナンバー"},
      {"ぽいんと", "ポイント"},
  };
  for (const auto& entry : kEnglishPronGuards) {
    if (absl::StrContains(pron, entry.pron) &&
        !absl::StrContains(surface, entry.surface_guard) &&
        (entry.alt_surface_guard.empty() ||
         !absl::StrContains(surface, entry.alt_surface_guard))) {
      return true;
    }
  }
  if ((surface == "0" || surface == "０") && pron == "おー") return true;
  if ((absl::StrContains(surface, "10") ||
       absl::StrContains(surface, "１０")) &&
      absl::StrContains(pron, "てん") && !absl::StrContains(surface, ".") &&
      !absl::StrContains(surface, "．") && !absl::StrContains(surface, "・") &&
      !absl::StrContains(surface, "点") && !absl::StrContains(surface, "店") &&
      !absl::StrContains(surface, "天") && !absl::StrContains(surface, "展")) {
    return true;
  }

  return false;
}

std::size_t RelaxFailedTenjiSemioticTokens(
    const AnnotatedSentence& full_sentence, bool analyze_failed,
    AnnotatedSentence& sentence) {
  std::vector<std::pair<std::size_t, std::size_t>> failed_ranges;
  if (!analyze_failed) {
    std::size_t offset = 0;
    for (const Token& token : full_sentence.tokens()) {
      const std::size_t len = NonWhitespaceByteLength(token.surface());
      const std::size_t begin = offset;
      const std::size_t end = offset + len;
      offset = end;
      const bool is_any_sil =
          token.pron_parts_size() == 1 && token.pron_parts(0).pron() == kAnySil;
      if (token.token_type() == Token::COMPOUND && !is_any_sil) {
        failed_ranges.emplace_back(begin, end);
      }
    }
    if (failed_ranges.empty()) return 0;
  }

  std::size_t relaxed = 0;
  std::size_t offset = 0;
  std::size_t range_idx = 0;
  for (Token& token : *sentence.mutable_tokens()) {
    const std::size_t len = NonWhitespaceByteLength(token.surface());
    const std::size_t begin = offset;
    const std::size_t end = offset + len;
    offset = end;

    if (!IsRelaxableToken(token)) continue;

    bool overlaps_failure = analyze_failed;
    if (!overlaps_failure) {
      while (range_idx < failed_ranges.size() &&
             failed_ranges[range_idx].second <= begin) {
        ++range_idx;
      }
      if (range_idx < failed_ranges.size() &&
          failed_ranges[range_idx].first < end &&
          begin < failed_ranges[range_idx].second) {
        overlaps_failure = true;
      }
    }

    if (overlaps_failure && IsTenjiUnsupportedSemioticToken(token)) {
      RelaxTokenToLiteral(token);
      ++relaxed;
    }
  }
  return relaxed;
}

}  // namespace resegment_sentence_internal

void PopulateSentenceForResegmentation(const AnnotatedSentence& input,
                                       AnnotatedSentence* output) {
  const auto has_only_empty_or_wildcard_prons = [](const Token& token) {
    return absl::c_all_of(token.pron_parts(), [](const Token::PronPart& part) {
      return part.pron() == kEmptyPron || part.pron() == kUnkPron;
    });
  };

  output->Clear();
  Token* cur_token = nullptr;
  bool pending_space = false;
  bool dropped_before_first = false;
  for (const auto& token : input.tokens()) {
    if (token.surface().empty() && has_only_empty_or_wildcard_prons(token)) {
      if (cur_token == nullptr) {
        dropped_before_first = true;
      } else {
        pending_space |= token.has_preceding_space();
      }
      continue;
    }

    const bool has_space =
        token.has_preceding_space() || (cur_token != nullptr && pending_space);
    pending_space = false;

    // Start a new token for the first token or around sil & unk tokens.
    if (cur_token == nullptr || IsSilToken(*cur_token) ||
        IsUnkToken(*cur_token) || IsSilToken(token) || IsUnkToken(token) ||
        !cur_token->semiotic_types().empty() ||
        !token.semiotic_types().empty()) {
      const bool is_first = (cur_token == nullptr);
      cur_token = output->add_tokens();
      *cur_token = token;
      cur_token->set_has_preceding_space(
          is_first && dropped_before_first ? false : has_space);
      if (IsSilToken(token) && token.pron_parts(0).pron() != kAnySil) {
        // Exact sil, e.g. sil-s, does not need to be a COMPOUND.
        cur_token->set_token_type(Token::TOKEN);
      } else if (IsUnkToken(*cur_token) ||
                 token.token_type() == Token::LITERAL) {
        cur_token->set_token_type(Token::LITERAL);
      } else if (cur_token->semiotic_types().empty()) {
        cur_token->set_token_type(Token::COMPOUND);
      }
    } else {
      if (has_space) {
        if (cur_token->surface().empty()) {
          cur_token->set_has_preceding_space(true);
        } else if (!token.surface().empty()) {
          *cur_token->mutable_surface() += ' ';
        } else {
          pending_space = true;
        }
      }
      cur_token->mutable_surface()->append(token.surface());
      absl::c_copy(token.pron_parts(),
                   google::protobuf::RepeatedFieldBackInserter(
                       cur_token->mutable_pron_parts()));
    }
  }

  // Drop any remaining empty-surface tokens that carry no spoken pronunciation
  // (empty, wildcard, or sil), carrying preceding space forward to non-initial
  // tokens. Never silently discard empty-surface tokens with a real spoken
  // pronunciation.
  dropped_before_first = false;
  bool carry_space = false;
  int write_idx = 0;
  for (int i = 0; i < output->tokens_size(); ++i) {
    Token& token = *output->mutable_tokens(i);
    if (token.surface().empty() &&
        (has_only_empty_or_wildcard_prons(token) || IsSilToken(token))) {
      if (write_idx == 0) {
        dropped_before_first = true;
      } else {
        carry_space |= token.has_preceding_space();
      }
      continue;
    }
    if (write_idx == 0) {
      if (dropped_before_first) token.clear_has_preceding_space();
    } else if (carry_space) {
      token.set_has_preceding_space(true);
    }
    carry_space = false;
    if (write_idx != i) {
      *output->mutable_tokens(write_idx) = std::move(token);
    }
    ++write_idx;
  }
  while (output->tokens_size() > write_idx) {
    output->mutable_tokens()->RemoveLast();
  }
}

}  // namespace mecari
