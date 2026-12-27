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

#include "mecari/web_demo/mecari_web_demo_core.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/escaping.h"
#include "absl/strings/match.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "absl/strings/strip.h"
#include "absl/types/span.h"
#include "flatbuffers/base.h"
#include "flatbuffers/buffer.h"
#include "flatbuffers/flatbuffer_builder.h"
#include "flatbuffers/verifier.h"
#include "lzma.h"
#include "mecari/analyzer_diagnostics.h"
#include "mecari/corpus.pb.h"
#include "mecari/detokenizer.h"
#include "mecari/input_normalization.h"
#include "mecari/japanese_analyzer_linear_pron_only_resources.h"
#include "mecari/japanese_analyzer_linear_resources.h"
#include "mecari/japanese_feature_extractor.lite.fbs.h"
#include "mecari/japanese_lattice_mecari.h"
#include "mecari/japanese_lattice_populator.lite.fbs.h"
#include "mecari/japanese_mcorpus_format.h"
#include "mecari/japanese_model_linear.lite.fbs.h"
#include "mecari/japanese_model_linear_pron_only.lite.fbs.h"
#include "mecari/japanese_moras.h"
#include "mecari/japanese_node_mecari.h"
#include "mecari/japanese_nodes_to_sentence.h"
#include "mecari/japanese_util.h"
#include "mecari/lattice_viz.h"
#include "mecari/output_annotation/non_trivial_spans.h"
#include "mecari/pitch_accent/accent_trellis_viz.h"
#include "mecari/pitch_accent/japanese_accent_feature_extractor.lite.fbs.h"
#include "mecari/pitch_accent/japanese_accent_label.h"
#include "mecari/pron_converter/pron_aligner_data.h"
#include "mecari/pron_type.h"
#include "mecari/special_prons.h"
#include "mecari/util.h"
#include "subako_nlp/unicode/icu_edits.h"
#include "subako_nlp/unicode/utf8_decode.h"
#include "unicode/edits.h"
#include "unicode/uchar.h"
#include "unicode/uscript.h"
#include "unicode/utypes.h"

namespace mecari::web_demo {
namespace {

constexpr absl::string_view kXzMagicHeader(
    "\xFD"
    "7zXZ\x00",
    6);
constexpr size_t kMinBufferGrowthBytes = 64 * 1024;
constexpr size_t kMaxLinearGrowthStepBytes = 4 * 1024 * 1024;

size_t AlignOffset16(const uint8_t* raw) {
  const uintptr_t addr = reinterpret_cast<uintptr_t>(raw);
  return (AlignedByteBuffer::kAlignment -
          (addr % AlignedByteBuffer::kAlignment)) %
         AlignedByteBuffer::kAlignment;
}

struct ByteSpan {
  size_t begin = 0;
  size_t end = 0;
};

// Maps a normalized byte span `[norm_begin, norm_end)` back to `[orig_begin,
// orig_end)` in `raw_input` via `edits`.
//
// Right endpoints `norm_end > norm_begin` are resolved via
// `findDestinationIndex` on `norm_end - 1` rather than
// `sourceIndexFromDestinationIndex(norm_end)` so zero-length deletion edits
// (`newLength() == 0`) immediately following `norm_end` (such as stripped
// trailing spaces) are not absorbed into the span.
absl::StatusOr<ByteSpan> MapNormalizedSpanToOriginalSpan(
    const icu::Edits& edits, size_t norm_begin, size_t norm_end) {
  if (!edits.hasChanges()) {
    return ByteSpan{.begin = norm_begin, .end = norm_end};
  }
  if (norm_begin >= norm_end) {
    icu::Edits::Iterator it = edits.getFineIterator();
    UErrorCode err = U_ZERO_ERROR;
    const int32_t src = it.sourceIndexFromDestinationIndex(
        static_cast<int32_t>(norm_begin), err);
    if (U_FAILURE(err)) {
      return absl::InternalError(
          absl::StrCat("icu::Edits lookup failed: ", u_errorName(err)));
    }
    const size_t pos = static_cast<size_t>(src);
    return ByteSpan{.begin = pos, .end = pos};
  }

  icu::Edits::Iterator it = edits.getFineIterator();
  UErrorCode err = U_ZERO_ERROR;
  if (!it.findDestinationIndex(static_cast<int32_t>(norm_begin), err) ||
      U_FAILURE(err)) {
    return absl::InternalError(absl::StrCat(
        "findDestinationIndex(norm_begin) failed: ", u_errorName(err)));
  }
  const size_t orig_begin =
      it.hasChange()
          ? static_cast<size_t>(it.sourceIndex())
          : static_cast<size_t>(it.sourceIndex()) +
                (norm_begin - static_cast<size_t>(it.destinationIndex()));

  const size_t last_norm = norm_end - 1;
  if (!it.findDestinationIndex(static_cast<int32_t>(last_norm), err) ||
      U_FAILURE(err)) {
    return absl::InternalError(absl::StrCat(
        "findDestinationIndex(norm_end - 1) failed: ", u_errorName(err)));
  }
  const size_t orig_end =
      it.hasChange()
          ? static_cast<size_t>(it.sourceIndex() + it.oldLength())
          : static_cast<size_t>(it.sourceIndex()) +
                (norm_end - static_cast<size_t>(it.destinationIndex()));

  return ByteSpan{.begin = orig_begin, .end = orig_end};
}

template <bool kIncludePredictedAccents, typename NodeT>
void AppendSubnodePronParts(const NodeT& node,
                            std::vector<WebDemoPronPart>& out_parts) {
  const bool node_is_foreign_script =
      !node.has_semiotic_type() &&
      MecariWebDemoEngine::IsForeignScript(node.surface());
  out_parts.reserve(out_parts.size() + node.subnodes.size());
  for (const auto& subnode : node.subnodes) {
    WebDemoPronPart part;
    part.pronunciation = std::string(subnode.pron());
    part.is_foreign_script = node_is_foreign_script;
    if constexpr (kIncludePredictedAccents) {
      const std::optional<JapaneseAccentLabel> accent = subnode.accent();
      if (accent.has_value()) {
        part.has_accent = true;
        part.phrase_start = accent->phrase_start;
        part.accent_type = accent->type;
      }
    }
    out_parts.push_back(std::move(part));
  }
}

template <typename NodeT, bool kIncludePredictedAccents, typename LatticeT>
absl::StatusOr<WebDemoExtractedTokens> ExtractTokens(
    absl::string_view raw_input, absl::string_view normalized_text,
    const icu::Edits& normalization_edits, const LatticeT& lattice,
    absl::Span<const NodeT* const> nodes) {
  WebDemoExtractedTokens extracted;
  extracted.tokens.reserve(nodes.size());
  const absl::string_view lattice_str = lattice.text().str();
  size_t prev_orig_end = 0;

  for (const NodeT* node : nodes) {
    // An inserted constraint node can include a newline in its surface.
    // Keep it in leading_whitespace, outside the ruby alignment span.
    const absl::string_view surface =
        mecari_util::StripLeadingWhitespace(node->surface());
    const size_t norm_begin =
        static_cast<size_t>(surface.data() - lattice_str.data());
    const size_t norm_end = norm_begin + surface.size();
    if (norm_begin == norm_end && node->subnodes.empty()) {
      continue;
    }
    ABSL_ASSIGN_OR_RETURN(ByteSpan orig_span,
                          MapNormalizedSpanToOriginalSpan(
                              normalization_edits, norm_begin, norm_end));
    orig_span.begin = std::min(orig_span.begin, raw_input.size());
    orig_span.end =
        std::clamp(orig_span.end, orig_span.begin, raw_input.size());

    if (!extracted.tokens.empty() &&
        (orig_span.begin < prev_orig_end || orig_span.begin == orig_span.end)) {
      // Consecutive lattice nodes fall inside the same indivisible icu::Edits
      // change edit (e.g., "㈱" -> "株式会社" or "½" -> "1/2"): merge onto the
      // full original edit slice with combined pronunciation parts.
      WebDemoToken& prev = extracted.tokens.back();
      prev_orig_end = std::max(prev_orig_end, orig_span.end);
      prev.orig_byte_end = prev_orig_end;
      prev.surface = std::string(raw_input.substr(
          prev.orig_byte_begin, prev_orig_end - prev.orig_byte_begin));
      prev.norm_byte_end = norm_end;
      prev.normalized_surface = std::string(normalized_text.substr(
          prev.norm_byte_begin, norm_end - prev.norm_byte_begin));
      prev.is_semiotic = prev.is_semiotic || node->has_semiotic_type();
      AppendSubnodePronParts<kIncludePredictedAccents>(*node, prev.pron_parts);
      continue;
    }

    const size_t token_orig_begin = std::max(prev_orig_end, orig_span.begin);
    const size_t token_orig_end = std::max(token_orig_begin, orig_span.end);

    WebDemoToken token;
    token.leading_whitespace = std::string(
        raw_input.substr(prev_orig_end, token_orig_begin - prev_orig_end));
    token.surface = std::string(
        raw_input.substr(token_orig_begin, token_orig_end - token_orig_begin));
    token.normalized_surface =
        std::string(normalized_text.substr(norm_begin, norm_end - norm_begin));
    token.orig_byte_begin = token_orig_begin;
    token.orig_byte_end = token_orig_end;
    token.norm_byte_begin = norm_begin;
    token.norm_byte_end = norm_end;
    token.is_semiotic = node->has_semiotic_type();
    AppendSubnodePronParts<kIncludePredictedAccents>(*node, token.pron_parts);

    prev_orig_end = token_orig_end;
    extracted.tokens.push_back(std::move(token));
  }

  extracted.trailing_whitespace = std::string(raw_input.substr(prev_orig_end));
  return extracted;
}

KanaToPronunciationComparisonConfig ToComparisonConfig(
    const WebDemoPronCompareOptions& options) {
  switch (options.mode) {
    case WebDemoPronCompareMode::kStrict:
      return ExactKanaToPronunciationComparison{};
    case WebDemoPronCompareMode::kFuzzy:
      return FuzzyKanaToPronunciationComparison{};
    case WebDemoPronCompareMode::kCustom:
      return CustomKanaToPronunciationComparison{
          .vowel_eq_choonpu = options.vowel_eq_choonpu,
          .ha_eq_wa = options.ha_eq_wa,
          .he_eq_e = options.he_eq_e,
          .wo_eq_o = options.wo_eq_o,
      };
  }
  return ExactKanaToPronunciationComparison{};
}

std::vector<AlignedPronunciationSpan> AlignNormalizedSpans(
    absl::string_view surface, absl::string_view pronunciation,
    const WebDemoPronCompareOptions& options,
    const japanese_pron_aligner::PronAlignerData& pron_aligner_data) {
  return AlignPronunciationAndDetectTrivialSpans(
      surface, pronunciation,
      AlignPronunciationAndOmitTrivialSpansConfig{
          .pron_comparison_config = ToComparisonConfig(options),
          .merge_trivial_spans = options.merge_trivial_spans,
          .merge_trivial_katakana_with_hiragana = false,
          .merge_non_trivial_spans = false,
      },
      pron_aligner_data);
}

bool ShouldMergeAdjacentNonTrivialSpans(
    const WebDemoAlignedSpan& lhs, bool rhs_is_trivial,
    bool rhs_is_foreign_script, const WebDemoPronCompareOptions& options) {
  if (lhs.is_trivial || rhs_is_trivial) {
    return false;
  }
  if (lhs.is_foreign_script != rhs_is_foreign_script) {
    return false;
  }
  return options.fine_grained ? lhs.is_foreign_script : true;
}

flatbuffers::Verifier MakeModelVerifier(const AlignedByteBuffer& buf) {
  flatbuffers::Verifier::Options opts;
  opts.max_tables = 10'000'000;
  return flatbuffers::Verifier(buf.data(), buf.size(), opts);
}

absl::Status ValidateLatticePopulatorData(
    const JapaneseLatticePopulatorData* populator) {
  if (populator == nullptr || populator->dictionary_nested_root() == nullptr ||
      populator->suffix_word_verbalizer_nested_root() == nullptr) {
    return absl::InvalidArgumentError(
        "Model FlatBuffer is missing required lattice populator tables.");
  }
  return absl::OkStatus();
}

absl::Status ValidateNodeScorerData(
    const JapaneseFeatureExtractorData* node_scorer) {
  if (node_scorer == nullptr || node_scorer->config() == nullptr ||
      node_scorer->indexer() == nullptr) {
    return absl::InvalidArgumentError(
        "Model FlatBuffer is missing required node scorer tables.");
  }
  return absl::OkStatus();
}

absl::Status ValidateAccentScorerData(
    const JapaneseAccentFeatureExtractorData* accent_scorer) {
  if (accent_scorer == nullptr || accent_scorer->config() == nullptr ||
      accent_scorer->indexer() == nullptr) {
    return absl::InvalidArgumentError(
        "Model FlatBuffer is missing required accent scorer tables.");
  }
  return absl::OkStatus();
}

// Map token boundaries through the same whole-sentence edits used for ruby.
// Normalizing tokens separately would trim spaces between annotated words.
absl::StatusOr<AnnotatedSentence> MapMcorpusConstraints(
    const AnnotatedSentence& source, absl::string_view lattice_input,
    const icu::Edits& edits) {
  AnnotatedSentence result;
  auto it = edits.getFineIterator();
  size_t source_end = 0;
  size_t previous_end = 0;
  for (const Token& token : source.tokens()) {
    source_end += token.surface().size();
    if (token.token_type() == Token::LITERAL &&
        mecari_util::StripWhitespace(token.surface()).empty()) {
      continue;
    }
    ABSL_ASSIGN_OR_RETURN(const int mapped_end,
                          subako_nlp::MapForward(it, source_end));
    // Leave separators for the following token. A trailing separator has
    // already been excluded from lattice_input but is still in source_text.
    const size_t end = std::min<size_t>(mapped_end, lattice_input.size());
    absl::string_view surface = mecari_util::StripTrailingWhitespace(
        lattice_input.substr(previous_end, end - previous_end));
    if (surface.empty()) {
      if (token.token_type() == Token::LITERAL) continue;
      return absl::InvalidArgumentError(
          "An mcorpus constraint needs text. Annotate a word or punctuation "
          "instead of an empty or whitespace-only span.");
    }
    for (const Token::PronPart& part : token.pron_parts()) {
      if (part.pron().empty()) {
        return absl::InvalidArgumentError(
            "An mcorpus pronunciation part must be non-empty.");
      }
      if (part.pron().size() > std::numeric_limits<uint16_t>::max()) {
        return absl::InvalidArgumentError(
            "An mcorpus pronunciation part exceeds the maximum supported "
            "length.");
      }
      if (part.has_accent() &&
          !IsValidEncodedAccentLabel(part.accent().begin_group(),
                                     part.accent().type())) {
        return absl::InvalidArgumentError(
            "An mcorpus pitch-accent position exceeds the maximum supported "
            "value.");
      }
    }
    const bool has_preceding_space =
        previous_end != 0 && surface.front() == ' ';
    previous_end += surface.size();
    Token& mapped = *result.add_tokens();
    mapped = token;
    // Compound spans allow internal word boundaries and predict pronunciations
    // for unannotated text rather than emitting literal '*' placeholders.
    mapped.set_token_type(Token::COMPOUND);
    if (has_preceding_space) {
      mapped.set_has_preceding_space(true);
      surface.remove_prefix(1);
    }
    mapped.set_surface(surface);
  }
  return result;
}

template <typename Analyzer>
absl::Status AnalyzeSentence(const Analyzer& analyzer,
                             absl::string_view lattice_input,
                             const AnnotatedSentence* annotation,
                             WebDemoAnalysisResult& out) {
  using Lattice = typename Analyzer::lattice_type;
  using Node = typename Lattice::value_type;
  constexpr bool kPitch = std::is_same_v<Node, JapaneseNodeMecari>;
  AnalyzerDiagnostics diagnostics;
  Lattice lattice(/*debug=*/true);
  ABSL_ASSIGN_OR_RETURN(
      auto path, annotation != nullptr
                     ? analyzer.Analyze(*annotation, &lattice, &diagnostics)
                     : analyzer.Analyze(lattice_input, &lattice, &diagnostics));
  if constexpr (kPitch) {
    ABSL_RETURN_IF_ERROR(analyzer.PredictAccents(&lattice, path, &diagnostics));
    ABSL_ASSIGN_OR_RETURN(
        out.accent_lattice_json,
        AccentTrellisToVizJson(absl::MakeConstSpan(path),
                               analyzer.accent_feature_extractor()));
  }
  out.lattice_json = LatticeToVizJson(lattice, absl::MakeConstSpan(path));
  out.sentence_text = std::string(lattice.utf8_text());
  ABSL_ASSIGN_OR_RETURN(
      auto extracted,
      (ExtractTokens<Node, kPitch>(out.source_text, out.normalized_text,
                                   out.normalization_edits, lattice,
                                   absl::MakeConstSpan(path))));
  out.tokens = std::move(extracted.tokens);
  out.trailing_whitespace = std::move(extracted.trailing_whitespace);

  AnnotatedSentence sentence;
  ABSL_RETURN_IF_ERROR(PopulateAnalyzerResult(lattice.text(), path, &sentence,
                                              /*use_oracle_accent=*/kPitch));
  for (int i = 0; i < sentence.tokens_size(); ++i) {
    Token& token = *sentence.mutable_tokens(i);
    const absl::string_view trimmed =
        mecari_util::StripLeadingWhitespace(token.surface());
    if (trimmed.size() != token.surface().size()) {
      if (i > 0) {
        token.set_has_preceding_space(true);
      }
      token.set_surface(std::string(trimmed));
    }
  }
  if constexpr (kPitch) {
    ABSL_ASSIGN_OR_RETURN(const std::string accented,
                          SerializeMcorpusLine(sentence));
    out.mcorpus_with_accent = absl::StripSuffix(accented, "\n");
    for (Token& token : *sentence.mutable_tokens()) {
      for (Token::PronPart& part : *token.mutable_pron_parts()) {
        part.clear_accent();
      }
    }
  }
  ABSL_ASSIGN_OR_RETURN(const std::string plain,
                        SerializeMcorpusLine(sentence));
  out.mcorpus_without_accent = absl::StripSuffix(plain, "\n");
  return absl::OkStatus();
}

}  // namespace

absl::StatusOr<WebDemoExtractedTokens> ExtractTokensFromMecariLattice(
    absl::string_view raw_input, absl::string_view normalized_text,
    const icu::Edits& normalization_edits, const JapaneseLatticeMecari& lattice,
    absl::Span<const JapaneseNodeMecari* const> nodes) {
  return ExtractTokens<JapaneseNodeMecari, /*kIncludePredictedAccents=*/true>(
      raw_input, normalized_text, normalization_edits, lattice, nodes);
}

AlignedByteBuffer::~AlignedByteBuffer() { Reset(); }

AlignedByteBuffer& AlignedByteBuffer::operator=(
    AlignedByteBuffer&& other) noexcept {
  if (this != &other) {
    Reset();
    raw_ = std::exchange(other.raw_, nullptr);
    offset_ = std::exchange(other.offset_, 0);
    size_ = std::exchange(other.size_, 0);
    capacity_ = std::exchange(other.capacity_, 0);
  }
  return *this;
}

absl::StatusOr<AlignedByteBuffer> AlignedByteBuffer::CopyFrom(
    absl::string_view bytes) {
  AlignedByteBuffer buf;
  if (!bytes.empty()) {
    if (!buf.Reserve(bytes.size())) {
      return absl::ResourceExhaustedError(
          "Out of memory allocating aligned buffer.");
    }
    std::memcpy(buf.raw_ + buf.offset_, bytes.data(), bytes.size());
    buf.size_ = bytes.size();
  }
  return buf;
}

bool AlignedByteBuffer::ReallocTo(size_t new_capacity) {
  if (new_capacity < size_ ||
      new_capacity > std::numeric_limits<size_t>::max() - kAlignment) {
    return false;
  }
  const size_t alloc_bytes = new_capacity + kAlignment;
  uint8_t* new_raw = static_cast<uint8_t*>(std::realloc(raw_, alloc_bytes));
  if (new_raw == nullptr) {
    return false;
  }
  const size_t new_offset = AlignOffset16(new_raw);
  if (new_offset != offset_ && size_ > 0) {
    std::memmove(new_raw + new_offset, new_raw + offset_, size_);
  }
  raw_ = new_raw;
  offset_ = new_offset;
  capacity_ = new_capacity;
  return true;
}

bool AlignedByteBuffer::Reserve(size_t min_capacity) {
  if (min_capacity <= capacity_) {
    return true;
  }
  return ReallocTo(min_capacity);
}

bool AlignedByteBuffer::Append(const uint8_t* bytes, size_t len,
                               size_t max_capacity) {
  if (len == 0) {
    return true;
  }
  if (bytes == nullptr || size_ > max_capacity || len > max_capacity - size_) {
    return false;
  }
  const size_t needed = size_ + len;
  if (needed > capacity_) {
    const size_t step = std::min(capacity_, kMaxLinearGrowthStepBytes);
    size_t next_cap =
        capacity_ == 0 ? std::max(needed, kMinBufferGrowthBytes)
                       : (capacity_ > max_capacity - step ? max_capacity
                                                          : capacity_ + step);
    next_cap = std::max(next_cap, needed);
    next_cap = std::min(next_cap, max_capacity);
    if (!ReallocTo(next_cap)) {
      return false;
    }
  }
  std::memcpy(raw_ + offset_ + size_, bytes, len);
  size_ += len;
  return true;
}

void AlignedByteBuffer::ShrinkToFit() {
  if (size_ == 0) {
    Reset();
    return;
  }
  if (capacity_ > size_) {
    // Best-effort trim; ignore allocation failure and retain existing buffer.
    (void)ReallocTo(size_);
  }
}

void AlignedByteBuffer::Reset() {
  if (raw_ != nullptr) {
    std::free(raw_);
    raw_ = nullptr;
  }
  offset_ = 0;
  size_ = 0;
  capacity_ = 0;
}

StreamingXzDecompressor::StreamingXzDecompressor(size_t max_decompressed_bytes)
    : max_decompressed_bytes_(max_decompressed_bytes),
      scratch_out_(kDefaultChunkOutBufferSize) {}

StreamingXzDecompressor::~StreamingXzDecompressor() { CloseStream(); }

absl::Status StreamingXzDecompressor::InitIfNeeded() {
  if (!sticky_error_.ok()) return sticky_error_;
  if (finished_) {
    return absl::FailedPreconditionError(
        "StreamingXzDecompressor has already finished.");
  }
  if (initialized_) return absl::OkStatus();
  strm_ = LZMA_STREAM_INIT;
  const lzma_ret ret =
      lzma_stream_decoder(&strm_, kDefaultMaxDecoderMemLimitBytes, /*flags=*/0);
  if (ret != LZMA_OK) {
    lzma_end(&strm_);
    sticky_error_ = absl::InternalError(
        absl::StrCat("lzma_stream_decoder initialization failed: ", ret));
    return sticky_error_;
  }
  initialized_ = true;
  return absl::OkStatus();
}

void StreamingXzDecompressor::CloseStream() {
  if (initialized_) {
    lzma_end(&strm_);
    initialized_ = false;
  }
}

absl::Status StreamingXzDecompressor::FeedChunk(absl::string_view chunk) {
  if (!sticky_error_.ok()) return sticky_error_;
  if (finished_) {
    return absl::FailedPreconditionError(
        "StreamingXzDecompressor has already finished.");
  }
  if (chunk.empty()) {
    return stream_ended_ ? absl::OkStatus() : InitIfNeeded();
  }
  if (stream_ended_) {
    CloseStream();
    output_.Reset();
    sticky_error_ = absl::InvalidArgumentError(
        "Unexpected trailing bytes after XZ stream end.");
    return sticky_error_;
  }
  ABSL_RETURN_IF_ERROR(InitIfNeeded());

  compressed_bytes_fed_ += chunk.size();
  strm_.next_in = reinterpret_cast<const uint8_t*>(chunk.data());
  strm_.avail_in = chunk.size();

  while (strm_.avail_in > 0) {
    strm_.next_out = scratch_out_.data();
    strm_.avail_out = scratch_out_.size();
    const lzma_ret ret = lzma_code(&strm_, LZMA_RUN);
    const size_t produced = scratch_out_.size() - strm_.avail_out;
    if (produced > 0) {
      if (produced > max_decompressed_bytes_ - output_.size()) {
        CloseStream();
        output_.Reset();
        sticky_error_ = absl::ResourceExhaustedError(
            "Decompressed XZ model exceeds maximum allowed size.");
        return sticky_error_;
      }
      if (!output_.Append(scratch_out_.data(), produced,
                          max_decompressed_bytes_)) {
        CloseStream();
        output_.Reset();
        sticky_error_ = absl::ResourceExhaustedError(
            "Out of memory while decompressing XZ model.");
        return sticky_error_;
      }
    }
    if (ret == LZMA_STREAM_END) {
      if (strm_.avail_in > 0) {
        CloseStream();
        output_.Reset();
        sticky_error_ = absl::InvalidArgumentError(
            "Unexpected trailing bytes after XZ stream end.");
        return sticky_error_;
      }
      CloseStream();
      stream_ended_ = true;
      break;
    }
    if (ret != LZMA_OK) {
      CloseStream();
      output_.Reset();
      sticky_error_ = absl::InvalidArgumentError(
          absl::StrCat("XZ decompression failed with code: ", ret));
      return sticky_error_;
    }
  }
  return absl::OkStatus();
}

absl::StatusOr<AlignedByteBuffer> StreamingXzDecompressor::Finish() {
  if (!sticky_error_.ok()) return sticky_error_;
  if (finished_) {
    return absl::FailedPreconditionError(
        "StreamingXzDecompressor has already finished.");
  }
  if (stream_ended_) {
    CloseStream();
    scratch_out_.clear();
    scratch_out_.shrink_to_fit();
    output_.ShrinkToFit();
    finished_ = true;
    return std::move(output_);
  }
  ABSL_RETURN_IF_ERROR(InitIfNeeded());
  strm_.next_in = nullptr;
  strm_.avail_in = 0;

  while (true) {
    strm_.next_out = scratch_out_.data();
    strm_.avail_out = scratch_out_.size();
    const lzma_ret ret = lzma_code(&strm_, LZMA_FINISH);
    const size_t produced = scratch_out_.size() - strm_.avail_out;
    if (produced > 0) {
      if (produced > max_decompressed_bytes_ - output_.size()) {
        CloseStream();
        output_.Reset();
        sticky_error_ = absl::ResourceExhaustedError(
            "Decompressed XZ model exceeds maximum allowed size.");
        return sticky_error_;
      }
      if (!output_.Append(scratch_out_.data(), produced,
                          max_decompressed_bytes_)) {
        CloseStream();
        output_.Reset();
        sticky_error_ = absl::ResourceExhaustedError(
            "Out of memory while decompressing XZ model.");
        return sticky_error_;
      }
    }
    if (ret == LZMA_STREAM_END) {
      CloseStream();
      scratch_out_.clear();
      scratch_out_.shrink_to_fit();
      output_.ShrinkToFit();
      finished_ = true;
      return std::move(output_);
    }
    if (ret != LZMA_OK) {
      CloseStream();
      output_.Reset();
      sticky_error_ = absl::InvalidArgumentError(
          absl::StrCat("XZ stream finalization failed with code: ", ret));
      return sticky_error_;
    }
  }
}

struct MecariWebDemoEngine::LoadedModelHolder {
  AlignedByteBuffer buffer;
  LoadedAnalyzer analyzer;

  LoadedModelHolder(AlignedByteBuffer buf, LoadedAnalyzer loaded_analyzer)
      : buffer(std::move(buf)), analyzer(std::move(loaded_analyzer)) {}
};

struct MecariWebDemoEngine::PronAlignerHolder {
  AlignedByteBuffer buffer;
  japanese_pron_aligner::PronAlignerData data;

  PronAlignerHolder(AlignedByteBuffer buf,
                    japanese_pron_aligner::PronAlignerData aligner_data)
      : buffer(std::move(buf)), data(std::move(aligner_data)) {}
};

MecariWebDemoEngine::MecariWebDemoEngine() = default;
MecariWebDemoEngine::~MecariWebDemoEngine() = default;

absl::Status MecariWebDemoEngine::LoadModelFromDecompressor(
    absl::string_view model_id, StreamingXzDecompressor& decompressor) {
  if (model_id.empty()) {
    return absl::InvalidArgumentError("model_id must not be empty.");
  }
  ABSL_ASSIGN_OR_RETURN(AlignedByteBuffer data_buf, decompressor.Finish());
  return LoadUncompressedModelBuffer(model_id, std::move(data_buf));
}

absl::Status MecariWebDemoEngine::LoadModelFromBuffer(
    absl::string_view model_id, AlignedByteBuffer& buffer) {
  if (model_id.empty()) {
    return absl::InvalidArgumentError("model_id must not be empty.");
  }
  if (buffer.empty()) {
    return absl::InvalidArgumentError("Model buffer is empty.");
  }
  buffer.ShrinkToFit();
  AlignedByteBuffer owned = std::move(buffer);
  return LoadUncompressedModelBuffer(model_id, std::move(owned));
}

absl::Status MecariWebDemoEngine::LoadModelBytes(absl::string_view model_id,
                                                 absl::string_view bytes) {
  if (model_id.empty()) {
    return absl::InvalidArgumentError("model_id must not be empty.");
  }
  if (bytes.empty()) {
    return absl::InvalidArgumentError("Model buffer is empty.");
  }
  if (absl::StartsWith(bytes, kXzMagicHeader)) {
    StreamingXzDecompressor decompressor;
    ABSL_RETURN_IF_ERROR(decompressor.FeedChunk(bytes));
    return LoadModelFromDecompressor(model_id, decompressor);
  }
  ABSL_ASSIGN_OR_RETURN(AlignedByteBuffer aligned_buf,
                        AlignedByteBuffer::CopyFrom(bytes));
  return LoadUncompressedModelBuffer(model_id, std::move(aligned_buf));
}

absl::Status MecariWebDemoEngine::LoadUncompressedModelBuffer(
    absl::string_view model_id, AlignedByteBuffer aligned_buf) {
  if (aligned_buf.size() <
      flatbuffers::FlatBufferBuilder::kFileIdentifierLength + 4) {
    return absl::InvalidArgumentError("Model FlatBuffer is too small.");
  }
  if (aligned_buf.size() >= FLATBUFFERS_MAX_BUFFER_SIZE) {
    return absl::InvalidArgumentError(
        "Model FlatBuffer exceeds maximum allowed size.");
  }
  const absl::string_view identifier(
      flatbuffers::GetBufferIdentifier(aligned_buf.data()),
      flatbuffers::FlatBufferBuilder::kFileIdentifierLength);

  if (identifier ==
      JapaneseAnalyzerWithLinearNodeAndAccentScorerDataIdentifier()) {
    flatbuffers::Verifier verifier = MakeModelVerifier(aligned_buf);
    if (!VerifyJapaneseAnalyzerWithLinearNodeAndAccentScorerDataBuffer(
            verifier)) {
      return absl::InvalidArgumentError(
          "Corrupted or invalid Mecari linear+accent model FlatBuffer.");
    }
    const auto* model_data =
        GetJapaneseAnalyzerWithLinearNodeAndAccentScorerData(
            aligned_buf.data());
    ABSL_RETURN_IF_ERROR(ValidateLatticePopulatorData(
        model_data != nullptr ? model_data->lattice_populator_nested_root()
                              : nullptr));
    ABSL_RETURN_IF_ERROR(ValidateNodeScorerData(
        model_data != nullptr ? model_data->node_scorer_nested_root()
                              : nullptr));
    ABSL_RETURN_IF_ERROR(ValidateAccentScorerData(
        model_data != nullptr ? model_data->accent_scorer_nested_root()
                              : nullptr));
    ABSL_ASSIGN_OR_RETURN(OwnedJapaneseAnalyzerLinearResources resources,
                          OwnedJapaneseAnalyzerLinearResources::BuildFromRoot(
                              aligned_buf.data()));
    LinearAnalyzer analyzer(std::move(resources));
    ABSL_RETURN_IF_ERROR(analyzer.status());
    models_[model_id] = std::make_unique<LoadedModelHolder>(
        std::move(aligned_buf), LoadedAnalyzer(std::move(analyzer)));
    return absl::OkStatus();
  }

  if (identifier == JapaneseAnalyzerWithLinearNodeScorerDataIdentifier()) {
    flatbuffers::Verifier verifier = MakeModelVerifier(aligned_buf);
    if (!VerifyJapaneseAnalyzerWithLinearNodeScorerDataBuffer(verifier)) {
      return absl::InvalidArgumentError(
          "Corrupted or invalid Mecari linear model FlatBuffer.");
    }
    const auto* model_data =
        GetJapaneseAnalyzerWithLinearNodeScorerData(aligned_buf.data());
    ABSL_RETURN_IF_ERROR(ValidateLatticePopulatorData(
        model_data != nullptr ? model_data->lattice_populator_nested_root()
                              : nullptr));
    ABSL_RETURN_IF_ERROR(ValidateNodeScorerData(
        model_data != nullptr ? model_data->node_scorer_nested_root()
                              : nullptr));
    ABSL_ASSIGN_OR_RETURN(
        OwnedJapaneseAnalyzerLinearPronOnlyResources resources,
        OwnedJapaneseAnalyzerLinearPronOnlyResources::BuildFromRoot(
            aligned_buf.data()));
    PronOnlyAnalyzer analyzer(std::move(resources));
    ABSL_RETURN_IF_ERROR(analyzer.status());
    models_[model_id] = std::make_unique<LoadedModelHolder>(
        std::move(aligned_buf), LoadedAnalyzer(std::move(analyzer)));
    return absl::OkStatus();
  }

  return absl::InvalidArgumentError(
      absl::StrCat("Unsupported Mecari model FlatBuffer identifier: ",
                   absl::CHexEscape(identifier)));
}

absl::Status MecariWebDemoEngine::LoadPronAlignerFromBuffer(
    AlignedByteBuffer& buffer) {
  if (buffer.empty()) {
    return absl::InvalidArgumentError("PronAligner buffer is empty.");
  }
  buffer.ShrinkToFit();
  AlignedByteBuffer owned = std::move(buffer);
  return LoadUncompressedPronAlignerBuffer(std::move(owned));
}

absl::Status MecariWebDemoEngine::LoadPronAlignerBytes(
    absl::string_view bytes) {
  ABSL_ASSIGN_OR_RETURN(AlignedByteBuffer aligned_buf,
                        AlignedByteBuffer::CopyFrom(bytes));
  return LoadUncompressedPronAlignerBuffer(std::move(aligned_buf));
}

absl::Status MecariWebDemoEngine::LoadUncompressedPronAlignerBuffer(
    AlignedByteBuffer aligned_buf) {
  ABSL_ASSIGN_OR_RETURN(
      japanese_pron_aligner::PronAlignerData aligner_data,
      japanese_pron_aligner::PronAlignerData::FromFlatBuffer(
          absl::MakeConstSpan(aligned_buf.data(), aligned_buf.size())));
  pron_aligner_ = std::make_unique<PronAlignerHolder>(std::move(aligned_buf),
                                                      std::move(aligner_data));
  return absl::OkStatus();
}

bool MecariWebDemoEngine::HasModel(absl::string_view model_id) const {
  return models_.contains(model_id);
}

absl::StatusOr<WebDemoAnalysisResult> MecariWebDemoEngine::Analyze(
    absl::string_view model_id, absl::string_view raw_input,
    bool is_mcorpus) const {
  const auto it = models_.find(model_id);
  if (it == models_.end()) {
    return absl::NotFoundError(absl::StrCat("Model is not loaded: ", model_id));
  }

  const LoadedAnalyzer& loaded_analyzer = it->second->analyzer;
  WebDemoAnalysisResult result;
  result.has_pitch_accent =
      std::holds_alternative<LinearAnalyzer>(loaded_analyzer);
  AnnotatedSentence raw_annotation;
  if (is_mcorpus) {
    ABSL_ASSIGN_OR_RETURN(raw_annotation,
                          ParseMcorpusSentenceWithRawSurfaces(raw_input));
    result.source_text = Detokenize(raw_annotation);
  } else {
    result.source_text = std::string(raw_input);
  }

  const PronType pron_type =
      std::visit([](const auto& analyzer) { return analyzer.pron_type(); },
                 loaded_analyzer);
  ABSL_ASSIGN_OR_RETURN(
      result.normalized_text,
      NormalizeAndRewrite(
          NormalizeTextOptions{.for_braille = pron_type == PronType::kTenji},
          result.source_text, &result.normalization_edits));
  result.has_normalization_changes = result.normalization_edits.hasChanges();

  // Tenji preserves trailing whitespace. Keep it for ruby, not the lattice.
  const absl::string_view lattice_input =
      mecari_util::StripTrailingWhitespace(result.normalized_text);
  AnnotatedSentence annotation;
  if (is_mcorpus) {
    ABSL_ASSIGN_OR_RETURN(annotation,
                          MapMcorpusConstraints(raw_annotation, lattice_input,
                                                result.normalization_edits));
  }
  if (lattice_input.empty()) {
    result.trailing_whitespace = result.source_text;
    return result;
  }
  ABSL_RETURN_IF_ERROR(std::visit(
      [&](const auto& analyzer) {
        return AnalyzeSentence(analyzer, lattice_input,
                               is_mcorpus ? &annotation : nullptr, result);
      },
      loaded_analyzer));
  if (result.mcorpus_with_accent == result.mcorpus_without_accent) {
    result.mcorpus_with_accent.clear();
  }

  return result;
}

absl::StatusOr<std::vector<WebDemoAlignedSpan>>
MecariWebDemoEngine::AlignPronunciation(
    absl::string_view surface, absl::string_view pronunciation,
    const WebDemoPronCompareOptions& options) const {
  if (pron_aligner_ == nullptr) {
    return absl::FailedPreconditionError("PronAlignerData is not loaded.");
  }
  const std::vector<AlignedPronunciationSpan> spans = AlignNormalizedSpans(
      surface, pronunciation, options, pron_aligner_->data);
  std::vector<WebDemoAlignedSpan> out;
  out.reserve(spans.size());
  for (const AlignedPronunciationSpan& span : spans) {
    const bool is_trivial = span.is_trivial();
    const bool is_foreign =
        !options.is_semiotic && !is_trivial && IsForeignScript(span.text);
    if (!out.empty() && ShouldMergeAdjacentNonTrivialSpans(
                            out.back(), is_trivial, is_foreign, options)) {
      out.back().text.append(span.text.data(), span.text.size());
      absl::StrAppend(&out.back().pronunciation, span.pronunciation);
    } else {
      out.push_back(WebDemoAlignedSpan{
          .text = std::string(span.text),
          .pronunciation = span.pronunciation,
          .is_trivial = is_trivial,
          .is_foreign_script = is_foreign,
      });
    }
  }
  return out;
}

absl::StatusOr<std::vector<WebDemoAlignedSpan>>
MecariWebDemoEngine::AlignTokenPronunciation(
    absl::string_view raw_input, const icu::Edits& normalization_edits,
    size_t orig_byte_begin, size_t orig_byte_end,
    absl::string_view normalized_surface, size_t norm_byte_begin,
    absl::string_view pronunciation,
    const WebDemoPronCompareOptions& options) const {
  if (pron_aligner_ == nullptr) {
    return absl::FailedPreconditionError("PronAlignerData is not loaded.");
  }
  if (orig_byte_begin > orig_byte_end || orig_byte_end > raw_input.size()) {
    return absl::InvalidArgumentError(
        "Token original byte range is out of bounds.");
  }
  const absl::string_view orig_surface =
      raw_input.substr(orig_byte_begin, orig_byte_end - orig_byte_begin);
  if (!normalization_edits.hasChanges()) {
    return AlignPronunciation(orig_surface, pronunciation, options);
  }
  if (normalized_surface.empty() || pronunciation.empty() ||
      orig_surface.empty()) {
    return std::vector<WebDemoAlignedSpan>{};
  }

  const std::vector<AlignedPronunciationSpan> norm_spans = AlignNormalizedSpans(
      normalized_surface, pronunciation, options, pron_aligner_->data);
  if (norm_spans.empty()) {
    return std::vector<WebDemoAlignedSpan>{};
  }

  struct MappedAlignedSpan {
    size_t orig_begin;
    size_t orig_end;
    std::string pronunciation;
    bool is_trivial;
    bool is_foreign_script;
  };
  std::vector<MappedAlignedSpan> mapped_spans;
  mapped_spans.reserve(norm_spans.size());

  for (const AlignedPronunciationSpan& span : norm_spans) {
    const bool span_is_trivial = span.is_trivial();
    const bool span_is_foreign =
        !options.is_semiotic && !span_is_trivial && IsForeignScript(span.text);
    const size_t sub_norm_begin =
        norm_byte_begin +
        static_cast<size_t>(span.text.data() - normalized_surface.data());
    const size_t sub_norm_end = sub_norm_begin + span.text.size();

    ABSL_ASSIGN_OR_RETURN(ByteSpan sub_orig, MapNormalizedSpanToOriginalSpan(
                                                 normalization_edits,
                                                 sub_norm_begin, sub_norm_end));
    sub_orig.begin = std::clamp(sub_orig.begin, orig_byte_begin, orig_byte_end);
    sub_orig.end = std::clamp(sub_orig.end, sub_orig.begin, orig_byte_end);

    if (!mapped_spans.empty() &&
        (sub_orig.begin < mapped_spans.back().orig_end ||
         sub_orig.begin == sub_orig.end)) {
      MappedAlignedSpan& prev = mapped_spans.back();
      prev.orig_end = std::max(prev.orig_end, sub_orig.end);
      absl::StrAppend(&prev.pronunciation, span.pronunciation);
      prev.is_trivial = prev.is_trivial && span_is_trivial;
      prev.is_foreign_script = prev.is_foreign_script && span_is_foreign;
    } else {
      if (mapped_spans.empty()) {
        sub_orig.begin = orig_byte_begin;
      } else if (sub_orig.begin > mapped_spans.back().orig_end) {
        mapped_spans.back().orig_end = sub_orig.begin;
      }
      mapped_spans.push_back(MappedAlignedSpan{
          .orig_begin = sub_orig.begin,
          .orig_end = sub_orig.end,
          .pronunciation = span.pronunciation,
          .is_trivial = span_is_trivial,
          .is_foreign_script = span_is_foreign,
      });
    }
  }

  if (mapped_spans.empty()) {
    return std::vector<WebDemoAlignedSpan>{};
  }
  mapped_spans.back().orig_end = orig_byte_end;

  std::vector<WebDemoAlignedSpan> out;
  out.reserve(mapped_spans.size());
  for (MappedAlignedSpan& mapped : mapped_spans) {
    const absl::string_view orig_slice = raw_input.substr(
        mapped.orig_begin, mapped.orig_end - mapped.orig_begin);
    if (!out.empty() &&
        ShouldMergeAdjacentNonTrivialSpans(out.back(), mapped.is_trivial,
                                           mapped.is_foreign_script, options)) {
      out.back().text.append(orig_slice.data(), orig_slice.size());
      absl::StrAppend(&out.back().pronunciation, mapped.pronunciation);
    } else {
      out.push_back(WebDemoAlignedSpan{
          .text = std::string(orig_slice),
          .pronunciation = std::move(mapped.pronunciation),
          .is_trivial = mapped.is_trivial,
          .is_foreign_script = mapped.is_foreign_script,
      });
    }
  }
  return out;
}

std::vector<std::string> MecariWebDemoEngine::SplitIntoMorasForRuby(
    absl::string_view pron) {
  std::vector<std::string> moras;
  MoraIterator it(pron, MoraIterator::kYieldNonMoraAsIndividualCodePoints);
  for (; !it.AtEnd(); ++it) {
    moras.emplace_back(*it);
  }
  return moras;
}

size_t MecariWebDemoEngine::CountMoras(absl::string_view pron) {
  return LengthInMora(pron);
}

bool MecariWebDemoEngine::IsSpecialPronunciation(absl::string_view pron) {
  return IsSpecialPron(pron);
}

bool MecariWebDemoEngine::IsForeignScript(absl::string_view text) {
  bool has_foreign_letter = false;
  while (!text.empty()) {
    size_t mblen = 0;
    const char32_t cp = subako_nlp::DecodeUtf8(text, &mblen);
    text.remove_prefix(mblen);
    if (japanese_util::IsKana(cp) || cp == U'ｰ' || japanese_util::IsKanji(cp)) {
      return false;
    }
    UErrorCode err = U_ZERO_ERROR;
    const UScriptCode script =
        uscript_getScript(static_cast<UChar32>(cp), &err);
    if (U_FAILURE(err)) {
      continue;
    }
    if (script == USCRIPT_HAN || script == USCRIPT_HIRAGANA ||
        script == USCRIPT_JAPANESE || script == USCRIPT_KATAKANA ||
        script == USCRIPT_KATAKANA_OR_HIRAGANA) {
      return false;
    }
    if (script != USCRIPT_COMMON && script != USCRIPT_INHERITED &&
        script != USCRIPT_UNKNOWN && script != USCRIPT_INVALID_CODE &&
        (U_GET_GC_MASK(static_cast<UChar32>(cp)) & U_GC_L_MASK) != 0) {
      has_foreign_letter = true;
    }
  }
  return has_foreign_letter;
}

std::string MecariWebDemoEngine::ToKatakana(absl::string_view pron) {
  return japanese_util::ToKatakana(pron);
}

}  // namespace mecari::web_demo
