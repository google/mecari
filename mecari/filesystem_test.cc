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
#include <optional>
#include <string>
#include <vector>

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
    auto output = filesystem::NewWritableFile(
        absl::StrCat(::testing::TempDir(), "/test_file"));
    for (std::size_t i = 0; i < kData.size(); ++i) {
      output->WriteLine(kData[i]);
    }
  }

  {
    auto input = filesystem::NewReadableFile(
        absl::StrCat(::testing::TempDir(), "/test_file"));
    std::string line;
    for (std::size_t i = 0; i < kData.size(); ++i) {
      EXPECT_TRUE(input->ReadLine(&line));
      EXPECT_EQ(kData[i], line);
    }
    EXPECT_FALSE(input->ReadLine(&line));
  }

  {
    auto input = filesystem::NewReadableFile(
        absl::StrCat(::testing::TempDir(), "/test_file"));
    std::string buf;
    EXPECT_TRUE(input->ReadAll(&buf));
    EXPECT_EQ(buf, absl::StrJoin(kData, "\n") + "\n");
  }
}

TEST(FilesystemTest, ReadAllHandlesEmptyBinaryAndPartialReads) {
  const std::string empty_path = absl::StrCat(::testing::TempDir(), "/empty");
  ABSL_ASSERT_OK(filesystem::SetContents(empty_path, "", /*is_binary=*/true));
  {
    auto input = filesystem::NewReadableFile(empty_path, /*is_binary=*/true);
    std::string buf = "stale";
    EXPECT_TRUE(input->ReadAll(&buf));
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
    auto input = filesystem::NewReadableFile(bin_path, /*is_binary=*/true);
    std::string buf;
    EXPECT_TRUE(input->ReadAll(&buf));
    EXPECT_EQ(buf, payload);
  }
  {
    auto input = filesystem::NewReadableFile(bin_path, /*is_binary=*/true);
    std::vector<std::uint8_t> bytes;
    EXPECT_TRUE(input->ReadAll(&bytes));
    EXPECT_EQ(bytes.size(), payload.size());
    EXPECT_EQ(std::string(bytes.begin(), bytes.end()), payload);
  }

  const std::string lines_path = absl::StrCat(::testing::TempDir(), "/lines");
  ABSL_ASSERT_OK(filesystem::SetContents(lines_path, "first\nsecond\nthird\n"));
  {
    auto input = filesystem::NewReadableFile(lines_path);
    std::string first_line;
    EXPECT_TRUE(input->ReadLine(&first_line));
    EXPECT_EQ(first_line, "first");
    std::string rest;
    EXPECT_TRUE(input->ReadAll(&rest));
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
      auto disk_file,
      filesystem::NewReadableFileAsStatusOr(path, /*is_binary=*/true));
  verify(*disk_file);

  auto str_file = filesystem::ReadableFileFromString(payload);
  verify(*str_file);
  EXPECT_FALSE(str_file->Seek(payload.size() + 1));

  // Missing file reports error status on Read() and returns false on ReadAll().
  auto missing_file = filesystem::NewReadableFile(
      absl::StrCat(::testing::TempDir(), "/definitely_missing_file.bin"),
      /*is_binary=*/true);
  EXPECT_FALSE(missing_file->status().ok());
  std::uint8_t tmp[4];
  EXPECT_FALSE(missing_file->Read(tmp, sizeof(tmp)).ok());
  std::string missing_str;
  EXPECT_FALSE(missing_file->ReadAll(&missing_str));
  std::vector<std::uint8_t> missing_vec;
  EXPECT_FALSE(missing_file->ReadAll(&missing_vec));

  // Opening a directory must fail cleanly without allocating or aborting.
  auto dir_file =
      filesystem::NewReadableFile(::testing::TempDir(), /*is_binary=*/true);
  EXPECT_FALSE(dir_file->status().ok());
  EXPECT_EQ(dir_file->Size(), std::nullopt);
  EXPECT_FALSE(dir_file->Read(tmp, sizeof(tmp)).ok());
  EXPECT_FALSE(dir_file->ReadAll(&missing_str));
  EXPECT_FALSE(dir_file->ReadAll(&missing_vec));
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

}  // namespace
}  // namespace mecari
