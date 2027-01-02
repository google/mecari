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

#include "mecari/filesystem_platform.h"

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
#include <share.h>
#include <stdio.h>
#include <sys/stat.h>
#include <windows.h>

#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <ios>
#include <limits>
#include <memory>
#include <ostream>
#include <string>
#include <system_error>
#include <utility>

#include "absl/status/status.h"
#include "absl/status/status_builder.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/match.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"

namespace mecari {
namespace filesystem {
namespace internal {
namespace {

absl::StatusOr<std::wstring> Utf8ToWide(absl::string_view utf8) {
  if (utf8.empty()) return std::wstring();
  if (utf8.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
    return absl::InvalidArgumentError("Path is too long.");
  }
  const int src_len = static_cast<int>(utf8.size());
  const int wide_len = ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                             utf8.data(), src_len, nullptr, 0);
  if (wide_len <= 0) {
    return absl::InvalidArgumentError("Path is not valid UTF-8.");
  }
  std::wstring wide(static_cast<std::size_t>(wide_len), L'\0');
  const int written =
      ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), src_len,
                            wide.data(), wide_len);
  if (written != wide_len) {
    return absl::InvalidArgumentError("Path is not valid UTF-8.");
  }
  return wide;
}

absl::StatusOr<std::string> WideToUtf8(const std::wstring& wide) {
  if (wide.empty()) return std::string();
  // Each UTF-16 code unit encodes to at most 3 UTF-8 bytes (surrogate pairs
  // encode to 4 bytes across 2 code units).
  if (wide.size() >
      static_cast<std::size_t>(std::numeric_limits<int>::max() / 3)) {
    return absl::InvalidArgumentError("Path is too long.");
  }
  const int src_len = static_cast<int>(wide.size());
  const int utf8_len =
      ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), src_len,
                            nullptr, 0, nullptr, nullptr);
  if (utf8_len <= 0) {
    return absl::InvalidArgumentError("Path is not valid UTF-16.");
  }
  std::string utf8(static_cast<std::size_t>(utf8_len), '\0');
  const int written =
      ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), src_len,
                            utf8.data(), utf8_len, nullptr, nullptr);
  if (written != utf8_len) {
    return absl::InvalidArgumentError("Path is not valid UTF-16.");
  }
  return utf8;
}

absl::StatusOr<std::string> GetEnvUtf8(const wchar_t* name) {
  DWORD size = ::GetEnvironmentVariableW(name, nullptr, 0);
  if (size == 0) return std::string();
  std::wstring wide;
  while (true) {
    wide.resize(size);
    const DWORD len = ::GetEnvironmentVariableW(name, wide.data(), size);
    if (len == 0) return std::string();
    if (len < size) {
      wide.resize(len);
      break;
    }
    size = len;
  }
  return WideToUtf8(wide);
}

absl::StatusOr<std::string> ResolveUserHome() {
  ABSL_ASSIGN_OR_RETURN(std::string user_profile, GetEnvUtf8(L"USERPROFILE"));
  if (!user_profile.empty()) return user_profile;
  ABSL_ASSIGN_OR_RETURN(std::string home_drive, GetEnvUtf8(L"HOMEDRIVE"));
  if (!home_drive.empty()) {
    ABSL_ASSIGN_OR_RETURN(std::string home_path, GetEnvUtf8(L"HOMEPATH"));
    if (!home_path.empty()) return absl::StrCat(home_drive, home_path);
  }
  return GetEnvUtf8(L"HOME");
}

struct BinaryModeState {
  SRWLOCK lock = SRWLOCK_INIT;
  std::size_t refcount = 0;
  int prev_mode = -1;
};

BinaryModeState* GetBinaryModeState(std::FILE* fp) {
  static BinaryModeState stdin_state;
  static BinaryModeState stdout_state;
  if (fp == stdin) return &stdin_state;
  if (fp == stdout) return &stdout_state;
  return nullptr;
}

}  // namespace

absl::StatusOr<ScopedBinaryStdio> ScopedBinaryStdio::Enable(
    std::FILE* fp, absl::string_view filename, std::ostream* flush_stream) {
  if (flush_stream != nullptr) {
    errno = 0;
    flush_stream->flush();
    const int stream_errno = errno;
    if (!flush_stream->good()) {
      return MakeIoError("flush", filename, stream_errno);
    }
    errno = 0;
    if (std::fflush(fp) != 0) {
      return MakeIoError("flush", filename, errno);
    }
  }
  const int fd = _fileno(fp);
  if (fd < 0) return ScopedBinaryStdio();
  if (BinaryModeState* state = GetBinaryModeState(fp); state != nullptr) {
    ::AcquireSRWLockExclusive(&state->lock);
    if (state->refcount == 0) {
      errno = 0;
      const int prev_mode = _setmode(fd, _O_BINARY);
      const int saved_errno = errno;
      if (prev_mode == -1) {
        ::ReleaseSRWLockExclusive(&state->lock);
        return MakeIoError("set binary mode on", filename, saved_errno);
      }
      state->prev_mode = prev_mode;
    }
    ++state->refcount;
    const int saved_prev = state->prev_mode;
    ::ReleaseSRWLockExclusive(&state->lock);
    return ScopedBinaryStdio(fp, saved_prev);
  }
  errno = 0;
  const int prev_mode = _setmode(fd, _O_BINARY);
  if (prev_mode == -1) {
    return MakeIoError("set binary mode on", filename, errno);
  }
  return ScopedBinaryStdio(fp, prev_mode);
}

void ScopedBinaryStdio::Reset() {
  if (prev_mode_ == -1) return;
  std::FILE* const fp = fp_;
  const int prev_mode = prev_mode_;
  fp_ = nullptr;
  prev_mode_ = -1;
  if (fp == nullptr) return;
  if (BinaryModeState* state = GetBinaryModeState(fp); state != nullptr) {
    ::AcquireSRWLockExclusive(&state->lock);
    if (state->refcount > 0 && --state->refcount == 0) {
      const int restore = state->prev_mode;
      state->prev_mode = -1;
      const int fd = _fileno(fp);
      if (fd >= 0 && restore != -1) (void)_setmode(fd, restore);
    }
    ::ReleaseSRWLockExclusive(&state->lock);
    return;
  }
  const int fd = _fileno(fp);
  if (fd >= 0) (void)_setmode(fd, prev_mode);
}

bool UsesWindowsStylePaths() { return true; }

absl::StatusOr<std::filesystem::path> PathFromUtf8(absl::string_view path) {
  if (absl::StrContains(path, '\0')) {
    return absl::InvalidArgumentError("Filename contains a NUL byte.");
  }
  ABSL_ASSIGN_OR_RETURN(std::wstring wide, Utf8ToWide(path));
  return std::filesystem::path(std::move(wide));
}

absl::StatusOr<std::FILE*> OpenStdioForRead(absl::string_view filename,
                                            bool is_binary) {
  ABSL_ASSIGN_OR_RETURN(const std::filesystem::path fs_path,
                        PathFromUtf8(filename));
  if (filename.empty()) {
    // Avoid triggering the UCRT invalid-parameter handler on _wfsopen(L"").
    return absl::StatusBuilder(absl::StatusCode::kNotFound)
           << "\"\": "
           << std::make_error_code(std::errc::no_such_file_or_directory)
                  .message();
  }
  errno = 0;
  std::FILE* fp =
      _wfsopen(fs_path.c_str(), is_binary ? L"rbN" : L"rN", _SH_DENYNO);
  if (fp == nullptr) {
    const int saved_errno = errno;
    // Windows rejects opening a directory before returning a handle that
    // _fstat64 can inspect.
    std::error_code dir_error;
    if (std::filesystem::is_directory(fs_path, dir_error) && !dir_error) {
      return absl::FailedPreconditionError(
          absl::StrCat("\"", filename, "\": Is a directory"));
    }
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
  if (filename.empty()) {
    // Avoid forwarding L"" through std::ofstream to _wfsopen/_wfopen, which
    // documents invoking the invalid-parameter handler on empty filenames.
    return absl::StatusBuilder(absl::StatusCode::kPermissionDenied)
           << "\"\": "
           << std::make_error_code(std::errc::no_such_file_or_directory)
                  .message();
  }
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
  const int fd = _fileno(fp);
  struct _stat64 st;
  if (fd < 0 || _fstat64(fd, &st) != 0) {
    return MakeIoError("stat", filename, errno);
  }
  return FileStat{
      .is_dir = (st.st_mode & _S_IFMT) == _S_IFDIR,
      .is_regular = (st.st_mode & _S_IFMT) == _S_IFREG,
      .size = static_cast<std::int64_t>(st.st_size),
  };
}

bool SeekFile(std::FILE* fp, std::size_t offset) {
  if (static_cast<std::uint64_t>(offset) >
      static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
    return false;
  }
  return _fseeki64(fp, static_cast<std::int64_t>(offset), SEEK_SET) == 0;
}

std::int64_t TellFile(std::FILE* fp) {
  return static_cast<std::int64_t>(_ftelli64(fp));
}

absl::StatusOr<absl::string_view> GetUserHome() {
  static const auto* const kUserHome =
      new absl::StatusOr<std::string>(ResolveUserHome());
  if (!kUserHome->ok()) return kUserHome->status();
  return **kUserHome;
}

}  // namespace internal
}  // namespace filesystem
}  // namespace mecari
