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

#include "mecari/xz_decompress.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "lzma.h"

namespace mecari {

namespace {

constexpr std::size_t kMaxPreReserveBytes = 512ULL * 1024 * 1024;
constexpr std::uint64_t kMaxIndexDecodeMemlimitBytes = 16ULL * 1024 * 1024;

template <typename Container>
void ReserveAdditional(Container& out, std::size_t extra) {
  const std::size_t capped = std::min(extra, kMaxPreReserveBytes);
  if (capped <= out.max_size() - out.size()) {
    out.reserve(out.size() + capped);
  }
}

// Best-effort lookup of the uncompressed size from the trailing XZ stream
// footer/index so callers can pre-reserve output capacity and avoid doubling
// reallocations. Returns std::nullopt on malformed, huge, or non-standard
// inputs so `lzma_stream_decoder` handles validation normally.
std::optional<std::size_t> TryGetXzUncompressedSize(
    absl::string_view compressed) {
  if (compressed.size() < 2 * LZMA_STREAM_HEADER_SIZE) {
    return std::nullopt;
  }
  const std::optional<std::size_t> backward = TryGetXzIndexSizeFromFooter(
      compressed.substr(compressed.size() - LZMA_STREAM_HEADER_SIZE));
  if (!backward.has_value() ||
      *backward > compressed.size() - LZMA_STREAM_HEADER_SIZE) {
    return std::nullopt;
  }
  const std::size_t index_offset =
      compressed.size() - LZMA_STREAM_HEADER_SIZE - *backward;
  return TryGetXzUncompressedSizeFromIndex(
      compressed.substr(index_offset, *backward));
}

template <typename AppendToOutputFn>
absl::Status XzDecompressFromBuffer(absl::string_view compressed,
                                    std::size_t buffer_size,
                                    AppendToOutputFn append_to_output_fn) {
  if (buffer_size == 0) {
    return absl::InvalidArgumentError("buffer_size must be > 0.");
  }
  lzma_stream strm = LZMA_STREAM_INIT;
  std::vector<std::uint8_t> out_buf(buffer_size);

  strm.next_in = reinterpret_cast<const std::uint8_t*>(compressed.data());
  strm.avail_in = compressed.size();
  strm.next_out = out_buf.data();
  strm.avail_out = buffer_size;

  lzma_ret ret = lzma_stream_decoder(&strm, UINT64_MAX, LZMA_CONCATENATED);
  if (ret != LZMA_OK) {
    lzma_end(&strm);
    return absl::UnknownError("lzma_stream_decoder error");
  }

  while (true) {
    ret = lzma_code(&strm, LZMA_FINISH);

    if (strm.avail_out == 0 || ret != LZMA_OK) {
      const std::size_t write_size = buffer_size - strm.avail_out;
      if (write_size > 0) {
        append_to_output_fn(out_buf.data(), write_size);
      }
      strm.next_out = out_buf.data();
      strm.avail_out = buffer_size;
    }

    if (ret != LZMA_OK) {
      lzma_end(&strm);
      if (ret != LZMA_STREAM_END) {
        return absl::UnknownError(
            "Decompression failed (end of stream not reached)");
      }
      return absl::OkStatus();
    }
  }
}

template <typename AppendToOutputFn>
absl::Status XzDecompressFromStream(XzReadChunkFn read_chunk,
                                    std::size_t buffer_size,
                                    AppendToOutputFn append_to_output_fn) {
  if (buffer_size == 0) {
    return absl::InvalidArgumentError("buffer_size must be > 0.");
  }
  lzma_stream strm = LZMA_STREAM_INIT;

  std::vector<std::uint8_t> in_buf(buffer_size);
  std::vector<std::uint8_t> out_buf(buffer_size);

  strm.avail_in = 0;
  strm.next_in = in_buf.data();
  strm.avail_out = buffer_size;
  strm.next_out = out_buf.data();

  lzma_ret ret = lzma_stream_decoder(&strm, UINT64_MAX, LZMA_CONCATENATED);
  if (ret != LZMA_OK) {
    lzma_end(&strm);
    return absl::UnknownError("lzma_stream_decoder error");
  }

  bool eof = false;
  while (true) {
    if (strm.avail_in == 0 && !eof) {
      absl::StatusOr<std::size_t> read_size =
          read_chunk(in_buf.data(), buffer_size);
      if (!read_size.ok()) {
        lzma_end(&strm);
        return read_size.status();
      }
      if (*read_size > buffer_size) {
        lzma_end(&strm);
        return absl::InternalError(
            "XZ read_chunk callback returned more bytes than buffer_size.");
      }
      strm.next_in = in_buf.data();
      strm.avail_in = *read_size;
      if (*read_size == 0) {
        eof = true;
      }
    }

    ret = lzma_code(&strm, eof ? LZMA_FINISH : LZMA_RUN);

    if (strm.avail_out == 0 || ret != LZMA_OK) {
      const std::size_t write_size = buffer_size - strm.avail_out;
      if (write_size > 0) {
        append_to_output_fn(out_buf.data(), write_size);
      }
      strm.next_out = out_buf.data();
      strm.avail_out = buffer_size;
    }

    if (ret != LZMA_OK) {
      lzma_end(&strm);
      if (ret != LZMA_STREAM_END) {
        return absl::UnknownError(
            "Decompression failed (end of stream not reached)");
      }
      return absl::OkStatus();
    }
  }
}

}  // namespace

std::optional<std::size_t> TryGetXzIndexSizeFromFooter(
    absl::string_view footer) {
  static_assert(kXzStreamFooterSize == LZMA_STREAM_HEADER_SIZE);
  if (footer.size() != LZMA_STREAM_HEADER_SIZE) {
    return std::nullopt;
  }
  lzma_stream_flags footer_flags;
  if (lzma_stream_footer_decode(
          &footer_flags,
          reinterpret_cast<const std::uint8_t*>(footer.data())) != LZMA_OK) {
    return std::nullopt;
  }
  if (footer_flags.backward_size > std::numeric_limits<std::size_t>::max()) {
    return std::nullopt;
  }
  return static_cast<std::size_t>(footer_flags.backward_size);
}

std::optional<std::size_t> TryGetXzUncompressedSizeFromIndex(
    absl::string_view index_bytes) {
  if (index_bytes.empty()) {
    return std::nullopt;
  }
  lzma_index* index = nullptr;
  std::uint64_t memlimit = kMaxIndexDecodeMemlimitBytes;
  std::size_t in_pos = 0;
  if (lzma_index_buffer_decode(
          &index, &memlimit, /*allocator=*/nullptr,
          reinterpret_cast<const std::uint8_t*>(index_bytes.data()), &in_pos,
          index_bytes.size()) != LZMA_OK ||
      index == nullptr) {
    return std::nullopt;
  }
  const std::uint64_t total_size = lzma_index_uncompressed_size(index);
  lzma_index_end(index, /*allocator=*/nullptr);
  if (in_pos != index_bytes.size() || total_size > kMaxPreReserveBytes) {
    return std::nullopt;
  }
  return static_cast<std::size_t>(total_size);
}

absl::Status XzDecompress(absl::string_view compressed,
                          std::string* decompressed, std::size_t buffer_size) {
  if (const std::optional<std::size_t> expected =
          TryGetXzUncompressedSize(compressed);
      expected.has_value()) {
    ReserveAdditional(*decompressed, *expected);
  }
  return XzDecompressFromBuffer(
      compressed, buffer_size,
      [decompressed](std::uint8_t* data, std::size_t size) {
        decompressed->append(reinterpret_cast<char*>(data), size);
      });
}

absl::Status XzDecompress(absl::string_view compressed,
                          std::vector<std::uint8_t>* decompressed,
                          std::size_t buffer_size) {
  if (const std::optional<std::size_t> expected =
          TryGetXzUncompressedSize(compressed);
      expected.has_value()) {
    ReserveAdditional(*decompressed, *expected);
  }
  return XzDecompressFromBuffer(
      compressed, buffer_size,
      [decompressed](std::uint8_t* data, std::size_t size) {
        decompressed->insert(decompressed->end(), data, data + size);
      });
}

absl::Status XzDecompressStream(
    XzReadChunkFn read_chunk, std::string& decompressed,
    std::optional<std::size_t> expected_uncompressed_size,
    std::size_t buffer_size) {
  if (expected_uncompressed_size.has_value()) {
    ReserveAdditional(decompressed, *expected_uncompressed_size);
  }
  return XzDecompressFromStream(
      read_chunk, buffer_size,
      [&decompressed](std::uint8_t* data, std::size_t size) {
        decompressed.append(reinterpret_cast<char*>(data), size);
      });
}

absl::Status XzDecompressStream(
    XzReadChunkFn read_chunk, std::vector<std::uint8_t>& decompressed,
    std::optional<std::size_t> expected_uncompressed_size,
    std::size_t buffer_size) {
  if (expected_uncompressed_size.has_value()) {
    ReserveAdditional(decompressed, *expected_uncompressed_size);
  }
  return XzDecompressFromStream(
      read_chunk, buffer_size,
      [&decompressed](std::uint8_t* data, std::size_t size) {
        decompressed.insert(decompressed.end(), data, data + size);
      });
}

}  // namespace mecari
