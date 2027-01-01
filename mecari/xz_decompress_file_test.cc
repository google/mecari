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

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/status/statusor.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "mecari/filesystem.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"

namespace mecari {
namespace {

using ::absl_testing::StatusIs;

constexpr std::uint8_t kCompressedTest[] = {
    253, 55,  122, 88,  90,  0,   0,   4,   230, 214, 180, 70, 2,   0,   33,
    1,   22,  0,   0,   0,   116, 47,  229, 163, 1,   0,   3,  116, 101, 115,
    116, 0,   165, 117, 12,  193, 167, 253, 21,  250, 0,   1,  28,  4,   111,
    44,  156, 193, 31,  182, 243, 125, 1,   0,   0,   0,   0,  4,   89,  90};

// Simulates a non-seekable input stream (Size() == nullopt, Seek() == false).
class NonSeekableReadableFile : public filesystem::ReadableFile {
 public:
  explicit NonSeekableReadableFile(std::string data) : data_(std::move(data)) {}

  absl::StatusOr<bool> ReadLine(std::string&) override { return false; }
  absl::Status ReadAll(std::string&) override {
    return absl::UnimplementedError("ReadAll is not supported.");
  }
  absl::Status ReadAll(std::vector<std::uint8_t>&) override {
    return absl::UnimplementedError("ReadAll is not supported.");
  }

  absl::StatusOr<std::size_t> Read(std::uint8_t* buf,
                                   std::size_t max_bytes) override {
    if (pos_ >= data_.size() || max_bytes == 0) return 0;
    const std::size_t n =
        std::min<std::size_t>({max_bytes, 5u, data_.size() - pos_});
    std::memcpy(buf, data_.data() + pos_, n);
    pos_ += n;
    return n;
  }

 private:
  std::string data_;
  std::size_t pos_ = 0;
};

TEST(XzDecompressFileTest, DecompressesFromDiskAndVectorOutput) {
  const absl::string_view single(reinterpret_cast<const char*>(kCompressedTest),
                                 sizeof(kCompressedTest));
  const std::string concatenated = std::string(single) + std::string(single);
  const std::string path =
      absl::StrCat(::testing::TempDir(), "/stream_test.xz");
  ABSL_ASSERT_OK(
      filesystem::SetContents(path, concatenated, /*is_binary=*/true));

  std::string out;
  ABSL_ASSERT_OK(XzDecompressFile(path, out, /*buffer_size=*/13));
  EXPECT_EQ(out, "testtest");

  std::vector<std::uint8_t> bytes;
  ABSL_ASSERT_OK(XzDecompressFile(path, bytes, /*buffer_size=*/13));
  EXPECT_EQ(std::string(bytes.begin(), bytes.end()), "testtest");
}

TEST(XzDecompressFileTest, DecompressesNonSeekableFile) {
  const std::string compressed(reinterpret_cast<const char*>(kCompressedTest),
                               sizeof(kCompressedTest));
  NonSeekableReadableFile stream(compressed);
  std::string out;
  ABSL_ASSERT_OK(XzDecompressFile(stream, out, /*buffer_size=*/9));
  EXPECT_EQ(out, "test");
}

TEST(XzDecompressFileTest, DecompressesStreamWithTrailingPadding) {
  std::string padded(reinterpret_cast<const char*>(kCompressedTest),
                     sizeof(kCompressedTest));
  // Valid XZ stream padding (multiple of 4 NUL bytes) causes footer probe to
  // return std::nullopt while streaming decompression still succeeds.
  padded.append(4, '\0');
  const std::string path =
      absl::StrCat(::testing::TempDir(), "/padded_stream_test.xz");
  ABSL_ASSERT_OK(filesystem::SetContents(path, padded, /*is_binary=*/true));

  std::string out;
  ABSL_ASSERT_OK(XzDecompressFile(path, out, /*buffer_size=*/11));
  EXPECT_EQ(out, "test");
}

TEST(XzDecompressFileTest, RejectsMissingOrCorruptFile) {
  std::string out;
  EXPECT_THAT(
      XzDecompressFile(absl::StrCat(::testing::TempDir(), "/missing.xz"), out),
      StatusIs(absl::StatusCode::kNotFound));

  const std::string bad_path =
      absl::StrCat(::testing::TempDir(), "/corrupt.xz");
  ABSL_ASSERT_OK(filesystem::SetContents(bad_path, "not an xz stream",
                                         /*is_binary=*/true));
  EXPECT_FALSE(XzDecompressFile(bad_path, out).ok());
}

}  // namespace
}  // namespace mecari
