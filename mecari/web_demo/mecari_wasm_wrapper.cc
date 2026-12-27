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

#include <emscripten/bind.h>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "mecari/web_demo/mecari_web_demo_core.h"
#include "mecari/web_demo/wasm_icu_init.h"
#include "unicode/edits.h"
#include "unicode/utypes.h"

namespace {

using ::mecari::web_demo::AlignedByteBuffer;
using ::mecari::web_demo::EnsureIcuDataInitialized;
using ::mecari::web_demo::MecariWebDemoEngine;
using ::mecari::web_demo::StreamingXzDecompressor;
using ::mecari::web_demo::WebDemoAlignedSpan;
using ::mecari::web_demo::WebDemoAnalysisResult;
using ::mecari::web_demo::WebDemoPronCompareMode;
using ::mecari::web_demo::WebDemoPronCompareOptions;
using ::mecari::web_demo::WebDemoPronPart;
using ::mecari::web_demo::WebDemoToken;

uintptr_t AllocBuffer(size_t size) {
  return reinterpret_cast<uintptr_t>(std::malloc(size == 0 ? 1 : size));
}

void FreeBuffer(uintptr_t ptr) { std::free(reinterpret_cast<void*>(ptr)); }

template <typename T>
emscripten::class_<absl::StatusOr<T>> RegisterStatusOr(const char* name) {
  using StatusOrType = absl::StatusOr<T>;
  return emscripten::class_<StatusOrType>(name)
      .property(
          "ok", +[](const StatusOrType& status_or) { return status_or.ok(); })
      .property(
          "status",
          +[](const StatusOrType& status_or) { return status_or.status(); })
      .property(
          "value",
          +[](const StatusOrType& status_or) { return status_or.value(); });
}

}  // namespace

EMSCRIPTEN_BINDINGS(MecariWebDemo) {
  (void)EnsureIcuDataInitialized();

  emscripten::function("AllocBuffer", &AllocBuffer);
  emscripten::function("FreeBuffer", &FreeBuffer);

  emscripten::class_<absl::Status>("Status")
      .property(
          "ok", +[](const absl::Status& status) { return status.ok(); })
      .property(
          "message", +[](const absl::Status& status) {
            return std::string(status.message());
          });

  RegisterStatusOr<bool>("StatusOrBool");
  RegisterStatusOr<WebDemoAnalysisResult>("StatusOrAnalysisResult");
  RegisterStatusOr<std::vector<WebDemoAlignedSpan>>("StatusOrAlignedSpans");

  emscripten::class_<icu::Edits::Iterator>("IcuEditsIterator")
      .function(
          "next",
          +[](icu::Edits::Iterator& iterator) -> absl::StatusOr<bool> {
            UErrorCode error = U_ZERO_ERROR;
            const bool result = static_cast<bool>(iterator.next(error));
            if (U_FAILURE(error)) {
              return absl::InternalError(u_errorName(error));
            }
            return result;
          })
      .function(
          "hasChange",
          +[](const icu::Edits::Iterator& iter) -> bool {
            return static_cast<bool>(iter.hasChange());
          })
      .function("sourceIndex", &icu::Edits::Iterator::sourceIndex)
      .function("oldLength", &icu::Edits::Iterator::oldLength)
      .function("destinationIndex", &icu::Edits::Iterator::destinationIndex)
      .function("newLength", &icu::Edits::Iterator::newLength);

  emscripten::class_<icu::Edits>("IcuEdits")
      .function("getFineIterator", &icu::Edits::getFineIterator);

  emscripten::value_object<WebDemoPronPart>("WebDemoPronPart")
      .field("pronunciation", &WebDemoPronPart::pronunciation)
      .field("hasAccent", &WebDemoPronPart::has_accent)
      .field("phraseStart", &WebDemoPronPart::phrase_start)
      .field("accentType", &WebDemoPronPart::accent_type)
      .field("isForeignScript", &WebDemoPronPart::is_foreign_script);

  emscripten::register_vector<WebDemoPronPart>("VectorPronPart");

  emscripten::class_<WebDemoToken>("WebDemoToken")
      .property("leadingWhitespace", &WebDemoToken::leading_whitespace)
      .property("surface", &WebDemoToken::surface)
      .property("normalizedSurface", &WebDemoToken::normalized_surface)
      .property(
          "origByteBegin",
          +[](const WebDemoToken& t) -> uint32_t {
            return static_cast<uint32_t>(t.orig_byte_begin);
          })
      .property(
          "origByteEnd",
          +[](const WebDemoToken& t) -> uint32_t {
            return static_cast<uint32_t>(t.orig_byte_end);
          })
      .property(
          "normByteBegin",
          +[](const WebDemoToken& t) -> uint32_t {
            return static_cast<uint32_t>(t.norm_byte_begin);
          })
      .property(
          "normByteEnd",
          +[](const WebDemoToken& t) -> uint32_t {
            return static_cast<uint32_t>(t.norm_byte_end);
          })
      .property("isSemiotic", &WebDemoToken::is_semiotic)
      .property("pronParts", &WebDemoToken::pron_parts);

  emscripten::register_vector<WebDemoToken>("VectorToken");

  emscripten::class_<WebDemoAnalysisResult>("WebDemoAnalysisResult")
      .property("sourceText", &WebDemoAnalysisResult::source_text)
      .property("normalizedText", &WebDemoAnalysisResult::normalized_text)
      .property("normalizationEdits",
                &WebDemoAnalysisResult::normalization_edits)
      .property("hasNormalizationChanges",
                &WebDemoAnalysisResult::has_normalization_changes)
      .property("hasPitchAccent", &WebDemoAnalysisResult::has_pitch_accent)
      .property("tokens", &WebDemoAnalysisResult::tokens)
      .property("trailingWhitespace",
                &WebDemoAnalysisResult::trailing_whitespace)
      .property("sentenceText", &WebDemoAnalysisResult::sentence_text)
      .property("mcorpusWithAccent",
                &WebDemoAnalysisResult::mcorpus_with_accent)
      .property("mcorpusWithoutAccent",
                &WebDemoAnalysisResult::mcorpus_without_accent)
      .property("latticeJson", &WebDemoAnalysisResult::lattice_json)
      .property("accentLatticeJson",
                &WebDemoAnalysisResult::accent_lattice_json);

  emscripten::enum_<WebDemoPronCompareMode>("PronCompareMode")
      .value("STRICT", WebDemoPronCompareMode::kStrict)
      .value("FUZZY", WebDemoPronCompareMode::kFuzzy)
      .value("CUSTOM", WebDemoPronCompareMode::kCustom);

  emscripten::value_object<WebDemoPronCompareOptions>("PronCompareOptions")
      .field("mode", &WebDemoPronCompareOptions::mode)
      .field("vowelEqChoonpu", &WebDemoPronCompareOptions::vowel_eq_choonpu)
      .field("haEqWa", &WebDemoPronCompareOptions::ha_eq_wa)
      .field("heEqE", &WebDemoPronCompareOptions::he_eq_e)
      .field("woEqO", &WebDemoPronCompareOptions::wo_eq_o)
      .field("fineGrained", &WebDemoPronCompareOptions::fine_grained)
      .field("mergeTrivialSpans",
             &WebDemoPronCompareOptions::merge_trivial_spans)
      .field("isSemiotic", &WebDemoPronCompareOptions::is_semiotic);

  emscripten::value_object<WebDemoAlignedSpan>("WebDemoAlignedSpan")
      .field("text", &WebDemoAlignedSpan::text)
      .field("pronunciation", &WebDemoAlignedSpan::pronunciation)
      .field("isTrivial", &WebDemoAlignedSpan::is_trivial)
      .field("isForeignScript", &WebDemoAlignedSpan::is_foreign_script);

  emscripten::register_vector<WebDemoAlignedSpan>("VectorAlignedSpan");
  emscripten::register_vector<std::string>("VectorString");

  emscripten::class_<AlignedByteBuffer>("AlignedByteBuffer")
      .constructor<>()
      .function("reserve", &AlignedByteBuffer::Reserve)
      .function(
          "appendChunkPtr",
          +[](AlignedByteBuffer& buf, uintptr_t ptr, size_t len) -> bool {
            return buf.Append(
                reinterpret_cast<const uint8_t*>(ptr), len,
                StreamingXzDecompressor::kDefaultMaxDecompressedBytes);
          })
      .function("size", &AlignedByteBuffer::size);

  emscripten::class_<StreamingXzDecompressor>("StreamingXzDecompressor")
      .constructor<>()
      .function(
          "feedChunkPtr",
          +[](StreamingXzDecompressor& dec, uintptr_t ptr,
              size_t len) -> absl::Status {
            return dec.FeedChunk(
                absl::string_view(reinterpret_cast<const char*>(ptr), len));
          });

  emscripten::class_<MecariWebDemoEngine>("MecariWebDemoEngine")
      .constructor<>()
      .function(
          "loadModelFromDecompressor",
          +[](MecariWebDemoEngine& engine, const std::string& model_id,
              StreamingXzDecompressor& dec) -> absl::Status {
            if (absl::Status s = EnsureIcuDataInitialized(); !s.ok()) {
              return s;
            }
            return engine.LoadModelFromDecompressor(model_id, dec);
          })
      .function(
          "loadModelFromBuffer",
          +[](MecariWebDemoEngine& engine, const std::string& model_id,
              AlignedByteBuffer& buf) -> absl::Status {
            if (absl::Status s = EnsureIcuDataInitialized(); !s.ok()) {
              return s;
            }
            return engine.LoadModelFromBuffer(model_id, buf);
          })
      .function(
          "loadPronAlignerFromBuffer",
          +[](MecariWebDemoEngine& engine,
              AlignedByteBuffer& buf) -> absl::Status {
            if (absl::Status s = EnsureIcuDataInitialized(); !s.ok()) {
              return s;
            }
            return engine.LoadPronAlignerFromBuffer(buf);
          })
      .function(
          "loadPronAlignerBytesPtr",
          +[](MecariWebDemoEngine& engine, uintptr_t ptr,
              size_t len) -> absl::Status {
            if (absl::Status s = EnsureIcuDataInitialized(); !s.ok()) {
              return s;
            }
            return engine.LoadPronAlignerBytes(
                absl::string_view(reinterpret_cast<const char*>(ptr), len));
          })
      .function(
          "hasModel",
          +[](const MecariWebDemoEngine& engine, const std::string& model_id) {
            return engine.HasModel(model_id);
          })
      .function("hasPronAligner", &MecariWebDemoEngine::HasPronAligner)
      .function(
          "analyze",
          +[](const MecariWebDemoEngine& engine, const std::string& model_id,
              const std::string& raw_input)
              -> absl::StatusOr<WebDemoAnalysisResult> {
            if (absl::Status s = EnsureIcuDataInitialized(); !s.ok()) {
              return s;
            }
            return engine.Analyze(model_id, raw_input, /*is_mcorpus=*/false);
          })
      .function(
          "analyze",
          +[](const MecariWebDemoEngine& engine, const std::string& model_id,
              const std::string& raw_input,
              bool is_mcorpus) -> absl::StatusOr<WebDemoAnalysisResult> {
            if (absl::Status s = EnsureIcuDataInitialized(); !s.ok()) {
              return s;
            }
            return engine.Analyze(model_id, raw_input, is_mcorpus);
          })
      .function(
          "alignPronunciation",
          +[](const MecariWebDemoEngine& engine, const std::string& surface,
              const std::string& pronunciation,
              const WebDemoPronCompareOptions& options) {
            return engine.AlignPronunciation(surface, pronunciation, options);
          })
      .function(
          "alignTokenPronunciation",
          +[](const MecariWebDemoEngine& engine, const std::string& raw_input,
              const icu::Edits& normalization_edits, uint32_t orig_byte_begin,
              uint32_t orig_byte_end, const std::string& normalized_surface,
              uint32_t norm_byte_begin, const std::string& pronunciation,
              const WebDemoPronCompareOptions& options) {
            return engine.AlignTokenPronunciation(
                raw_input, normalization_edits, orig_byte_begin, orig_byte_end,
                normalized_surface, norm_byte_begin, pronunciation, options);
          })
      .class_function(
          "splitIntoMorasForRuby",
          +[](const std::string& pron) {
            return MecariWebDemoEngine::SplitIntoMorasForRuby(pron);
          })
      .class_function(
          "countMoras",
          +[](const std::string& pron) -> uint32_t {
            return static_cast<uint32_t>(MecariWebDemoEngine::CountMoras(pron));
          })
      .class_function(
          "isSpecialPronunciation",
          +[](const std::string& pron) {
            return MecariWebDemoEngine::IsSpecialPronunciation(pron);
          })
      .class_function(
          "toKatakana", +[](const std::string& pron) {
            return MecariWebDemoEngine::ToKatakana(pron);
          });
}
