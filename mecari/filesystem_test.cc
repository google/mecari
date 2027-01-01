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

#include "mecari/filesystem.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/str_join.h"
#include "absl/strings/string_view.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "mecari/test.pb.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"

namespace mecari {
namespace {

using ::absl_testing::IsOkAndHolds;

TEST(FilesystemTest, DefaultFilesystemTest) {
  const std::vector<std::string> kData = {
      "This"
      "is"
      "a"
      "test"};

  {
    ABSL_ASSERT_OK_AND_ASSIGN(
        auto output, filesystem::NewWritableFile(
                         absl::StrCat(::testing::TempDir(), "/test_file")));
    for (std::size_t i = 0; i < kData.size(); ++i) {
      ABSL_EXPECT_OK(output->WriteLine(kData[i]));
    }
    ABSL_EXPECT_OK(output->Close());
  }

  {
    ABSL_ASSERT_OK_AND_ASSIGN(
        auto input, filesystem::NewReadableFile(
                        absl::StrCat(::testing::TempDir(), "/test_file")));
    std::string line;
    for (std::size_t i = 0; i < kData.size(); ++i) {
      EXPECT_THAT(input->ReadLine(line), IsOkAndHolds(true));
      EXPECT_EQ(kData[i], line);
    }
    EXPECT_THAT(input->ReadLine(line), IsOkAndHolds(false));
  }

  {
    ABSL_ASSERT_OK_AND_ASSIGN(
        auto input, filesystem::NewReadableFile(
                        absl::StrCat(::testing::TempDir(), "/test_file")));
    std::string buf;
    ABSL_EXPECT_OK(input->ReadAll(buf));
    EXPECT_EQ(buf, absl::StrJoin(kData, "\n") + "\n");
  }
}

TEST(FilesystemTest, ReadAllHandlesEmptyBinaryAndPartialReads) {
  const std::string empty_path = absl::StrCat(::testing::TempDir(), "/empty");
  ABSL_ASSERT_OK(filesystem::SetContents(empty_path, "", /*is_binary=*/true));
  {
    ABSL_ASSERT_OK_AND_ASSIGN(auto input, filesystem::NewReadableFile(
                                              empty_path, /*is_binary=*/true));
    std::string buf = "stale";
    ABSL_EXPECT_OK(input->ReadAll(buf));
    EXPECT_TRUE(buf.empty());
  }

  const std::string bin_path = absl::StrCat(::testing::TempDir(), "/binary");
  std::string payload(128 * 1024, '\0');
  for (std::size_t i = 0; i < payload.size(); ++i) {
    payload[i] = static_cast<char>(i & 0xff);
  }
  ABSL_ASSERT_OK(
      filesystem::SetContents(bin_path, payload, /*is_binary=*/true));
  {
    ABSL_ASSERT_OK_AND_ASSIGN(
        auto input, filesystem::NewReadableFile(bin_path, /*is_binary=*/true));
    std::string buf;
    ABSL_EXPECT_OK(input->ReadAll(buf));
    EXPECT_EQ(buf, payload);
  }
  {
    ABSL_ASSERT_OK_AND_ASSIGN(
        auto input, filesystem::NewReadableFile(bin_path, /*is_binary=*/true));
    std::vector<std::uint8_t> bytes;
    ABSL_EXPECT_OK(input->ReadAll(bytes));
    EXPECT_EQ(bytes.size(), payload.size());
    EXPECT_EQ(std::string(bytes.begin(), bytes.end()), payload);
  }

  const std::string lines_path = absl::StrCat(::testing::TempDir(), "/lines");
  ABSL_ASSERT_OK(filesystem::SetContents(lines_path, "first\nsecond\nthird\n"));
  {
    ABSL_ASSERT_OK_AND_ASSIGN(auto input,
                              filesystem::NewReadableFile(lines_path));
    std::string first_line;
    EXPECT_THAT(input->ReadLine(first_line), IsOkAndHolds(true));
    EXPECT_EQ(first_line, "first");
    std::string rest;
    ABSL_EXPECT_OK(input->ReadAll(rest));
    EXPECT_EQ(rest, "second\nthird\n");
  }
}

TEST(FilesystemTest, ReadSizeAndSeek) {
  const std::string path = absl::StrCat(::testing::TempDir(), "/seek_read.bin");
  const std::string payload = "0123456789abcdef";
  ABSL_ASSERT_OK(filesystem::SetContents(path, payload, /*is_binary=*/true));

  auto verify = [&](filesystem::ReadableFile& file) {
    EXPECT_EQ(file.Size(), payload.size());
    std::uint8_t buf[5];
    ABSL_ASSERT_OK_AND_ASSIGN(std::size_t n1, file.Read(buf, sizeof(buf)));
    EXPECT_EQ(n1, 5u);
    EXPECT_EQ(std::string(reinterpret_cast<char*>(buf), n1), "01234");

    EXPECT_TRUE(file.Seek(10));
    ABSL_ASSERT_OK_AND_ASSIGN(std::size_t n2, file.Read(buf, sizeof(buf)));
    EXPECT_EQ(n2, 5u);
    EXPECT_EQ(std::string(reinterpret_cast<char*>(buf), n2), "abcde");

    ABSL_ASSERT_OK_AND_ASSIGN(std::size_t n3, file.Read(buf, sizeof(buf)));
    EXPECT_EQ(n3, 1u);
    EXPECT_EQ(buf[0], 'f');

    ABSL_ASSERT_OK_AND_ASSIGN(std::size_t eof, file.Read(buf, sizeof(buf)));
    EXPECT_EQ(eof, 0u);

    // Seeking back to start after EOF works cleanly.
    EXPECT_TRUE(file.Seek(0));
    EXPECT_EQ(file.Size(), payload.size());
    ABSL_ASSERT_OK_AND_ASSIGN(std::size_t zero_read, file.Read(buf, 0));
    EXPECT_EQ(zero_read, 0u);
    ABSL_ASSERT_OK_AND_ASSIGN(std::size_t n4, file.Read(buf, 3));
    EXPECT_EQ(n4, 3u);
    EXPECT_EQ(std::string(reinterpret_cast<char*>(buf), n4), "012");
  };

  ABSL_ASSERT_OK_AND_ASSIGN(
      auto disk_file, filesystem::NewReadableFile(path, /*is_binary=*/true));
  verify(*disk_file);

  auto str_file = filesystem::ReadableFileFromString(payload);
  verify(*str_file);
  EXPECT_FALSE(str_file->Seek(payload.size() + 1));

  // Missing file and directory fail at open time.
  EXPECT_FALSE(
      filesystem::NewReadableFile(
          absl::StrCat(::testing::TempDir(), "/definitely_missing_file.bin"),
          /*is_binary=*/true)
          .ok());
  EXPECT_FALSE(
      filesystem::NewReadableFile(::testing::TempDir(), /*is_binary=*/true)
          .ok());
  EXPECT_FALSE(filesystem::NewWritableFile(
                   absl::StrCat(::testing::TempDir(), "/no_such_dir/out.txt"))
                   .ok());
}

TEST(FilesystemTest, SetGetContentsTest) {
  absl::string_view str = "This is a test.";
  const auto filename = absl::StrCat(::testing::TempDir(), "/test_file2");

  std::string input;
  ABSL_EXPECT_OK(filesystem::SetContents(filename, str));
  ABSL_EXPECT_OK(filesystem::GetContents(filename, &input));
  EXPECT_EQ(input, str);
}

TEST(FilesystemTest, GetTextProtoTest) {
  const auto filename = absl::StrCat(::testing::TempDir(), "/test.textproto");
  ABSL_EXPECT_OK(filesystem::SetContents(filename, R"(str: "hello")"));
  {
    TestProto test_proto;
    ABSL_ASSERT_OK(filesystem::GetTextProto(filename, &test_proto));
    EXPECT_EQ(test_proto.str(), "hello");
  }
  {
    ABSL_ASSERT_OK_AND_ASSIGN(const auto test_proto,
                              filesystem::GetTextProto<TestProto>(filename));
    EXPECT_EQ(test_proto.str(), "hello");
  }
}

TEST(FilesystemTest, GetBinaryProtoTest) {
  const auto filename = absl::StrCat(::testing::TempDir(), "/test.pb");
  TestProto test_proto;
  test_proto.set_str("hello");
  ABSL_EXPECT_OK(
      filesystem::SetContents(filename, test_proto.SerializeAsString()));
  {
    TestProto test_proto;
    ABSL_ASSERT_OK(filesystem::GetBinaryProto(filename, &test_proto));
    EXPECT_EQ(test_proto.str(), "hello");
  }
  {
    ABSL_ASSERT_OK_AND_ASSIGN(const auto test_proto,
                              filesystem::GetBinaryProto<TestProto>(filename));
    EXPECT_EQ(test_proto.str(), "hello");
  }
}

TEST(FilesystemTest, ExistsTest) {
  const std::string path = absl::StrCat(::testing::TempDir(), "/test.txt");
  ABSL_ASSERT_OK(filesystem::SetContents(path, "\n"));
  EXPECT_THAT(filesystem::Exists(path), IsOkAndHolds(true));
  EXPECT_THAT(
      filesystem::Exists(absl::StrCat(::testing::TempDir(), "/does-not-exist")),
      absl_testing::IsOkAndHolds(false));
}

TEST(FilesystemTest, DeleteTest) {
  const std::string path =
      absl::StrCat(::testing::TempDir(), "/delete-test.txt");
  ABSL_ASSERT_OK(filesystem::SetContents(path, "\n"));
  ABSL_EXPECT_OK(filesystem::Delete(path));
  EXPECT_THAT(filesystem::Exists(path), absl_testing::IsOkAndHolds(false));
}

TEST(FilesystemTest, CloseRejectsFurtherWritesAndDoubleClose) {
  const std::string path = absl::StrCat(::testing::TempDir(), "/closed.txt");
  ABSL_ASSERT_OK_AND_ASSIGN(auto output, filesystem::NewWritableFile(path));
  ABSL_EXPECT_OK(output->Write("hello"));
  ABSL_EXPECT_OK(output->Close());
  EXPECT_EQ(output->Close().code(), absl::StatusCode::kFailedPrecondition);
  EXPECT_EQ(output->Write("more").code(),
            absl::StatusCode::kFailedPrecondition);
  EXPECT_EQ(output->WriteLine("y").code(),
            absl::StatusCode::kFailedPrecondition);
  const std::vector<std::uint8_t> bytes = {'x'};
  EXPECT_EQ(output->Write(bytes).code(), absl::StatusCode::kFailedPrecondition);

  std::string contents;
  ABSL_ASSERT_OK(filesystem::GetContents(path, &contents));
  EXPECT_EQ(contents, "hello");
}

TEST(FilesystemTest, ReadLineReturnsFalseAtEofWithoutTrailingNewline) {
  const std::string path = absl::StrCat(::testing::TempDir(), "/eof.txt");
  ABSL_ASSERT_OK(filesystem::SetContents(path, "only"));
  ABSL_ASSERT_OK_AND_ASSIGN(auto input, filesystem::NewReadableFile(path));
  std::string line;
  EXPECT_THAT(input->ReadLine(line), IsOkAndHolds(true));
  EXPECT_EQ(line, "only");
  EXPECT_THAT(input->ReadLine(line), IsOkAndHolds(false));
}

TEST(FilesystemTest, ReadAllClearsOutputAndHandlesSeekPastEof) {
  const std::string path =
      absl::StrCat(::testing::TempDir(), "/seek_past_eof.txt");
  ABSL_ASSERT_OK(filesystem::SetContents(path, "abc", /*is_binary=*/true));
  ABSL_ASSERT_OK_AND_ASSIGN(
      auto input, filesystem::NewReadableFile(path, /*is_binary=*/true));

  std::string text = "stale";
  ABSL_EXPECT_OK(input->ReadAll(text));
  EXPECT_EQ(text, "abc");

  ASSERT_TRUE(input->Seek(100));
  text = "stale";
  ABSL_EXPECT_OK(input->ReadAll(text));
  EXPECT_TRUE(text.empty());

  ASSERT_TRUE(input->Seek(100));
  std::vector<std::uint8_t> bytes = {'x'};
  ABSL_EXPECT_OK(input->ReadAll(bytes));
  EXPECT_TRUE(bytes.empty());

  const std::string empty_path =
      absl::StrCat(::testing::TempDir(), "/empty_read_all.txt");
  ABSL_ASSERT_OK(filesystem::SetContents(empty_path, "", /*is_binary=*/true));
  ABSL_ASSERT_OK_AND_ASSIGN(
      auto empty_input,
      filesystem::NewReadableFile(empty_path, /*is_binary=*/true));
  text = "stale";
  ABSL_EXPECT_OK(empty_input->ReadAll(text));
  EXPECT_TRUE(text.empty());
}

TEST(FilesystemTest, RejectsEmbeddedNulAndAllowsEmptySpan) {
  const std::string with_nul = absl::StrCat(::testing::TempDir(), "/file",
                                            absl::string_view("\0", 1), ".txt");
  EXPECT_EQ(filesystem::NewReadableFile(with_nul).status().code(),
            absl::StatusCode::kInvalidArgument);
  EXPECT_EQ(filesystem::NewWritableFile(with_nul).status().code(),
            absl::StatusCode::kInvalidArgument);

  constexpr char kStdinNul[] = "/dev/stdin\0extra";
  EXPECT_EQ(filesystem::NewReadableFile(absl::string_view(kStdinNul, 16))
                .status()
                .code(),
            absl::StatusCode::kInvalidArgument);

  constexpr char kStdoutNul[] = "/dev/stdout\0extra";
  EXPECT_EQ(filesystem::NewWritableFile(absl::string_view(kStdoutNul, 17))
                .status()
                .code(),
            absl::StatusCode::kInvalidArgument);

  const std::string empty_span_path =
      absl::StrCat(::testing::TempDir(), "/empty_span.bin");
  ABSL_EXPECT_OK(
      filesystem::SetContents(empty_span_path, std::vector<std::uint8_t>{}));
  std::vector<std::uint8_t> out;
  ABSL_EXPECT_OK(filesystem::GetContents(empty_span_path, &out));
  EXPECT_TRUE(out.empty());
}

TEST(FilesystemTest, LegacyCompatibilityShims) {
  const std::string path = absl::StrCat(::testing::TempDir(), "/legacy.txt");
  ABSL_ASSERT_OK_AND_ASSIGN(auto output,
                            filesystem::NewWritableFileAsStatusOr(path));
  EXPECT_TRUE(output->WriteString("first\nsecond\n"));
  ABSL_EXPECT_OK(output->status());
  ABSL_EXPECT_OK(output->Close());
  EXPECT_FALSE(output->WriteString("after_close"));
  EXPECT_EQ(output->status().code(), absl::StatusCode::kFailedPrecondition);

  ABSL_ASSERT_OK_AND_ASSIGN(auto input,
                            filesystem::NewReadableFileAsStatusOr(path));
  std::string line;
  EXPECT_TRUE(input->ReadLine(&line));
  EXPECT_EQ(line, "first");
  EXPECT_TRUE(input->ReadLine(&line));
  EXPECT_EQ(line, "second");
  EXPECT_FALSE(input->ReadLine(&line));
  ABSL_EXPECT_OK(input->status());
}

#ifdef __linux__
TEST(FilesystemTest, WriteAndCloseReturnErrorsOnDevFull) {
  auto small_or = filesystem::NewWritableFile("/dev/full", /*is_binary=*/true);
  if (!small_or.ok()) {
    GTEST_SKIP() << "/dev/full unavailable: " << small_or.status();
  }
  const absl::Status write_status = (*small_or)->Write("hello");
  const absl::Status close_status = (*small_or)->Close();
  EXPECT_TRUE(!write_status.ok() || !close_status.ok());

  const std::string large_payload(1024 * 1024, 'a');
  {
    ABSL_ASSERT_OK_AND_ASSIGN(auto large, filesystem::NewWritableFile(
                                              "/dev/full", /*is_binary=*/true));
    if (large->Write(large_payload).ok()) {
      // Some backends defer reporting ferror() until Close().
      EXPECT_FALSE(large->Close().ok());
    }
    // When Write() fails, skipping Close() must not abort on destruction.
  }

  EXPECT_FALSE(
      filesystem::SetContents("/dev/full", "hello", /*is_binary=*/true).ok());
  EXPECT_FALSE(
      filesystem::SetContents("/dev/full", large_payload, /*is_binary=*/true)
          .ok());
  const std::vector<std::uint8_t> bytes = {1, 2, 3};
  EXPECT_FALSE(filesystem::SetContents("/dev/full", bytes).ok());
}

TEST(FilesystemTest, ReadErrorsAreReturnedDirectly) {
  auto input_or =
      filesystem::NewReadableFile("/proc/self/mem", /*is_binary=*/true);
  if (!input_or.ok()) {
    GTEST_SKIP() << "/proc/self/mem unavailable: " << input_or.status();
  }
  std::string line = "stale";
  EXPECT_FALSE((*input_or)->ReadLine(line).ok());
  EXPECT_TRUE(line.empty());

  ABSL_ASSERT_OK_AND_ASSIGN(
      auto input_read,
      filesystem::NewReadableFile("/proc/self/mem", /*is_binary=*/true));
  std::uint8_t buf[16];
  EXPECT_FALSE(input_read->Read(buf, sizeof(buf)).ok());
}
#endif  // __linux__

}  // namespace
}  // namespace mecari
