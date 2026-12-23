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

#ifndef MECARI_BAZEL_ICU_DATA_BUILDER_H_
#define MECARI_BAZEL_ICU_DATA_BUILDER_H_

#include <string>

#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"

namespace mecari::bazel_internal {

// Extracts the ICU data items required by Mecari and Subako NLP from one or
// more little-endian ICU `CmnD` v1.0 `.dat` archives and repacks them into a
// minimal 16-byte-aligned `CmnD` v1.0 archive suitable for
// `udata_setCommonData`.
absl::StatusOr<std::string> BuildFilteredIcuCommonData(
    absl::Span<const absl::string_view> dat_blobs);

// Compresses `data` into an `.xz` stream using liblzma (preset 6, CRC64).
absl::StatusOr<std::string> CompressIcuDataXz(absl::string_view data);

// Formats `bytes` as a C++ `.inc` snippet defining
// `inline constexpr unsigned char <symbol_name>[] = { ... };`.
std::string FormatCppByteArrayInc(absl::string_view symbol_name,
                                  absl::string_view bytes);

}  // namespace mecari::bazel_internal

#endif  // MECARI_BAZEL_ICU_DATA_BUILDER_H_
