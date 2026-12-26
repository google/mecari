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

#ifndef MECARI_WEB_DEMO_MECARI_WEB_DEMO_CORE_H_
#define MECARI_WEB_DEMO_MECARI_WEB_DEMO_CORE_H_

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "absl/container/flat_hash_map.h"
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "lzma.h"
#include "mecari/japanese_analyzer_linear.h"
#include "mecari/japanese_analyzer_linear_pron_only.h"
#include "mecari/japanese_lattice_mecari.h"
#include "mecari/japanese_lattice_mecari_pron_only.h"
#include "mecari/japanese_node_mecari.h"
#include "unicode/edits.h"

namespace mecari::web_demo {

// Owns a 16-byte aligned byte buffer backed by malloc/realloc so FlatBuffers
// fields marked with `(force_align: 8)` or `(force_align: 16)` (such as
// `PronAlignerDataFbs.fingerprints` and `FeatureLookupCache.entries`) remain
// properly aligned on both 64-bit native and 32-bit WebAssembly targets without
// requiring a second full copy after streaming decompression.
class AlignedByteBuffer {
 public:
  static constexpr size_t kAlignment = 16;

  AlignedByteBuffer() = default;
  ~AlignedByteBuffer();

  AlignedByteBuffer(const AlignedByteBuffer&) = delete;
  AlignedByteBuffer& operator=(const AlignedByteBuffer&) = delete;

  AlignedByteBuffer(AlignedByteBuffer&& other) noexcept
      : raw_(std::exchange(other.raw_, nullptr)),
        offset_(std::exchange(other.offset_, 0)),
        size_(std::exchange(other.size_, 0)),
        capacity_(std::exchange(other.capacity_, 0)) {}

  AlignedByteBuffer& operator=(AlignedByteBuffer&& other) noexcept;

  static absl::StatusOr<AlignedByteBuffer> CopyFrom(absl::string_view bytes);

  bool Reserve(size_t min_capacity);
  bool Append(const uint8_t* bytes, size_t len, size_t max_capacity);
  void ShrinkToFit();
  void Reset();

  const uint8_t* data() const {
    return raw_ != nullptr ? raw_ + offset_ : nullptr;
  }
  size_t size() const { return size_; }
  size_t capacity() const { return capacity_; }
  bool empty() const { return size_ == 0; }
  absl::string_view as_string_view() const {
    return absl::string_view(reinterpret_cast<const char*>(data()), size_);
  }

 private:
  bool ReallocTo(size_t new_capacity);

  uint8_t* raw_ = nullptr;
  size_t offset_ = 0;
  size_t size_ = 0;
  size_t capacity_ = 0;
};

// Incremental XZ stream decoder with explicit memory and output size caps.
class StreamingXzDecompressor {
 public:
  static constexpr size_t kDefaultMaxDecompressedBytes = 256 * 1024 * 1024;
  static constexpr uint64_t kDefaultMaxDecoderMemLimitBytes = 128ULL << 20;
  static constexpr size_t kDefaultChunkOutBufferSize = 64 * 1024;

  explicit StreamingXzDecompressor(
      size_t max_decompressed_bytes = kDefaultMaxDecompressedBytes);
  ~StreamingXzDecompressor();

  StreamingXzDecompressor(const StreamingXzDecompressor&) = delete;
  StreamingXzDecompressor& operator=(const StreamingXzDecompressor&) = delete;

  // Feeds a compressed input chunk into the XZ decoder.
  absl::Status FeedChunk(absl::string_view chunk);

  // Finalizes the XZ stream and returns the 16-byte-aligned decompressed
  // buffer.
  absl::StatusOr<AlignedByteBuffer> Finish();

  size_t compressed_bytes_fed() const { return compressed_bytes_fed_; }

 private:
  absl::Status InitIfNeeded();
  void CloseStream();

  size_t max_decompressed_bytes_;
  lzma_stream strm_ = LZMA_STREAM_INIT;
  bool initialized_ = false;
  bool stream_ended_ = false;
  bool finished_ = false;
  absl::Status sticky_error_;
  size_t compressed_bytes_fed_ = 0;
  AlignedByteBuffer output_;
  std::vector<uint8_t> scratch_out_;
};

struct WebDemoPronPart {
  std::string pronunciation;
  bool has_accent = false;
  bool phrase_start = false;
  uint8_t accent_type = 0;
  bool is_foreign_script = false;
};

struct WebDemoToken {
  std::string leading_whitespace;
  std::string surface;
  std::string normalized_surface;
  size_t orig_byte_begin = 0;
  size_t orig_byte_end = 0;
  size_t norm_byte_begin = 0;
  size_t norm_byte_end = 0;
  bool is_semiotic = false;
  std::vector<WebDemoPronPart> pron_parts;
};

struct WebDemoExtractedTokens {
  std::vector<WebDemoToken> tokens;
  std::string trailing_whitespace;
};

struct WebDemoAnalysisResult {
  std::string source_text;
  std::string normalized_text;
  icu::Edits normalization_edits;
  bool has_normalization_changes = false;
  bool has_pitch_accent = false;
  std::vector<WebDemoToken> tokens;
  std::string trailing_whitespace;
  std::string sentence_text;
  std::string mcorpus_with_accent;
  std::string mcorpus_without_accent;
  std::string lattice_json;
  std::string accent_lattice_json;
};

enum class WebDemoPronCompareMode : uint8_t {
  kStrict = 0,
  kFuzzy = 1,
  kCustom = 2,
};

struct WebDemoPronCompareOptions {
  WebDemoPronCompareMode mode = WebDemoPronCompareMode::kStrict;
  bool vowel_eq_choonpu = false;
  bool ha_eq_wa = false;
  bool he_eq_e = false;
  bool wo_eq_o = false;
  bool fine_grained = true;
  bool merge_trivial_spans = false;
  bool is_semiotic = false;
};

struct WebDemoAlignedSpan {
  std::string text;
  std::string pronunciation;
  bool is_trivial = false;
  bool is_foreign_script = false;
};

// Maps lattice nodes (which reference `normalized_text`) back onto `raw_input`
// byte spans via `normalization_edits`, merging consecutive lattice nodes that
// fall inside a single indivisible `icu::Edits` change edit and preserving
// leading, inter-token, and trailing original slices.
absl::StatusOr<WebDemoExtractedTokens> ExtractTokensFromMecariLattice(
    absl::string_view raw_input, absl::string_view normalized_text,
    const icu::Edits& normalization_edits, const JapaneseLatticeMecari& lattice,
    absl::Span<const JapaneseNodeMecari* const> nodes);

// Stateful engine for the Mecari WebAssembly demo.
// Caches loaded Mecari models by ID and holds pronunciation alignment data.
class MecariWebDemoEngine {
 public:
  MecariWebDemoEngine();
  ~MecariWebDemoEngine();

  MecariWebDemoEngine(const MecariWebDemoEngine&) = delete;
  MecariWebDemoEngine& operator=(const MecariWebDemoEngine&) = delete;

  // Finalizes `decompressor` and loads the resulting FlatBuffer model under
  // `model_id`.
  absl::Status LoadModelFromDecompressor(absl::string_view model_id,
                                         StreamingXzDecompressor& decompressor);

  // Moves an uncompressed `.bin` FlatBuffer `buffer` directly into the engine
  // under `model_id` without copying.
  absl::Status LoadModelFromBuffer(absl::string_view model_id,
                                   AlignedByteBuffer& buffer);

  // Loads a model under `model_id` from either XZ-compressed (`.bin.xz`) or
  // uncompressed (`.bin`) FlatBuffer bytes.
  absl::Status LoadModelBytes(absl::string_view model_id,
                              absl::string_view bytes);

  // Moves uncompressed `mecari_pron_aligner.bin` FlatBuffer bytes from `buffer`
  // directly into the engine without copying.
  absl::Status LoadPronAlignerFromBuffer(AlignedByteBuffer& buffer);

  // Loads uncompressed `mecari_pron_aligner.bin` FlatBuffer bytes into 16-byte
  // aligned storage and validates the FlatBuffer + Elias-Fano structures.
  absl::Status LoadPronAlignerBytes(absl::string_view bytes);

  bool HasModel(absl::string_view model_id) const;
  bool HasPronAligner() const { return pron_aligner_ != nullptr; }

  // Parses optional mcorpus constraints, then normalizes and analyzes the
  // entire text. Token offsets and edits refer to the markup-free source_text
  // and normalized_text.
  absl::StatusOr<WebDemoAnalysisResult> Analyze(absl::string_view model_id,
                                                absl::string_view raw_input,
                                                bool is_mcorpus = false) const;

  // Aligns `surface` and `pronunciation` and detects trivial kana spans using
  // the loaded `PronAlignerData`.
  absl::StatusOr<std::vector<WebDemoAlignedSpan>> AlignPronunciation(
      absl::string_view surface, absl::string_view pronunciation,
      const WebDemoPronCompareOptions& options) const;

  // Aligns a token's `normalized_surface` (`[norm_byte_begin, norm_byte_end)`
  // within `normalized_text`) against `pronunciation` and detects trivial kana
  // spans on the normalized text, then maps the resulting spans back to
  // `[orig_byte_begin, orig_byte_end)` in `raw_input` via
  // `normalization_edits`, merging spans that fall inside an indivisible
  // replacement edit (`is_trivial = lhs.is_trivial && rhs.is_trivial`).
  absl::StatusOr<std::vector<WebDemoAlignedSpan>> AlignTokenPronunciation(
      absl::string_view raw_input, const icu::Edits& normalization_edits,
      size_t orig_byte_begin, size_t orig_byte_end,
      absl::string_view normalized_surface, size_t norm_byte_begin,
      absl::string_view pronunciation,
      const WebDemoPronCompareOptions& options) const;

  // Splits `pron` into moras (yielding non-mora characters as individual code
  // points), matching `MecariResultToRubyHtml`'s pitch-accent renderer.
  static std::vector<std::string> SplitIntoMorasForRuby(absl::string_view pron);

  // Returns the number of moras in `pron` (`LengthInMora`).
  static size_t CountMoras(absl::string_view pron);

  // Returns whether `pron` is a special Mecari pronunciation (`∅`, `*`, or
  // `sil*`).
  static bool IsSpecialPronunciation(absl::string_view pron);

  // Returns whether `text` is a foreign-script word or span (contains at least
  // one letter from a non-Japanese script such as Latin, Cyrillic, Greek, or
  // Hangul, and zero native Japanese kana/kanji characters).
  static bool IsForeignScript(absl::string_view text);

  // Converts Hiragana characters in `pron` to Katakana (`ToKatakana`).
  static std::string ToKatakana(absl::string_view pron);

 private:
  using LinearAnalyzer = JapaneseAnalyzerLinear<JapaneseLatticeMecari>;
  using PronOnlyAnalyzer =
      JapaneseAnalyzerLinearPronOnly<JapaneseLatticeMecariPronOnly>;
  using LoadedAnalyzer = std::variant<LinearAnalyzer, PronOnlyAnalyzer>;

  struct LoadedModelHolder;
  struct PronAlignerHolder;

  absl::Status LoadUncompressedModelBuffer(absl::string_view model_id,
                                           AlignedByteBuffer aligned_buf);
  absl::Status LoadUncompressedPronAlignerBuffer(AlignedByteBuffer aligned_buf);

  absl::flat_hash_map<std::string, std::unique_ptr<LoadedModelHolder>> models_;
  std::unique_ptr<PronAlignerHolder> pron_aligner_;
};

}  // namespace mecari::web_demo

#endif  // MECARI_WEB_DEMO_MECARI_WEB_DEMO_CORE_H_
