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

#include <stdio.h>
#include <sys/stat.h>
#include <sys/types.h>

#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <ios>
#include <limits>
#include <memory>
#include <ostream>
#include <string>
#include <system_error>

#include "absl/status/status.h"
#include "absl/status/status_builder.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/match.h"
#include "absl/strings/string_view.h"
#include "mecari/filesystem_platform.h"

namespace mecari {
namespace filesystem {
namespace internal {

absl::StatusOr<ScopedBinaryStdio> ScopedBinaryStdio::Enable(
    std::FILE* /*fp*/, absl::string_view /*filename*/,
    std::ostream* /*flush_stream*/) {
  return ScopedBinaryStdio();
}

void ScopedBinaryStdio::Reset() {
  fp_ = nullptr;
  prev_mode_ = -1;
}

bool UsesWindowsStylePaths() { return false; }

absl::StatusOr<std::filesystem::path> PathFromUtf8(absl::string_view path) {
  if (absl::StrContains(path, '\0')) {
    return absl::InvalidArgumentError("Filename contains a NUL byte.");
  }
  return std::filesystem::path(path.begin(), path.end());
}

absl::StatusOr<std::FILE*> OpenStdioForRead(absl::string_view filename,
                                            bool is_binary) {
  ABSL_ASSIGN_OR_RETURN(const std::filesystem::path fs_path,
                        PathFromUtf8(filename));
  errno = 0;
  std::FILE* fp = std::fopen(fs_path.c_str(), is_binary ? "rb" : "r");
  if (fp == nullptr) {
    const int saved_errno = errno;
    return absl::StatusBuilder(absl::StatusCode::kNotFound)
           << "\"" << filename << "\": "
           << std::error_code(saved_errno, std::generic_category()).message();
  }
  return fp;
}

absl::StatusOr<std::unique_ptr<std::ofstream>> OpenWritable(
    absl::string_view filename, bool is_binary) {
  ABSL_ASSIGN_OR_RETURN(const std::filesystem::path fs_path,
                        PathFromUtf8(filename));
  errno = 0;
  auto ofs = std::make_unique<std::ofstream>(
      fs_path, is_binary ? std::ios::binary | std::ios::out : std::ios::out);
  const int saved_errno = errno;
  if (!*ofs) {
    return absl::StatusBuilder(absl::StatusCode::kPermissionDenied)
           << "\"" << filename << "\": "
           << std::error_code(saved_errno, std::generic_category()).message();
  }
  return ofs;
}

absl::StatusOr<FileStat> StatFile(std::FILE* fp, absl::string_view filename) {
  errno = 0;
  const int fd = ::fileno(fp);
  struct stat st;
  if (fd < 0 || ::fstat(fd, &st) != 0) {
    return MakeIoError("stat", filename, errno);
  }
  return FileStat{
      .is_dir = S_ISDIR(st.st_mode) != 0,
      .is_regular = S_ISREG(st.st_mode) != 0,
      .size = static_cast<std::int64_t>(st.st_size),
  };
}

bool SeekFile(std::FILE* fp, std::size_t offset) {
  if (static_cast<std::uint64_t>(offset) >
      static_cast<std::uint64_t>(std::numeric_limits<off_t>::max())) {
    return false;
  }
  return ::fseeko(fp, static_cast<off_t>(offset), SEEK_SET) == 0;
}

std::int64_t TellFile(std::FILE* fp) {
  return static_cast<std::int64_t>(::ftello(fp));
}

absl::StatusOr<absl::string_view> GetUserHome() {
  static const auto* const kUserHome =
      new std::string(absl::NullSafeStringView(std::getenv("HOME")));
  return *kUserHome;
}

}  // namespace internal
}  // namespace filesystem
}  // namespace mecari
