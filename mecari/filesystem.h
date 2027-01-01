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

#ifndef MECARI_FILESYSTEM_H_
#define MECARI_FILESYSTEM_H_

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "gloop/util/status/status.h"
#include "google/protobuf/message.h"

namespace mecari {
namespace filesystem {

class ReadableFile {
 public:
  ReadableFile() = default;
  virtual ~ReadableFile() = default;

  // Reads the next line into `line` (without the trailing '\n'). Returns true
  // if a line was read, false on EOF, or an error status.
  virtual absl::StatusOr<bool> ReadLine(std::string& line) = 0;

  virtual absl::Status ReadAll(std::string& contents) = 0;
  virtual absl::Status ReadAll(std::vector<std::uint8_t>& contents) = 0;

  // Reads up to `max_bytes` bytes into `buf`. Returns the number of bytes read
  // (0 on EOF), or an error status.
  virtual absl::StatusOr<std::size_t> Read(std::uint8_t* buf,
                                           std::size_t max_bytes) = 0;

  // Returns the total byte size of the file if seekable and known.
  virtual std::optional<std::size_t> Size() { return std::nullopt; }

  // Seeks to an absolute byte offset from the start of the file. Returns false
  // if seeking is unsupported or fails.
  virtual bool Seek(std::size_t offset) { return false; }

  // Temporary compatibility shims; remove once tenji migrates.
  absl::Status status() const { return legacy_status_; }
  bool ReadLine(std::string* line) {
    if (!legacy_status_.ok()) return false;
    const absl::StatusOr<bool> has_line = ReadLine(*line);
    if (!has_line.ok()) {
      legacy_status_ = has_line.status();
      return false;
    }
    return *has_line;
  }

 private:
  absl::Status legacy_status_;
};

class WritableFile {
 public:
  WritableFile() = default;
  virtual ~WritableFile() = default;

  virtual absl::Status Write(absl::string_view text) = 0;
  virtual absl::Status Write(absl::Span<const std::uint8_t> data) {
    return Write(absl::string_view(reinterpret_cast<const char*>(data.data()),
                                   data.size()));
  }
  virtual absl::Status WriteLine(absl::string_view text) = 0;

  // Flushes buffered data and closes the underlying file. Subsequent calls to
  // Write* or Close return FailedPreconditionError. Destroying an unclosed
  // handle without a prior failed write may abort if flushing or closing fails.
  virtual absl::Status Close() = 0;

  // Temporary compatibility shims; remove once tenji migrates.
  absl::Status status() const { return legacy_status_; }
  bool WriteString(absl::string_view text) {
    if (!legacy_status_.ok()) return false;
    legacy_status_ = Write(text);
    return legacy_status_.ok();
  }

 private:
  absl::Status legacy_status_;
};

absl::StatusOr<std::unique_ptr<ReadableFile>> NewReadableFile(
    absl::string_view filename, bool is_binary = false);

absl::StatusOr<std::unique_ptr<WritableFile>> NewWritableFile(
    absl::string_view filename, bool is_binary = false);

// Temporary compatibility shims; remove once tenji migrates.
inline absl::StatusOr<std::unique_ptr<ReadableFile>> NewReadableFileAsStatusOr(
    absl::string_view filename, bool is_binary = false) {
  return NewReadableFile(filename, is_binary);
}

inline absl::StatusOr<std::unique_ptr<WritableFile>> NewWritableFileAsStatusOr(
    absl::string_view filename, bool is_binary = false) {
  return NewWritableFile(filename, is_binary);
}

std::unique_ptr<ReadableFile> ReadableFileFromString(std::string contents);

// If the path begins with a `~/`, expand it to the user's home directory.
absl::StatusOr<std::string> ExpandUserHome(absl::string_view path);

// Returns list of files matching the glob `pattern`.
// TODO: Not implemented in PG3 code. FIX ME.
absl::StatusOr<std::vector<std::string>> Match(absl::string_view pattern);

// Get contents from `filename`.
absl::Status GetContents(absl::string_view filename, std::string* str,
                         bool is_binary = false);

absl::StatusOr<std::string> GetContents(absl::string_view filename,
                                        bool is_binary = false);

absl::Status GetContents(absl::string_view filename,
                         std::vector<std::uint8_t>* contents);

absl::StatusOr<std::vector<std::uint8_t>> GetBinaryContents(
    absl::string_view filename);

// Set contens to `filename`.
absl::Status SetContents(absl::string_view filename, absl::string_view str,
                         bool is_binary = false);

absl::Status SetContents(absl::string_view filename,
                         absl::Span<const std::uint8_t> contents);

inline absl::Status SetContents(absl::string_view filename,
                                const std::uint8_t* contents,
                                std::size_t size) {
  return SetContents(filename, absl::MakeSpan(contents, size));
}

// Reads a single text formatted protobuf from a file.
absl::Status GetTextProto(absl::string_view filename,
                          google::protobuf::Message* proto);

// As above, except returns the proto in a StatusOr rather than an output
// parameter.
template <typename T>
absl::StatusOr<T> GetTextProto(absl::string_view path) {
  absl::StatusOr<T> v_or = T();
  auto status = GetTextProto(path, &v_or.value());
  if (!status.ok()) v_or = status;
  return v_or;
}

// Reads a single wire-format protobuf from a file.
absl::Status GetBinaryProto(absl::string_view filename,
                            google::protobuf::Message* proto);

// As above, except returns the proto in a StatusOr rather than an output
// parameter.
template <typename T>
absl::StatusOr<T> GetBinaryProto(absl::string_view path) {
  absl::StatusOr<T> v_or = T();
  auto status = GetBinaryProto(path, &v_or.value());
  if (!status.ok()) v_or = status;
  return v_or;
}

// Returns the part of the path before the final "/", EXCEPT:
// * If there is a single leading "/" in the path, the result will be the
//   leading "/".
// * If there is no "/" in the path, the result is the empty prefix of the
//   input string.
absl::string_view Dirname(absl::string_view path);

// Returns the part of the path after the final "/".  If there is no
// "/" in the path, the result is the same as the input.
// Note that this function's behavior differs from the Unix basename
// command if path ends with "/". For such paths, this function returns the
// empty string.
absl::string_view Basename(absl::string_view path);

// Returns the part of the basename of path prior to the final ".".  If
// there is no "." in the basename, this is equivalent to Basename(path).
absl::string_view Stem(absl::string_view path);

// Returns the part of the basename of path after the final ".".  If
// there is no "." in the basename, the result is empty.
absl::string_view Extension(absl::string_view path);

// Recursively creates the directory path.
// If the directory already exists, returns OK.
absl::Status RecursivelyCreateDir(absl::string_view path);

// Whether the given path exists (file or directory).
absl::StatusOr<bool> Exists(absl::string_view path);

// Delete the given path.  This works for both files and directories, but
// directories must be empty first.
absl::Status Delete(absl::string_view path);

}  // namespace filesystem
}  // namespace mecari
#endif  //  MECARI_FILESYSTEM_H_
