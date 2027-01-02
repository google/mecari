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

#ifndef MECARI_FILESYSTEM_PLATFORM_H_
#define MECARI_FILESYSTEM_PLATFORM_H_

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <ostream>

#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"

namespace mecari {
namespace filesystem {
namespace internal {

struct FileStat {
  bool is_dir = false;
  bool is_regular = false;
  std::int64_t size = -1;
};

// Switches a standard C stream (stdin/stdout) to binary mode for the lifetime
// of this guard, restoring the previous mode once the last active guard for
// that stream is reset or destroyed (reference-counted for stdin/stdout on
// Windows). No-op on POSIX.
class ScopedBinaryStdio {
 public:
  ScopedBinaryStdio() = default;
  ScopedBinaryStdio(const ScopedBinaryStdio&) = delete;
  ScopedBinaryStdio& operator=(const ScopedBinaryStdio&) = delete;
  ScopedBinaryStdio(ScopedBinaryStdio&& other) noexcept
      : fp_(other.fp_), prev_mode_(other.prev_mode_) {
    other.fp_ = nullptr;
    other.prev_mode_ = -1;
  }
  ScopedBinaryStdio& operator=(ScopedBinaryStdio&& other) noexcept {
    if (this != &other) {
      Reset();
      fp_ = other.fp_;
      prev_mode_ = other.prev_mode_;
      other.fp_ = nullptr;
      other.prev_mode_ = -1;
    }
    return *this;
  }
  ~ScopedBinaryStdio() { Reset(); }

  // Enables binary mode on `fp`. On platforms that switch stream mode, when
  // `flush_stream` is non-null (output streams only), flushes both
  // `flush_stream` and `fp` first and returns an error if flushing fails.
  static absl::StatusOr<ScopedBinaryStdio> Enable(
      std::FILE* fp, absl::string_view filename,
      std::ostream* flush_stream = nullptr);

  bool active() const { return prev_mode_ != -1; }

  // Restores the previous stream mode if active, without flushing.
  void Reset();

 private:
  ScopedBinaryStdio(std::FILE* fp, int prev_mode)
      : fp_(fp), prev_mode_(prev_mode) {}

  std::FILE* fp_ = nullptr;
  int prev_mode_ = -1;
};

// Returns true when the platform uses Windows-style path separators (`/` and
// `\`) and drive-letter prefixes.
bool UsesWindowsStylePaths();

// Formats an I/O failure using `saved_errno` when non-zero, or InternalError.
absl::Status MakeIoError(absl::string_view op, absl::string_view filename,
                         int saved_errno);

// Converts `path` to a `std::filesystem::path`, rejecting embedded NUL bytes.
// On Windows, `path` must be valid UTF-8; on POSIX, raw bytes are preserved.
absl::StatusOr<std::filesystem::path> PathFromUtf8(absl::string_view path);

// Opens `filename` for reading via stdio. Returns FailedPreconditionError if
// `filename` is a directory on platforms that reject opening directories before
// returning a handle.
absl::StatusOr<std::FILE*> OpenStdioForRead(absl::string_view filename,
                                            bool is_binary);

// Opens `filename` for writing.
absl::StatusOr<std::unique_ptr<std::ofstream>> OpenWritable(
    absl::string_view filename, bool is_binary);

// Queries metadata for an open stdio stream.
absl::StatusOr<FileStat> StatFile(std::FILE* fp, absl::string_view filename);

// Seeks `fp` to an absolute byte offset from the start of the file.
bool SeekFile(std::FILE* fp, std::size_t offset);

// Returns the current byte offset of `fp`, or a negative value on failure.
std::int64_t TellFile(std::FILE* fp);

// Returns the cached user home directory (UTF-8 on Windows), or an empty
// string_view if unset. Returns InvalidArgumentError on Windows if the selected
// environment variable contains invalid UTF-16.
absl::StatusOr<absl::string_view> GetUserHome();

}  // namespace internal
}  // namespace filesystem
}  // namespace mecari

#endif  // MECARI_FILESYSTEM_PLATFORM_H_
