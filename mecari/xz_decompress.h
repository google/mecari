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

#ifndef MECARI_XZ_DECOMPRESS_H_
#define MECARI_XZ_DECOMPRESS_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "absl/functional/function_ref.h"
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"

namespace mecari {

// Size in bytes of an XZ stream footer.
inline constexpr std::size_t kXzStreamFooterSize = 12;

// Callback supplying up to `max_bytes` of compressed input into `buf`.
// Returns the number of bytes written (0 signals EOF), or an error status.
using XzReadChunkFn = absl::FunctionRef<absl::StatusOr<std::size_t>(
    std::uint8_t* buf, std::size_t max_bytes)>;

// Best-effort parser for a 12-byte XZ stream footer returning the byte size of
// the preceding XZ index block, or std::nullopt if malformed.
std::optional<std::size_t> TryGetXzIndexSizeFromFooter(
    absl::string_view footer);

// Best-effort parser for an XZ stream index block returning the uncompressed
// byte size (capped to avoid unbounded pre-allocation on corrupt inputs).
std::optional<std::size_t> TryGetXzUncompressedSizeFromIndex(
    absl::string_view index_bytes);

absl::Status XzDecompress(absl::string_view compressed,
                          std::string* decompressed,
                          std::size_t buffer_size = 64 * 1024);

absl::Status XzDecompress(absl::string_view compressed,
                          std::vector<std::uint8_t>* decompressed,
                          std::size_t buffer_size = 64 * 1024);

absl::Status XzDecompressStream(
    XzReadChunkFn read_chunk, std::string& decompressed,
    std::optional<std::size_t> expected_uncompressed_size = std::nullopt,
    std::size_t buffer_size = 64 * 1024);

absl::Status XzDecompressStream(
    XzReadChunkFn read_chunk, std::vector<std::uint8_t>& decompressed,
    std::optional<std::size_t> expected_uncompressed_size = std::nullopt,
    std::size_t buffer_size = 64 * 1024);

}  // namespace mecari

#endif  // MECARI_XZ_DECOMPRESS_H_
