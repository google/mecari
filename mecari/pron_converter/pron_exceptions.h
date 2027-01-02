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

#ifndef MECARI_PRON_CONVERTER_PRON_EXCEPTIONS_H_
#define MECARI_PRON_CONVERTER_PRON_EXCEPTIONS_H_

#include <vector>

#include "mecari/pron_converter/pron_aligner.h"

namespace mecari {
namespace japanese_pron_converter {

enum class PronExceptionMode { kForHyojungoTts, kForTenji };

// Rewrites `alignment` with exception rules.
// `keep_as_is[i]` set true if the pron of alignment[i] should be kept.
// Matched entries may replace `second` with a static literal whose byte size
// differs from the original reading (for example, on fuzzy matches).
void RewriteAlignmentWithExceptions(
    mecari::japanese_pron_aligner::PronAlignment* alignment,
    std::vector<bool>* keep_as_is = nullptr,
    PronExceptionMode mode = PronExceptionMode::kForHyojungoTts);

}  // namespace japanese_pron_converter
}  // namespace mecari

#endif  // MECARI_PRON_CONVERTER_PRON_EXCEPTIONS_H_
