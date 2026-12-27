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

#include <cstdio>
#include <iterator>
#include <string>

#include "absl/algorithm/container.h"
#include "absl/status/status.h"
#include "absl/status/status_builder.h"
#include "absl/status/status_macros.h"
#include "absl/strings/ascii.h"
#include "absl/strings/escaping.h"
#include "absl/strings/match.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/str_join.h"
#include "absl/strings/str_split.h"
#include "absl/strings/string_view.h"
#include "absl/types/source_location.h"
#include "absl/types/span.h"
#include "google/protobuf/repeated_field.h"
#include "google/protobuf/repeated_ptr_field.h"
#include "mecari/corpus.pb.h"
#include "mecari/corpus_to_ltsv.h"
#include "mecari/japanese_moras.h"
#include "mecari/japanese_pron_and_lex_accent.h"

namespace mecari {

namespace {

int ConsumeAccentNumber(absl::string_view* str) {
  int result = 0;
  while (!str->empty() && absl::ascii_isdigit((*str)[0])) {
    result = result * 10 + ((*str)[0] - '0');
    str->remove_prefix(1);
  }
  return result;
}

template <typename OutputIterator>
absl::Status ParseLexicalAccentTypes(absl::string_view& str,
                                     OutputIterator out) {
  str.remove_prefix(1);
  while (true) {
    if (str.empty() || !absl::ascii_isdigit(str[0]))
      return absl::InvalidArgumentError(
          "Expected comma-separated lexical accent types after _");
    *out++ = ConsumeAccentNumber(&str);
    if (str.empty() || str[0] == '/') break;
    if (str[0] != ',')
      return absl::StatusBuilder(absl::StatusCode::kInvalidArgument)
             << "Invalid lexical accent format: expected a [,], got ["
             << absl::Utf8SafeCHexEscape(str) << "]";
    str.remove_prefix(1);
  }
  return absl::OkStatus();
}

std::size_t FindNextPronStartMarker(absl::string_view str) {
  bool prev_ascii_letter = false;
  for (std::size_t i = 0; i < str.size(); ++i) {
    const char c = str[i];
    // The ASCII letter check is to avoid parsing paralinguistic end
    // tags (e.g. > in <laugh>) as pitch accent markers.
    if ((c == '^') || (c == '>' && !prev_ascii_letter)) return i;
    prev_ascii_letter = absl::ascii_isalpha(c);
  }
  return absl::string_view::npos;
}

absl::Status ParsePronPartWithInlineAccent(
    absl::string_view remaining,
    google::protobuf::RepeatedPtrField<Token::PronPart>* pron_parts) {
  while (!remaining.empty()) {
    auto& out_part = *pron_parts->Add();
    if (remaining[0] == '^') {
      out_part.mutable_accent()->set_begin_group(true);
      remaining.remove_prefix(1);
    } else if (remaining[0] == '>') {
      out_part.mutable_accent()->set_begin_group(false);
      remaining.remove_prefix(1);
    }

    size_t spelling_separator = remaining.find('/');
    absl::string_view pron_part_str = remaining;

    // If there is another ^ or > before any spelling separator, split there.
    const std::size_t next_marker = FindNextPronStartMarker(remaining);
    if (next_marker != absl::string_view::npos &&
        next_marker < spelling_separator) {
      pron_part_str = remaining.substr(0, next_marker);
      remaining.remove_prefix(next_marker);
      spelling_separator = absl::string_view::npos;
    } else {
      remaining = {};
    }

    if (spelling_separator != absl::string_view::npos) {
      out_part.set_spelling(pron_part_str.substr(spelling_separator + 1));
      pron_part_str.remove_suffix(pron_part_str.size() - spelling_separator);
    }

    const std::size_t inline_down_pitch_pos = pron_part_str.find('!');
    if (inline_down_pitch_pos != absl::string_view::npos) {
      if (inline_down_pitch_pos == 0)
        return absl::StatusBuilder(absl::StatusCode::kInvalidArgument)
               << "Down-pitch indicator [!] without preceding pron: ["
               << pron_part_str << "]";
      if (pron_part_str.find('!', inline_down_pitch_pos + 1) !=
          absl::string_view::npos)
        return absl::StatusBuilder(absl::StatusCode::kInvalidArgument)
               << "Multiple ! in the same part: [" << pron_part_str << "]";
      out_part.mutable_accent()->set_type(
          LengthInMora(pron_part_str.substr(0, inline_down_pitch_pos)));
      absl::StrAppend(out_part.mutable_pron(),
                      pron_part_str.substr(0, inline_down_pitch_pos),
                      pron_part_str.substr(
                          inline_down_pitch_pos + 1,
                          pron_part_str.size() - inline_down_pitch_pos - 1));
    } else {
      out_part.set_pron(pron_part_str);
    }

    if (out_part.pron().empty()) {
      return absl::StatusBuilder(absl::StatusCode::kInvalidArgument)
             << (out_part.has_accent()
                     ? "Accent annotation on an empty pron part"
                     : "Empty pron part");
    }
  }
  return absl::OkStatus();
}

}  // namespace

absl::Status ParsePronPartWithLexicalAccents(absl::string_view pron_part_str,
                                             PronAndLexAccents* out_part) {
  const size_t pron_end = pron_part_str.find_first_of("_/");
  if (pron_end == 0) {
    return absl::InvalidArgumentError(
        "Unexpected _ or / at the start of the pron part");
  }
  out_part->pron = pron_part_str.substr(0, pron_end);
  if (pron_end == std::string::npos) return absl::OkStatus();
  absl::string_view remaining = pron_part_str.substr(pron_end);
  if (!remaining.empty() && remaining[0] == '_') {
    ABSL_RETURN_IF_ERROR(ParseLexicalAccentTypes(
        remaining, std::back_inserter(out_part->accents)));
  }
  if (!remaining.empty() && remaining[0] == '/') {
    remaining.remove_prefix(1);
    out_part->spelling = remaining;
  }
  return absl::OkStatus();
}

absl::Status ParsePronWithLexicalAccents(
    absl::string_view input,
    google::protobuf::RepeatedPtrField<Token::PronPart>* pron_parts) {
  if (input.empty()) return absl::OkStatus();
  if (absl::StrContains(input, '!'))
    return absl::InvalidArgumentError("Unexpected ! in lexicon pron");
  if (absl::StrContains(input, '^'))
    return absl::InvalidArgumentError("Unexpected ^ in lexicon pron");

  pron_parts->Reserve(pron_parts->size() + absl::c_count(input, ' ') + 1);
  for (absl::string_view pron_part_str :
       absl::StrSplit(input, ' ', absl::SkipEmpty())) {
    auto& out_part = *pron_parts->Add();
    const std::size_t pron_end = pron_part_str.find_first_of("_/");
    if (pron_end == 0) {
      return absl::InvalidArgumentError(
          "Unexpected _ or / at the start of the pron part");
    }
    out_part.set_pron(pron_part_str.substr(0, pron_end));
    if (pron_end == std::string::npos) continue;
    absl::string_view remaining = pron_part_str.substr(pron_end);
    if (!remaining.empty() && remaining[0] == '_') {
      ABSL_RETURN_IF_ERROR(ParseLexicalAccentTypes(
          remaining, google::protobuf::RepeatedFieldBackInserter(
                         out_part.mutable_lex_accent_type())));
    }
    if (!remaining.empty() && remaining[0] == '/') {
      remaining.remove_prefix(1);
      out_part.set_spelling(remaining);
    }
  }
  return absl::OkStatus();
}

absl::Status ParsePronWithInlineAccents(
    absl::string_view input,
    google::protobuf::RepeatedPtrField<Token::PronPart>* pron_parts) {
  if (input.empty()) return absl::OkStatus();
  if (absl::c_any_of(input, absl::ascii_isdigit))
    return absl::InvalidArgumentError("Unexpected digit in pron with accents");
  if (absl::StrContains(input, '_'))
    return absl::InvalidArgumentError("Unexpected _ in pron with accents");

  pron_parts->Reserve(pron_parts->size() + absl::c_count(input, ' ') + 1);
  for (absl::string_view pron_part_str :
       absl::StrSplit(input, ' ', absl::SkipEmpty())) {
    ABSL_RETURN_IF_ERROR(
        ParsePronPartWithInlineAccent(pron_part_str, pron_parts));
  }
  return absl::OkStatus();
}

absl::Status ValidateSingleDownPitchPerAccentPhrase(
    const google::protobuf::RepeatedPtrField<Token::PronPart>& pron_parts) {
  constexpr std::size_t kNone = static_cast<std::size_t>(-1);
  std::size_t prev_boundary = kNone;
  std::size_t prev_down_pitch = kNone;
  for (std::size_t i = 0; i < pron_parts.size(); ++i) {
    const auto& part = pron_parts[i];
    if (!part.has_accent()) continue;
    if (part.accent().begin_group()) {
      prev_boundary = i;
      prev_down_pitch = kNone;
    }
    if (part.accent().type() != 0) {
      if (prev_down_pitch != kNone) {
        return absl::InvalidArgumentError(absl::StrCat(
            "Multiple down-pitch in ",
            absl::StrJoin(
                absl::MakeSpan(pron_parts)
                    .subspan(prev_boundary, i - prev_boundary + 1),
                " ", [](std::string* out, const Token::PronPart* const part) {
                  if (!ToString(*part, out, kMCorpusSentenceFlags).ok())
                    out->append(part->pron());
                })));
      }
      prev_down_pitch = part.accent().type();
    }
  }
  return absl::OkStatus();
}

absl::Status ValidateDownPitchMoras(
    const google::protobuf::RepeatedPtrField<Token::PronPart>& pron_parts) {
  for (const auto& part : pron_parts) {
    if (!part.has_accent() || part.accent().type() == 0) continue;
    const auto moras = SplitIntoMoras(part.pron());
    const absl::string_view down_pitch_mora = moras[part.accent().type() - 1];
    if (down_pitch_mora == "ん" || down_pitch_mora == "ー" ||
        down_pitch_mora == "っ") {
      std::string part_str;
      if (!ToString(part, &part_str, kMCorpusSentenceFlags).ok())
        part_str.append(part.pron());
      return absl::InvalidArgumentError(absl::StrCat(
          "Invalid down-pitch on ", down_pitch_mora, " in ", part_str));
    }
  }
  return absl::OkStatus();
}

absl::Status ValidateLexicalAccentBounds(const PronAndLexAccents& part) {
  if (part.accents.empty()) return absl::OkStatus();
  const auto num_moras = LengthInMora(part.pron);
  for (const auto accent : part.accents) {
    if (accent > num_moras)
      return absl::InvalidArgumentError("Lexical accent out-of-bounds");
  }
  return absl::OkStatus();
}

}  // namespace mecari
