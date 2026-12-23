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
#include <cstring>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"

namespace mecari {
namespace {

using ::absl_testing::StatusIs;

TEST(XzDecompressTest, BasicTest) {
  constexpr std::uint8_t kCompressed[] = {
      253, 55,  122, 88,  90,  0,   0,   4,   230, 214, 180, 70, 2,   0,   33,
      1,   22,  0,   0,   0,   116, 47,  229, 163, 1,   0,   3,  116, 101, 115,
      116, 0,   165, 117, 12,  193, 167, 253, 21,  250, 0,   1,  28,  4,   111,
      44,  156, 193, 31,  182, 243, 125, 1,   0,   0,   0,   0,  4,   89,  90};
  constexpr char kExpectedDecompressed[] = "test";

  std::string decompressed;
  ABSL_EXPECT_OK(XzDecompress(
      absl::string_view(reinterpret_cast<const char*>(kCompressed),
                        std::size(kCompressed) * sizeof(kCompressed[0])),
      &decompressed));
  EXPECT_EQ(decompressed, kExpectedDecompressed);
}

TEST(XzDecompressTest, ConcatenatedStreamsAndVectorOutput) {
  constexpr std::uint8_t kCompressed[] = {
      253, 55,  122, 88,  90,  0,   0,   4,   230, 214, 180, 70, 2,   0,   33,
      1,   22,  0,   0,   0,   116, 47,  229, 163, 1,   0,   3,  116, 101, 115,
      116, 0,   165, 117, 12,  193, 167, 253, 21,  250, 0,   1,  28,  4,   111,
      44,  156, 193, 31,  182, 243, 125, 1,   0,   0,   0,   0,  4,   89,  90};
  const absl::string_view single(reinterpret_cast<const char*>(kCompressed),
                                 sizeof(kCompressed));
  const std::string concatenated = std::string(single) + std::string(single);

  std::string decompressed;
  ABSL_EXPECT_OK(XzDecompress(concatenated, &decompressed));
  EXPECT_EQ(decompressed, "testtest");

  std::vector<std::uint8_t> bytes;
  ABSL_EXPECT_OK(XzDecompress(concatenated, &bytes));
  EXPECT_EQ(std::string(bytes.begin(), bytes.end()), "testtest");
}

TEST(XzDecompressTest, StreamDecompressAndFooterProbe) {
  constexpr std::uint8_t kCompressed[] = {
      253, 55,  122, 88,  90,  0,   0,   4,   230, 214, 180, 70, 2,   0,   33,
      1,   22,  0,   0,   0,   116, 47,  229, 163, 1,   0,   3,  116, 101, 115,
      116, 0,   165, 117, 12,  193, 167, 253, 21,  250, 0,   1,  28,  4,   111,
      44,  156, 193, 31,  182, 243, 125, 1,   0,   0,   0,   0,  4,   89,  90};
  const absl::string_view single(reinterpret_cast<const char*>(kCompressed),
                                 sizeof(kCompressed));

  const std::optional<std::size_t> index_size =
      TryGetXzIndexSizeFromFooter(single.substr(single.size() - 12));
  ASSERT_TRUE(index_size.has_value());
  const std::optional<std::size_t> uncompressed_size =
      TryGetXzUncompressedSizeFromIndex(
          single.substr(single.size() - 12 - *index_size, *index_size));
  EXPECT_EQ(uncompressed_size, 4u);

  const std::string concatenated = std::string(single) + std::string(single);
  std::size_t pos = 0;
  std::string out;
  ABSL_ASSERT_OK(XzDecompressStream(
      [&](std::uint8_t* buf,
          std::size_t max_bytes) -> absl::StatusOr<std::size_t> {
        const std::size_t n =
            std::min<std::size_t>({max_bytes, 7u, concatenated.size() - pos});
        if (n > 0) {
          std::memcpy(buf, concatenated.data() + pos, n);
          pos += n;
        }
        return n;
      },
      out, /*expected_uncompressed_size=*/8u, /*buffer_size=*/11));
  EXPECT_EQ(out, "testtest");

  std::string err_out;
  EXPECT_THAT(
      XzDecompressStream(
          [](std::uint8_t*, std::size_t) -> absl::StatusOr<std::size_t> {
            return absl::DataLossError("read boom");
          },
          err_out),
      StatusIs(absl::StatusCode::kDataLoss));

  // Reject buffer_size == 0 and callbacks reporting more than buffer_size
  // bytes.
  EXPECT_THAT(XzDecompress(single, &err_out, /*buffer_size=*/0),
              StatusIs(absl::StatusCode::kInvalidArgument));
  EXPECT_THAT(XzDecompressStream(
                  [](std::uint8_t*,
                     std::size_t) -> absl::StatusOr<std::size_t> { return 0u; },
                  err_out, std::nullopt, /*buffer_size=*/0),
              StatusIs(absl::StatusCode::kInvalidArgument));
  EXPECT_THAT(XzDecompressStream(
                  [](std::uint8_t*, std::size_t max_bytes)
                      -> absl::StatusOr<std::size_t> { return max_bytes + 1; },
                  err_out, std::nullopt, /*buffer_size=*/16),
              StatusIs(absl::StatusCode::kInternal));

  // Malformed footer/index probes return std::nullopt cleanly.
  EXPECT_EQ(TryGetXzIndexSizeFromFooter("short"), std::nullopt);
  EXPECT_EQ(TryGetXzIndexSizeFromFooter("0123456789ab"), std::nullopt);
  EXPECT_EQ(TryGetXzUncompressedSizeFromIndex(""), std::nullopt);
  EXPECT_EQ(TryGetXzUncompressedSizeFromIndex("not-an-index"), std::nullopt);
  const std::string index_with_trailing_junk =
      std::string(
          single.substr(single.size() - 12 - *index_size, *index_size)) +
      "junk";
  EXPECT_EQ(TryGetXzUncompressedSizeFromIndex(index_with_trailing_junk),
            std::nullopt);
}

}  // namespace
}  // namespace mecari
