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
#include <cstdlib>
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

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef NOGDI
#define NOGDI
#endif
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <windows.h>

#include <filesystem>
#include <optional>
#include <system_error>
#endif  // _WIN32

namespace mecari {
namespace {

using ::absl_testing::IsOkAndHolds;
using ::testing::Pair;

#ifdef _WIN32
std::optional<std::string> WideToUtf8ForTest(const std::wstring& wide) {
  if (wide.empty()) return std::string();
  const int src_len = static_cast<int>(wide.size());
  const int utf8_len =
      ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), src_len,
                            nullptr, 0, nullptr, nullptr);
  if (utf8_len <= 0) return std::nullopt;
  std::string utf8(static_cast<std::size_t>(utf8_len), '\0');
  if (::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), src_len,
                            utf8.data(), utf8_len, nullptr,
                            nullptr) != utf8_len) {
    return std::nullopt;
  }
  return utf8;
}

std::wstring Utf8ToWideForTest(absl::string_view utf8) {
  if (utf8.empty()) return {};
  const int src_len = static_cast<int>(utf8.size());
  const int wide_len = ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                             utf8.data(), src_len, nullptr, 0);
  if (wide_len <= 0) return {};
  std::wstring wide(static_cast<std::size_t>(wide_len), L'\0');
  ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), src_len,
                        wide.data(), wide_len);
  return wide;
}

// Returns "" when unset or empty, and std::nullopt on invalid UTF-16.
std::optional<std::string> GetEnvUtf8ForTest(const wchar_t* name) {
  DWORD size = ::GetEnvironmentVariableW(name, nullptr, 0);
  if (size == 0) return std::string();
  std::wstring wide(size, L'\0');
  const DWORD len = ::GetEnvironmentVariableW(name, wide.data(), size);
  if (len == 0 || len >= size) return std::string();
  wide.resize(len);
  return WideToUtf8ForTest(wide);
}

int QueryStreamModeForTest(int fd) {
  const int prev = _setmode(fd, _O_BINARY);
  if (prev != -1) (void)_setmode(fd, prev);
  return prev;
}
#endif  // _WIN32

// Returns the test temp directory encoded as UTF-8 (on Windows,
// ::testing::TempDir() reads via getenv() in the active ANSI code page).
std::string TestTempDir() {
#ifdef _WIN32
  if (auto dir = GetEnvUtf8ForTest(L"TEST_TMPDIR");
      dir.has_value() && !dir->empty()) {
    return *dir;
  }
  if (auto dir = GetEnvUtf8ForTest(L"TEMP"); dir.has_value() && !dir->empty()) {
    return *dir;
  }
  std::error_code error;
  const std::filesystem::path dir = std::filesystem::temp_directory_path(error);
  if (!error) {
    if (auto utf8 = WideToUtf8ForTest(dir.native());
        utf8.has_value() && !utf8->empty()) {
      return *utf8;
    }
  }
#endif
  return ::testing::TempDir();
}

TEST(FilesystemTest, DefaultFilesystemTest) {
  const std::vector<std::string> kData = {
      "This"
      "is"
      "a"
      "test"};

  {
    ABSL_ASSERT_OK_AND_ASSIGN(
        auto output,
        filesystem::NewWritableFile(absl::StrCat(TestTempDir(), "/test_file")));
    for (std::size_t i = 0; i < kData.size(); ++i) {
      ABSL_EXPECT_OK(output->WriteLine(kData[i]));
    }
    ABSL_EXPECT_OK(output->Close());
  }

  {
    ABSL_ASSERT_OK_AND_ASSIGN(
        auto input,
        filesystem::NewReadableFile(absl::StrCat(TestTempDir(), "/test_file")));
    std::string line;
    for (std::size_t i = 0; i < kData.size(); ++i) {
      EXPECT_THAT(input->ReadLine(line), IsOkAndHolds(true));
      EXPECT_EQ(kData[i], line);
    }
    EXPECT_THAT(input->ReadLine(line), IsOkAndHolds(false));
  }

  {
    ABSL_ASSERT_OK_AND_ASSIGN(
        auto input,
        filesystem::NewReadableFile(absl::StrCat(TestTempDir(), "/test_file")));
    std::string buf;
    ABSL_EXPECT_OK(input->ReadAll(buf));
    EXPECT_EQ(buf, absl::StrJoin(kData, "\n") + "\n");
  }
}

TEST(FilesystemTest, ReadAllHandlesEmptyBinaryAndPartialReads) {
  const std::string empty_path = absl::StrCat(TestTempDir(), "/empty");
  ABSL_ASSERT_OK(filesystem::SetContents(empty_path, "", /*is_binary=*/true));
  {
    ABSL_ASSERT_OK_AND_ASSIGN(auto input, filesystem::NewReadableFile(
                                              empty_path, /*is_binary=*/true));
    std::string buf = "stale";
    ABSL_EXPECT_OK(input->ReadAll(buf));
    EXPECT_TRUE(buf.empty());
  }

  const std::string bin_path = absl::StrCat(TestTempDir(), "/binary");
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

  const std::string lines_path = absl::StrCat(TestTempDir(), "/lines");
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
  const std::string path = absl::StrCat(TestTempDir(), "/seek_read.bin");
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

  // Missing, empty, and directory paths fail at open time.
  EXPECT_FALSE(filesystem::NewReadableFile(
                   absl::StrCat(TestTempDir(), "/definitely_missing_file.bin"),
                   /*is_binary=*/true)
                   .ok());
  EXPECT_FALSE(filesystem::NewReadableFile("", /*is_binary=*/true).ok());
  EXPECT_EQ(filesystem::NewReadableFile(TestTempDir(), /*is_binary=*/true)
                .status()
                .code(),
            absl::StatusCode::kFailedPrecondition);
  EXPECT_FALSE(filesystem::NewWritableFile(
                   absl::StrCat(TestTempDir(), "/no_such_dir/out.txt"))
                   .ok());
  EXPECT_FALSE(filesystem::NewWritableFile("").ok());
}

TEST(FilesystemTest, SetGetContentsTest) {
  absl::string_view str = "This is a test.";
  const auto filename = absl::StrCat(TestTempDir(), "/test_file2");

  std::string input;
  ABSL_EXPECT_OK(filesystem::SetContents(filename, str));
  ABSL_EXPECT_OK(filesystem::GetContents(filename, &input));
  EXPECT_EQ(input, str);
}

TEST(FilesystemTest, GetTextProtoTest) {
  const auto filename = absl::StrCat(TestTempDir(), "/test.textproto");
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
  // CRLF line endings and an embedded 0x1A (Ctrl-Z) in a comment must not
  // truncate parsing on Windows.
  const auto crlf_filename =
      absl::StrCat(TestTempDir(), "/test_crlf_ctrlz.textproto");
  ABSL_ASSERT_OK(filesystem::SetContents(crlf_filename,
                                         "# comment\x1a\r\nstr: \"hello\"\r\n",
                                         /*is_binary=*/true));
  ABSL_ASSERT_OK_AND_ASSIGN(const auto crlf_proto,
                            filesystem::GetTextProto<TestProto>(crlf_filename));
  EXPECT_EQ(crlf_proto.str(), "hello");
}

TEST(FilesystemTest, GetBinaryProtoTest) {
  const auto filename = absl::StrCat(TestTempDir(), "/test.pb");
  TestProto test_proto;
  test_proto.set_str("hello");
  ABSL_EXPECT_OK(filesystem::SetContents(
      filename, test_proto.SerializeAsString(), /*is_binary=*/true));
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
  const std::string path = absl::StrCat(TestTempDir(), "/test.txt");
  ABSL_ASSERT_OK(filesystem::SetContents(path, "\n"));
  EXPECT_THAT(filesystem::Exists(path), IsOkAndHolds(true));
  EXPECT_THAT(
      filesystem::Exists(absl::StrCat(TestTempDir(), "/does-not-exist")),
      absl_testing::IsOkAndHolds(false));
}

TEST(FilesystemTest, DeleteTest) {
  const std::string path = absl::StrCat(TestTempDir(), "/delete-test.txt");
  ABSL_ASSERT_OK(filesystem::SetContents(path, "\n"));
  ABSL_EXPECT_OK(filesystem::Delete(path));
  EXPECT_THAT(filesystem::Exists(path), absl_testing::IsOkAndHolds(false));
}

TEST(FilesystemTest, Utf8PathRoundTrip) {
  const std::string dir = absl::StrCat(TestTempDir(), "/日本語ディレクトリ");
  const std::string path = absl::StrCat(dir, "/テスト.txt");
  ABSL_ASSERT_OK(filesystem::RecursivelyCreateDir(dir));
  ABSL_ASSERT_OK(
      filesystem::SetContents(path, "こんにちは", /*is_binary=*/true));
  EXPECT_THAT(filesystem::Exists(path), IsOkAndHolds(true));
  EXPECT_THAT(filesystem::GetContents(path, /*is_binary=*/true),
              IsOkAndHolds("こんにちは"));
#ifdef _WIN32
  const std::filesystem::path expected_wide =
      std::filesystem::path(Utf8ToWideForTest(TestTempDir())) /
      L"\u65e5\u672c\u8a9e\u30c7\u30a3\u30ec\u30af\u30c8\u30ea" /
      L"\u30c6\u30b9\u30c8.txt";
  std::error_code wide_error;
  EXPECT_TRUE(std::filesystem::exists(expected_wide, wide_error));
  EXPECT_FALSE(wide_error);
#endif
  ABSL_EXPECT_OK(filesystem::Delete(path));
  ABSL_EXPECT_OK(filesystem::Delete(dir));
  EXPECT_THAT(filesystem::Exists(dir), IsOkAndHolds(false));
#ifdef _WIN32
  EXPECT_EQ(filesystem::NewReadableFile("\xff.txt").status().code(),
            absl::StatusCode::kInvalidArgument);
  EXPECT_EQ(filesystem::NewWritableFile("\xff.txt").status().code(),
            absl::StatusCode::kInvalidArgument);
  EXPECT_EQ(filesystem::Match("\xff.txt").status().code(),
            absl::StatusCode::kInvalidArgument);
  EXPECT_EQ(filesystem::Exists("\xff.txt").status().code(),
            absl::StatusCode::kInvalidArgument);
  EXPECT_EQ(filesystem::RecursivelyCreateDir("\xff").code(),
            absl::StatusCode::kInvalidArgument);
  EXPECT_EQ(filesystem::Delete("\xff").code(),
            absl::StatusCode::kInvalidArgument);
#endif
}

TEST(FilesystemTest, ExpandUserHomeTest) {
  EXPECT_THAT(filesystem::ExpandUserHome("/abs/path"),
              IsOkAndHolds("/abs/path"));
  EXPECT_THAT(filesystem::ExpandUserHome("relative/path"),
              IsOkAndHolds("relative/path"));
  EXPECT_THAT(filesystem::ExpandUserHome("~"), IsOkAndHolds("~"));
  EXPECT_THAT(filesystem::ExpandUserHome("~other/path"),
              IsOkAndHolds("~other/path"));
#ifdef _WIN32
  std::optional<std::string> home = GetEnvUtf8ForTest(L"USERPROFILE");
  if (home.has_value() && home->empty()) {
    const std::optional<std::string> drive = GetEnvUtf8ForTest(L"HOMEDRIVE");
    if (!drive.has_value()) {
      home = std::nullopt;
    } else if (!drive->empty()) {
      const std::optional<std::string> home_path =
          GetEnvUtf8ForTest(L"HOMEPATH");
      if (!home_path.has_value()) {
        home = std::nullopt;
      } else if (!home_path->empty()) {
        home = absl::StrCat(*drive, *home_path);
      }
    }
    if (home.has_value() && home->empty()) {
      home = GetEnvUtf8ForTest(L"HOME");
    }
  }
  if (!home.has_value()) {
    EXPECT_EQ(filesystem::ExpandUserHome("~/model.bin").status().code(),
              absl::StatusCode::kInvalidArgument);
    EXPECT_EQ(filesystem::ExpandUserHome("~\\model.bin").status().code(),
              absl::StatusCode::kInvalidArgument);
  } else if (home->empty()) {
    EXPECT_EQ(filesystem::ExpandUserHome("~/model.bin").status().code(),
              absl::StatusCode::kFailedPrecondition);
    EXPECT_EQ(filesystem::ExpandUserHome("~\\model.bin").status().code(),
              absl::StatusCode::kFailedPrecondition);
  } else {
    EXPECT_THAT(filesystem::ExpandUserHome("~/model.bin"),
                IsOkAndHolds(*filesystem::internal::ExpandUserHomeWith(
                    "~/model.bin", *home, /*windows_style=*/true)));
    EXPECT_THAT(filesystem::ExpandUserHome("~\\model.bin"),
                IsOkAndHolds(*filesystem::internal::ExpandUserHomeWith(
                    "~\\model.bin", *home, /*windows_style=*/true)));
    EXPECT_THAT(filesystem::ExpandUserHome("~//model.bin"),
                IsOkAndHolds(*filesystem::internal::ExpandUserHomeWith(
                    "~//model.bin", *home, /*windows_style=*/true)));
  }
#else
  EXPECT_THAT(filesystem::ExpandUserHome("~\\model.bin"),
              IsOkAndHolds("~\\model.bin"));
  const absl::string_view home = absl::NullSafeStringView(std::getenv("HOME"));
  if (home.empty()) {
    EXPECT_EQ(filesystem::ExpandUserHome("~/model.bin").status().code(),
              absl::StatusCode::kFailedPrecondition);
  } else {
    EXPECT_THAT(filesystem::ExpandUserHome("~/model.bin"),
                IsOkAndHolds(absl::StrCat(home, "/model.bin")));
  }
#endif
}

TEST(FilesystemTest, DirnameAndBasenameTest) {
  EXPECT_EQ(filesystem::Dirname("foo.txt"), "");
  EXPECT_EQ(filesystem::Basename("foo.txt"), "foo.txt");
  EXPECT_EQ(filesystem::Dirname("/foo.txt"), "/");
  EXPECT_EQ(filesystem::Basename("/foo.txt"), "foo.txt");
  EXPECT_EQ(filesystem::Dirname("/a/b/foo.txt"), "/a/b");
  EXPECT_EQ(filesystem::Basename("/a/b/foo.txt"), "foo.txt");
  EXPECT_EQ(filesystem::Stem("/a/b/foo.txt"), "foo");
  EXPECT_EQ(filesystem::Extension("/a/b/foo.txt"), "txt");
#ifdef _WIN32
  EXPECT_EQ(filesystem::Dirname("C:\\Users\\Alice\\foo.ltsv"),
            "C:\\Users\\Alice");
  EXPECT_EQ(filesystem::Basename("C:\\Users\\Alice\\foo.ltsv"), "foo.ltsv");
  EXPECT_EQ(filesystem::Dirname("C:\\foo"), "C:\\");
  EXPECT_EQ(filesystem::Basename("C:\\foo"), "foo");
  EXPECT_EQ(filesystem::Dirname("C:\\"), "C:\\");
  EXPECT_EQ(filesystem::Basename("C:\\"), "");
  EXPECT_EQ(filesystem::Dirname("C:foo.ltsv"), "C:");
  EXPECT_EQ(filesystem::Basename("C:foo.ltsv"), "foo.ltsv");
  EXPECT_EQ(filesystem::Dirname("C:"), "C:");
  EXPECT_EQ(filesystem::Basename("C:"), "");
  EXPECT_EQ(filesystem::Dirname("\\foo"), "\\");
  EXPECT_EQ(filesystem::Basename("\\foo"), "foo");
  EXPECT_EQ(filesystem::Dirname("C:\\Users\\Alice/..\\outside.ltsv"),
            "C:\\Users\\Alice/..");
  EXPECT_EQ(filesystem::Basename("C:\\Users\\Alice/..\\outside.ltsv"),
            "outside.ltsv");
  EXPECT_EQ(filesystem::Stem("C:\\dir.v1\\file"), "file");
  EXPECT_EQ(filesystem::Extension("C:\\dir.v1\\file"), "");
#endif
}

TEST(FilesystemTest, ExpandUserHomeWithTest) {
  using filesystem::internal::ExpandUserHomeWith;
  using filesystem::internal::HasUserHomePrefix;

  EXPECT_TRUE(HasUserHomePrefix("~/foo", /*windows_style=*/false));
  EXPECT_FALSE(HasUserHomePrefix("~\\foo", /*windows_style=*/false));
  EXPECT_FALSE(HasUserHomePrefix("~", /*windows_style=*/false));
  EXPECT_FALSE(HasUserHomePrefix("~other/foo", /*windows_style=*/false));
  EXPECT_TRUE(HasUserHomePrefix("~/foo", /*windows_style=*/true));
  EXPECT_TRUE(HasUserHomePrefix("~\\foo", /*windows_style=*/true));
  EXPECT_FALSE(HasUserHomePrefix("~", /*windows_style=*/true));
  EXPECT_FALSE(HasUserHomePrefix("~other\\foo", /*windows_style=*/true));

  // POSIX style.
  EXPECT_THAT(ExpandUserHomeWith("/abs/path", "", /*windows_style=*/false),
              IsOkAndHolds("/abs/path"));
  EXPECT_THAT(ExpandUserHomeWith("relative/path", "", /*windows_style=*/false),
              IsOkAndHolds("relative/path"));
  EXPECT_THAT(ExpandUserHomeWith("~", "", /*windows_style=*/false),
              IsOkAndHolds("~"));
  EXPECT_THAT(ExpandUserHomeWith("~\\model.bin", "", /*windows_style=*/false),
              IsOkAndHolds("~\\model.bin"));
  EXPECT_EQ(ExpandUserHomeWith("~/model.bin", "", /*windows_style=*/false)
                .status()
                .code(),
            absl::StatusCode::kFailedPrecondition);
  EXPECT_THAT(ExpandUserHomeWith("~/model.bin", "/home/alice",
                                 /*windows_style=*/false),
              IsOkAndHolds("/home/alice/model.bin"));

  // Windows style.
  EXPECT_THAT(ExpandUserHomeWith("C:\\abs", "", /*windows_style=*/true),
              IsOkAndHolds("C:\\abs"));
  EXPECT_THAT(ExpandUserHomeWith("~", "", /*windows_style=*/true),
              IsOkAndHolds("~"));
  EXPECT_THAT(ExpandUserHomeWith("~other\\path", "", /*windows_style=*/true),
              IsOkAndHolds("~other\\path"));
  EXPECT_EQ(ExpandUserHomeWith("~/model.bin", "", /*windows_style=*/true)
                .status()
                .code(),
            absl::StatusCode::kFailedPrecondition);
  EXPECT_EQ(ExpandUserHomeWith("~\\model.bin", "", /*windows_style=*/true)
                .status()
                .code(),
            absl::StatusCode::kFailedPrecondition);
  EXPECT_THAT(ExpandUserHomeWith("~/model.bin", "C:\\Users\\Alice",
                                 /*windows_style=*/true),
              IsOkAndHolds("C:\\Users\\Alice/model.bin"));
  EXPECT_THAT(ExpandUserHomeWith("~\\model.bin", "C:\\Users\\Alice\\",
                                 /*windows_style=*/true),
              IsOkAndHolds("C:\\Users\\Alice\\model.bin"));
  EXPECT_THAT(ExpandUserHomeWith("~/foo", "H:\\", /*windows_style=*/true),
              IsOkAndHolds("H:/foo"));
  EXPECT_THAT(ExpandUserHomeWith("~\\foo", "H:/\\", /*windows_style=*/true),
              IsOkAndHolds("H:\\foo"));
  EXPECT_THAT(ExpandUserHomeWith("~//model.bin", "C:\\Users\\Alice",
                                 /*windows_style=*/true),
              IsOkAndHolds("C:\\Users\\Alice/model.bin"));
  EXPECT_THAT(ExpandUserHomeWith("~\\\\model.bin", "C:\\Users\\Alice",
                                 /*windows_style=*/true),
              IsOkAndHolds("C:\\Users\\Alice\\model.bin"));
  EXPECT_THAT(ExpandUserHomeWith("~\\foo", "\\", /*windows_style=*/true),
              IsOkAndHolds("\\foo"));
  EXPECT_THAT(ExpandUserHomeWith("~//foo", "/", /*windows_style=*/true),
              IsOkAndHolds("/foo"));
  EXPECT_THAT(ExpandUserHomeWith("~/", "C:\\Users\\Alice",
                                 /*windows_style=*/true),
              IsOkAndHolds("C:\\Users\\Alice/"));
  EXPECT_THAT(ExpandUserHomeWith("~/a/b.bin", R"(\\?\C:\Users\Alice)",
                                 /*windows_style=*/true),
              IsOkAndHolds(R"(\\?\C:\Users\Alice\a\b.bin)"));
  EXPECT_THAT(ExpandUserHomeWith("~/foo", R"(\\?\C:\)", /*windows_style=*/true),
              IsOkAndHolds(R"(\\?\C:\foo)"));
  EXPECT_THAT(ExpandUserHomeWith("~/foo", R"(\\?\UNC\server\share)",
                                 /*windows_style=*/true),
              IsOkAndHolds(R"(\\?\UNC\server\share\foo)"));
}

TEST(FilesystemTest, SplitPathTest) {
  using filesystem::internal::SplitPath;

  // POSIX style does not treat '\' or drive letters specially.
  EXPECT_THAT(SplitPath("foo.txt", /*windows_style=*/false),
              Pair("", "foo.txt"));
  EXPECT_THAT(SplitPath("/foo.txt", /*windows_style=*/false),
              Pair("/", "foo.txt"));
  EXPECT_THAT(SplitPath("/a/b/foo.txt", /*windows_style=*/false),
              Pair("/a/b", "foo.txt"));
  EXPECT_THAT(SplitPath("/a/b/", /*windows_style=*/false), Pair("/a/b", ""));
  EXPECT_THAT(SplitPath("C:\\Users\\foo.txt", /*windows_style=*/false),
              Pair("", "C:\\Users\\foo.txt"));
  EXPECT_THAT(SplitPath("C:foo.txt", /*windows_style=*/false),
              Pair("", "C:foo.txt"));

  // Windows style handles '/', '\', and drive-letter prefixes.
  EXPECT_THAT(SplitPath("foo.txt", /*windows_style=*/true),
              Pair("", "foo.txt"));
  EXPECT_THAT(SplitPath("C:\\Users\\Alice\\foo.ltsv", /*windows_style=*/true),
              Pair("C:\\Users\\Alice", "foo.ltsv"));
  EXPECT_THAT(SplitPath("C:\\foo", /*windows_style=*/true),
              Pair("C:\\", "foo"));
  EXPECT_THAT(SplitPath("c:/foo", /*windows_style=*/true), Pair("c:/", "foo"));
  EXPECT_THAT(SplitPath("C:\\", /*windows_style=*/true), Pair("C:\\", ""));
  EXPECT_THAT(SplitPath("C:foo.ltsv", /*windows_style=*/true),
              Pair("C:", "foo.ltsv"));
  EXPECT_THAT(SplitPath("C:", /*windows_style=*/true), Pair("C:", ""));
  EXPECT_THAT(SplitPath("1:foo", /*windows_style=*/true), Pair("", "1:foo"));
  EXPECT_THAT(SplitPath("\\foo", /*windows_style=*/true), Pair("\\", "foo"));
  EXPECT_THAT(SplitPath("/foo", /*windows_style=*/true), Pair("/", "foo"));
  EXPECT_THAT(
      SplitPath("C:\\Users\\Alice/..\\outside.ltsv", /*windows_style=*/true),
      Pair("C:\\Users\\Alice/..", "outside.ltsv"));
  EXPECT_THAT(SplitPath("C:\\dir.v1\\file", /*windows_style=*/true),
              Pair("C:\\dir.v1", "file"));
  EXPECT_THAT(SplitPath("", /*windows_style=*/false), Pair("", ""));
  EXPECT_THAT(SplitPath("/", /*windows_style=*/false), Pair("/", ""));
  EXPECT_THAT(SplitPath("", /*windows_style=*/true), Pair("", ""));
  EXPECT_THAT(SplitPath("/", /*windows_style=*/true), Pair("/", ""));
  EXPECT_THAT(SplitPath("\\", /*windows_style=*/true), Pair("\\", ""));
  EXPECT_THAT(SplitPath(R"(\\)", /*windows_style=*/true), Pair(R"(\\)", ""));
  EXPECT_THAT(SplitPath("///foo", /*windows_style=*/true), Pair("//", "foo"));
  EXPECT_THAT(SplitPath(R"(C:dir\foo)", /*windows_style=*/true),
              Pair("C:dir", "foo"));
  EXPECT_THAT(SplitPath(R"(\\?\C:)", /*windows_style=*/true),
              Pair(R"(\\?\C:)", ""));
  EXPECT_THAT(SplitPath(R"(\\?\C:\)", /*windows_style=*/true),
              Pair(R"(\\?\C:\)", ""));
  EXPECT_THAT(SplitPath(R"(\\?\C:\foo)", /*windows_style=*/true),
              Pair(R"(\\?\C:\)", "foo"));
  EXPECT_THAT(SplitPath(R"(\\?\C:\a\b)", /*windows_style=*/true),
              Pair(R"(\\?\C:\a)", "b"));
  EXPECT_THAT(SplitPath(R"(\\.\C:\foo)", /*windows_style=*/true),
              Pair(R"(\\.\C:\)", "foo"));
  EXPECT_THAT(SplitPath(R"(\\.\PhysicalDrive0)", /*windows_style=*/true),
              Pair(R"(\\.\)", "PhysicalDrive0"));
  EXPECT_THAT(SplitPath(R"(\\.\pipe\name)", /*windows_style=*/true),
              Pair(R"(\\.\pipe)", "name"));
  EXPECT_THAT(SplitPath(R"(\\server)", /*windows_style=*/true),
              Pair(R"(\\server)", ""));
  EXPECT_THAT(SplitPath(R"(\\server\)", /*windows_style=*/true),
              Pair(R"(\\server\)", ""));
  EXPECT_THAT(SplitPath(R"(\\server\share)", /*windows_style=*/true),
              Pair(R"(\\server\share)", ""));
  EXPECT_THAT(SplitPath(R"(\\server\share\)", /*windows_style=*/true),
              Pair(R"(\\server\share\)", ""));
  EXPECT_THAT(SplitPath(R"(\\server\share\foo)", /*windows_style=*/true),
              Pair(R"(\\server\share\)", "foo"));
  EXPECT_THAT(SplitPath(R"(\\server\share\a\b)", /*windows_style=*/true),
              Pair(R"(\\server\share\a)", "b"));
  EXPECT_THAT(SplitPath(R"(\\?\UNC\server\share\foo)", /*windows_style=*/true),
              Pair(R"(\\?\UNC\server\share\)", "foo"));
  EXPECT_THAT(SplitPath(R"(\\?\UNC\)", /*windows_style=*/true),
              Pair(R"(\\?\UNC\)", ""));
}

TEST(FilesystemTest, CloseRejectsFurtherWritesAndDoubleClose) {
  const std::string path = absl::StrCat(TestTempDir(), "/closed.txt");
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
  const std::string path = absl::StrCat(TestTempDir(), "/eof.txt");
  ABSL_ASSERT_OK(filesystem::SetContents(path, "only"));
  ABSL_ASSERT_OK_AND_ASSIGN(auto input, filesystem::NewReadableFile(path));
  std::string line;
  EXPECT_THAT(input->ReadLine(line), IsOkAndHolds(true));
  EXPECT_EQ(line, "only");
  EXPECT_THAT(input->ReadLine(line), IsOkAndHolds(false));
}

TEST(FilesystemTest, ReadAllClearsOutputAndHandlesSeekPastEof) {
  const std::string path = absl::StrCat(TestTempDir(), "/seek_past_eof.txt");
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
      absl::StrCat(TestTempDir(), "/empty_read_all.txt");
  ABSL_ASSERT_OK(filesystem::SetContents(empty_path, "", /*is_binary=*/true));
  ABSL_ASSERT_OK_AND_ASSIGN(
      auto empty_input,
      filesystem::NewReadableFile(empty_path, /*is_binary=*/true));
  text = "stale";
  ABSL_EXPECT_OK(empty_input->ReadAll(text));
  EXPECT_TRUE(text.empty());
}

TEST(FilesystemTest, RejectsEmbeddedNulAndAllowsEmptySpan) {
  const std::string with_nul =
      absl::StrCat(TestTempDir(), "/file", absl::string_view("\0", 1), ".txt");
  EXPECT_EQ(filesystem::NewReadableFile(with_nul).status().code(),
            absl::StatusCode::kInvalidArgument);
  EXPECT_EQ(filesystem::NewWritableFile(with_nul).status().code(),
            absl::StatusCode::kInvalidArgument);
  EXPECT_EQ(filesystem::RecursivelyCreateDir(with_nul).code(),
            absl::StatusCode::kInvalidArgument);
  EXPECT_EQ(filesystem::Exists(with_nul).status().code(),
            absl::StatusCode::kInvalidArgument);
  EXPECT_EQ(filesystem::Delete(with_nul).code(),
            absl::StatusCode::kInvalidArgument);
  EXPECT_EQ(filesystem::Match(with_nul).status().code(),
            absl::StatusCode::kInvalidArgument);
  TestProto proto;
  EXPECT_EQ(filesystem::GetTextProto(with_nul, &proto).code(),
            absl::StatusCode::kInvalidArgument);
  EXPECT_EQ(filesystem::GetBinaryProto(with_nul, &proto).code(),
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
      absl::StrCat(TestTempDir(), "/empty_span.bin");
  ABSL_EXPECT_OK(
      filesystem::SetContents(empty_span_path, std::vector<std::uint8_t>{}));
  std::vector<std::uint8_t> out;
  ABSL_EXPECT_OK(filesystem::GetContents(empty_span_path, &out));
  EXPECT_TRUE(out.empty());
}

#ifdef _WIN32
TEST(FilesystemTest, BinaryStdioModeIsRefCountedAndRestored) {
  const int stdout_fd = _fileno(stdout);
  const int stdin_fd = _fileno(stdin);
  if (stdout_fd < 0 || stdin_fd < 0) {
    GTEST_SKIP() << "stdin/stdout file descriptors unavailable";
  }
  const int initial_stdout_mode = QueryStreamModeForTest(stdout_fd);
  const int initial_stdin_mode = QueryStreamModeForTest(stdin_fd);
  ASSERT_TRUE(initial_stdout_mode != -1 && initial_stdin_mode != -1);

  {
    ABSL_ASSERT_OK_AND_ASSIGN(
        auto text_out,
        filesystem::NewWritableFile("/dev/stdout", /*is_binary=*/false));
    EXPECT_EQ(QueryStreamModeForTest(stdout_fd), initial_stdout_mode);
    ABSL_EXPECT_OK(text_out->Close());
  }

  // Non-LIFO overlapping binary writers (first closed explicitly, second via
  // destructor) keep stdout binary until the last handle closes.
  {
    ABSL_ASSERT_OK_AND_ASSIGN(
        auto out_a,
        filesystem::NewWritableFile("/dev/stdout", /*is_binary=*/true));
    EXPECT_EQ(QueryStreamModeForTest(stdout_fd), _O_BINARY);
    ABSL_ASSERT_OK_AND_ASSIGN(
        auto out_b,
        filesystem::NewWritableFile("/dev/stdout", /*is_binary=*/true));
    ABSL_EXPECT_OK(out_a->Close());
    EXPECT_EQ(QueryStreamModeForTest(stdout_fd), _O_BINARY);
  }
  EXPECT_EQ(QueryStreamModeForTest(stdout_fd), initial_stdout_mode);

  // Non-LIFO overlapping binary readers.
  {
    ABSL_ASSERT_OK_AND_ASSIGN(auto in_a, filesystem::NewReadableFile(
                                             "/dev/stdin", /*is_binary=*/true));
    EXPECT_EQ(QueryStreamModeForTest(stdin_fd), _O_BINARY);
    ABSL_ASSERT_OK_AND_ASSIGN(auto in_b, filesystem::NewReadableFile(
                                             "/dev/stdin", /*is_binary=*/true));
    in_a.reset();
    EXPECT_EQ(QueryStreamModeForTest(stdin_fd), _O_BINARY);
  }
  EXPECT_EQ(QueryStreamModeForTest(stdin_fd), initial_stdin_mode);
}
#endif  // _WIN32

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
