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

#include "mecari/xz_decompress_file.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "mecari/filesystem.h"
#include "mecari/xz_decompress.h"

namespace mecari {
namespace {

constexpr std::size_t kMaxIndexProbeBytes = 4ULL * 1024 * 1024;

bool ReadExact(filesystem::ReadableFile& file, std::string& out,
               std::size_t len) {
  out.resize(len);
  std::size_t total = 0;
  while (total < len) {
    absl::StatusOr<std::size_t> n = file.Read(
        reinterpret_cast<std::uint8_t*>(out.data() + total), len - total);
    if (!n.ok() || *n == 0) return false;
    total += *n;
  }
  return true;
}

// Best-effort probe of the trailing XZ footer/index on a seekable file to
// pre-reserve output capacity, then rewinds the file back to offset 0.
absl::StatusOr<std::optional<std::size_t>> ProbeUncompressedSizeAndRewind(
    filesystem::ReadableFile& file) {
  const std::optional<std::size_t> file_size = file.Size();
  if (!file_size.has_value() || *file_size < 2 * kXzStreamFooterSize) {
    return std::nullopt;
  }

  std::optional<std::size_t> expected;
  if (file.Seek(*file_size - kXzStreamFooterSize)) {
    std::string footer;
    if (ReadExact(file, footer, kXzStreamFooterSize)) {
      const std::optional<std::size_t> index_size =
          TryGetXzIndexSizeFromFooter(footer);
      if (index_size.has_value() &&
          *index_size <= *file_size - kXzStreamFooterSize &&
          *index_size <= kMaxIndexProbeBytes &&
          file.Seek(*file_size - kXzStreamFooterSize - *index_size)) {
        std::string index_bytes;
        if (ReadExact(file, index_bytes, *index_size)) {
          expected = TryGetXzUncompressedSizeFromIndex(index_bytes);
        }
      }
    }
    if (!file.Seek(0)) {
      return absl::InternalError(
          "Failed to rewind file after probing XZ uncompressed size.");
    }
  }
  return expected;
}

template <typename OutputContainer>
absl::Status XzDecompressFileImpl(filesystem::ReadableFile& file,
                                  OutputContainer& decompressed,
                                  std::size_t buffer_size) {
  ABSL_ASSIGN_OR_RETURN(const std::optional<std::size_t> expected,
                        ProbeUncompressedSizeAndRewind(file));
  return XzDecompressStream(
      [&file](std::uint8_t* buf, std::size_t max_bytes) {
        return file.Read(buf, max_bytes);
      },
      decompressed, expected, buffer_size);
}

}  // namespace

absl::Status XzDecompressFile(filesystem::ReadableFile& file,
                              std::string& decompressed,
                              std::size_t buffer_size) {
  return XzDecompressFileImpl(file, decompressed, buffer_size);
}

absl::Status XzDecompressFile(absl::string_view path, std::string& decompressed,
                              std::size_t buffer_size) {
  ABSL_ASSIGN_OR_RETURN(std::unique_ptr<filesystem::ReadableFile> file,
                        filesystem::NewReadableFile(path, /*is_binary=*/true));
  return XzDecompressFile(*file, decompressed, buffer_size);
}

absl::Status XzDecompressFile(filesystem::ReadableFile& file,
                              std::vector<std::uint8_t>& decompressed,
                              std::size_t buffer_size) {
  return XzDecompressFileImpl(file, decompressed, buffer_size);
}

absl::Status XzDecompressFile(absl::string_view path,
                              std::vector<std::uint8_t>& decompressed,
                              std::size_t buffer_size) {
  ABSL_ASSIGN_OR_RETURN(std::unique_ptr<filesystem::ReadableFile> file,
                        filesystem::NewReadableFile(path, /*is_binary=*/true));
  return XzDecompressFile(*file, decompressed, buffer_size);
}

}  // namespace mecari
