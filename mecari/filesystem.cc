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

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/match.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"

namespace mecari {
namespace filesystem {
namespace {

class StringReadableFile : public ReadableFile {
 public:
  explicit StringReadableFile(std::string contents)
      : contents_(std::move(contents)), pos_(0) {}

  ~StringReadableFile() override = default;

  absl::StatusOr<bool> ReadLine(std::string& line) override {
    if (pos_ >= contents_.size()) return false;
    std::size_t line_end = contents_.find('\n', pos_);
    if (line_end != std::string::npos) {
      line = contents_.substr(pos_, line_end - pos_);
      pos_ = line_end + 1;
    } else {
      line = contents_.substr(pos_);
      pos_ = contents_.size();
    }
    return true;
  }

  absl::Status ReadAll(std::string& contents) override {
    if (pos_ >= contents_.size()) {
      contents.clear();
      return absl::OkStatus();
    }
    if (pos_ == 0) {
      contents = std::move(contents_);
      contents_.clear();
    } else {
      contents = contents_.substr(pos_);
    }
    pos_ = contents_.size();
    return absl::OkStatus();
  }

  absl::Status ReadAll(std::vector<std::uint8_t>& contents) override {
    if (pos_ >= contents_.size()) {
      contents.clear();
      return absl::OkStatus();
    }
    contents.assign(contents_.begin() + pos_, contents_.end());
    contents_.clear();
    pos_ = 0;
    return absl::OkStatus();
  }

  absl::StatusOr<std::size_t> Read(std::uint8_t* buf,
                                   std::size_t max_bytes) override {
    if (pos_ >= contents_.size() || max_bytes == 0) return 0;
    const std::size_t to_copy = std::min(max_bytes, contents_.size() - pos_);
    std::memcpy(buf, contents_.data() + pos_, to_copy);
    pos_ += to_copy;
    return to_copy;
  }

  std::optional<std::size_t> Size() override { return contents_.size(); }

  bool Seek(std::size_t offset) override {
    if (offset > contents_.size()) return false;
    pos_ = offset;
    return true;
  }

 private:
  std::string contents_;
  std::size_t pos_;
};

}  // namespace

std::unique_ptr<ReadableFile> ReadableFileFromString(std::string contents) {
  return std::make_unique<StringReadableFile>(std::move(contents));
}

absl::Status GetContents(absl::string_view filename, std::string* str,
                         bool is_binary) {
  ABSL_ASSIGN_OR_RETURN(auto fs, NewReadableFile(filename, is_binary));
  return fs->ReadAll(*str);
}

absl::Status GetContents(absl::string_view filename,
                         std::vector<std::uint8_t>* contents) {
  ABSL_ASSIGN_OR_RETURN(auto fs, NewReadableFile(filename, /*is_binary=*/true));
  return fs->ReadAll(*contents);
}

absl::StatusOr<std::string> GetContents(absl::string_view filename,
                                        bool is_binary) {
  std::string result;
  ABSL_RETURN_IF_ERROR(GetContents(filename, &result, is_binary));
  return result;
}

absl::StatusOr<std::vector<std::uint8_t>> GetBinaryContents(
    absl::string_view filename) {
  std::vector<std::uint8_t> result;
  ABSL_RETURN_IF_ERROR(GetContents(filename, &result));
  return result;
}

absl::Status SetContents(absl::string_view filename, absl::string_view str,
                         bool is_binary) {
  ABSL_ASSIGN_OR_RETURN(auto fs, NewWritableFile(filename, is_binary));
  ABSL_RETURN_IF_ERROR(fs->Write(str));
  return fs->Close();
}

absl::Status SetContents(absl::string_view filename,
                         absl::Span<const std::uint8_t> contents) {
  ABSL_ASSIGN_OR_RETURN(auto fs, NewWritableFile(filename, /*is_binary=*/true));
  ABSL_RETURN_IF_ERROR(fs->Write(contents));
  return fs->Close();
}

namespace internal {
namespace {

bool IsAsciiAlpha(char c) {
  return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

bool IsWindowsSeparator(char c) { return c == '/' || c == '\\'; }

std::size_t UncRootLength(absl::string_view path, std::size_t server_start) {
  if (server_start >= path.size()) return path.size();
  const std::size_t server_end = path.find_first_of("/\\", server_start);
  if (server_end == absl::string_view::npos) return path.size();
  if (server_end == server_start) return 0;
  const std::size_t share_start = server_end + 1;
  if (share_start >= path.size()) return path.size();
  const std::size_t share_end = path.find_first_of("/\\", share_start);
  if (share_end == absl::string_view::npos) return path.size();
  if (share_end == share_start) return share_start;
  return share_end + 1;
}

std::size_t WindowsRootLength(absl::string_view path) {
  if (path.size() >= 2 && IsAsciiAlpha(path[0]) && path[1] == ':') {
    return (path.size() >= 3 && IsWindowsSeparator(path[2])) ? 3 : 2;
  }
  if (path.size() < 2 || !IsWindowsSeparator(path[0]) ||
      !IsWindowsSeparator(path[1])) {
    return 0;
  }
  // Extended-length (`\\?\`) and device-namespace (`\\.\`) prefixes.
  if (path.size() >= 4 && (path[2] == '?' || path[2] == '.') &&
      IsWindowsSeparator(path[3])) {
    if (path.size() >= 6 && IsAsciiAlpha(path[4]) && path[5] == ':') {
      return (path.size() >= 7 && IsWindowsSeparator(path[6])) ? 7 : 6;
    }
    if (path.size() >= 8 && absl::EqualsIgnoreCase(path.substr(4, 3), "UNC") &&
        IsWindowsSeparator(path[7])) {
      const std::size_t unc_len = UncRootLength(path, 8);
      return unc_len == 0 ? 8 : unc_len;
    }
    return 4;
  }
  return UncRootLength(path, 2);
}

}  // namespace

std::pair<absl::string_view, absl::string_view> SplitPath(
    absl::string_view path, bool windows_style) {
  const std::size_t root_len = windows_style ? WindowsRootLength(path) : 0;
  const auto pos =
      windows_style ? path.find_last_of("/\\") : path.find_last_of('/');
  if (pos == absl::string_view::npos || pos < root_len) {
    return std::make_pair(path.substr(0, root_len),
                          absl::ClippedSubstr(path, root_len));
  }
  if (pos == 0) {
    return std::make_pair(path.substr(0, 1), absl::ClippedSubstr(path, 1));
  }
  return std::make_pair(path.substr(0, pos),
                        absl::ClippedSubstr(path, pos + 1));
}

bool HasUserHomePrefix(absl::string_view path, bool windows_style) {
  return absl::StartsWith(path, "~/") ||
         (windows_style && absl::StartsWith(path, "~\\"));
}

absl::StatusOr<std::string> ExpandUserHomeWith(absl::string_view path,
                                               absl::string_view home,
                                               bool windows_style) {
  if (!HasUserHomePrefix(path, windows_style)) return std::string(path);
  if (home.empty()) {
    return absl::FailedPreconditionError(
        "Cannot resolve the user's home directory");
  }
  absl::string_view base = home;
  absl::string_view rest = path.substr(1);
  if (windows_style) {
    const bool is_verbatim = absl::StartsWith(home, R"(\\?\)");
    // Avoid doubled separators (e.g. `H:\/foo`) and avoid turning a root home
    // like `/` or `\` into a UNC or device-namespace path (`//...` or `\\...`).
    while (!base.empty() && IsWindowsSeparator(base.back())) {
      base.remove_suffix(1);
    }
    while (rest.size() > 1 && IsWindowsSeparator(rest[1])) {
      rest.remove_prefix(1);
    }
    if (is_verbatim) {
      // Win32 disables '/' to '\' normalization on verbatim `\\?\` paths.
      std::string normalized_rest(rest);
      std::replace(normalized_rest.begin(), normalized_rest.end(), '/', '\\');
      return absl::StrCat(base, normalized_rest);
    }
  }
  return absl::StrCat(base, rest);
}

}  // namespace internal

}  // namespace filesystem
}  // namespace mecari
