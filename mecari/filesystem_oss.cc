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

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <ostream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "absl/status/status.h"
#include "absl/status/status_builder.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "google/protobuf/message.h"
#include "mecari/filesystem.h"
#include "mecari/filesystem_platform.h"
#include "subako_nlp/textproto/textproto_parse.h"

namespace mecari {
namespace filesystem {

namespace internal {

absl::Status MakeIoError(absl::string_view op, absl::string_view filename,
                         int saved_errno) {
  if (saved_errno != 0) {
    return absl::ErrnoToStatus(
        saved_errno, absl::StrCat("Failed to ", op, " \"", filename, "\""));
  }
  return absl::InternalError(
      absl::StrCat("Failed to ", op, " \"", filename, "\"."));
}

}  // namespace internal

namespace {

// Uses stdio instead of std::ifstream so read errors stay distinguishable from
// EOF under libc++ (whose basic_filebuf::underflow discards ferror()).
class StdioReadableFile : public ReadableFile {
 public:
  static absl::StatusOr<std::unique_ptr<ReadableFile>> Open(
      absl::string_view filename, bool is_binary) {
    if (filename == "/dev/stdin") {
      if (std::ferror(stdin)) {
        const int saved_errno = errno;
        return absl::StatusBuilder(absl::StatusCode::kNotFound)
               << "\"" << filename << "\": "
               << std::error_code(saved_errno, std::generic_category())
                      .message();
      }
      internal::ScopedBinaryStdio binary_mode;
      if (is_binary) {
        ABSL_ASSIGN_OR_RETURN(
            binary_mode, internal::ScopedBinaryStdio::Enable(stdin, filename));
      }
      return std::make_unique<StdioReadableFile>(
          std::string(filename), stdin, /*owns_file=*/false,
          /*is_regular_file=*/false, std::move(binary_mode));
    }
    ABSL_ASSIGN_OR_RETURN(std::FILE * fp,
                          internal::OpenStdioForRead(filename, is_binary));
    const absl::StatusOr<internal::FileStat> st =
        internal::StatFile(fp, filename);
    if (!st.ok()) {
      std::fclose(fp);
      return st.status();
    }
    if (st->is_dir) {
      std::fclose(fp);
      return absl::FailedPreconditionError(
          absl::StrCat("\"", filename, "\": Is a directory"));
    }
    return std::make_unique<StdioReadableFile>(
        std::string(filename), fp, /*owns_file=*/true, st->is_regular,
        internal::ScopedBinaryStdio());
  }

  StdioReadableFile(std::string filename, std::FILE* fp, bool owns_file,
                    bool is_regular_file,
                    internal::ScopedBinaryStdio binary_mode)
      : filename_(std::move(filename)),
        fp_(fp),
        owns_file_(owns_file),
        is_regular_file_(is_regular_file),
        binary_mode_(std::move(binary_mode)) {}

  ~StdioReadableFile() override {
    if (owns_file_) std::fclose(fp_);
  }

  absl::StatusOr<bool> ReadLine(std::string& line) override {
    line.clear();
    if (!owns_file_ || !is_regular_file_) {
      while (true) {
        errno = 0;
        const int ch = std::fgetc(fp_);
        const int saved_errno = errno;
        if (ch == EOF) {
          if (std::ferror(fp_)) {
            line.clear();
            return internal::MakeIoError("read", filename_, saved_errno);
          }
          return !line.empty();
        }
        if (ch == '\n') return true;
        line.push_back(static_cast<char>(ch));
      }
    }
    while (true) {
      if (buf_pos_ < buf_len_) {
        const char* start = buf_.data() + buf_pos_;
        const std::size_t avail = buf_len_ - buf_pos_;
        const void* nl = std::memchr(start, '\n', avail);
        if (nl != nullptr) {
          const std::size_t count = static_cast<const char*>(nl) - start;
          line.append(start, count);
          buf_pos_ += count + 1;
          return true;
        }
        line.append(start, avail);
        buf_pos_ = buf_len_;
      }
      const absl::StatusOr<bool> filled = FillBuffer();
      if (!filled.ok()) {
        line.clear();
        return filled.status();
      }
      if (!*filled) return !line.empty();
    }
  }

  absl::Status ReadAll(std::string& contents) override {
    return ReadAllImpl(contents);
  }

  absl::Status ReadAll(std::vector<std::uint8_t>& contents) override {
    return ReadAllImpl(contents);
  }

  absl::StatusOr<std::size_t> Read(std::uint8_t* buf,
                                   std::size_t max_bytes) override {
    if (max_bytes == 0) return 0;
    if (buf_pos_ < buf_len_) {
      const std::size_t to_copy = std::min(max_bytes, buf_len_ - buf_pos_);
      std::memcpy(buf, buf_.data() + buf_pos_, to_copy);
      buf_pos_ += to_copy;
      return to_copy;
    }
    errno = 0;
    const std::size_t got = std::fread(buf, 1, max_bytes, fp_);
    const int saved_errno = errno;
    if (std::ferror(fp_)) {
      return internal::MakeIoError("read", filename_, saved_errno);
    }
    if (got > 0) return got;
    if (std::feof(fp_)) return 0;
    return internal::MakeIoError("read", filename_, saved_errno);
  }

  std::optional<std::size_t> Size() override {
    if (!is_regular_file_ || !owns_file_) return std::nullopt;
    const absl::StatusOr<internal::FileStat> st =
        internal::StatFile(fp_, filename_);
    if (!st.ok() || st->size < 0 ||
        static_cast<std::uint64_t>(st->size) >
            std::numeric_limits<std::size_t>::max()) {
      return std::nullopt;
    }
    return static_cast<std::size_t>(st->size);
  }

  bool Seek(std::size_t offset) override {
    if (!is_regular_file_ || !owns_file_ || std::ferror(fp_)) return false;
    if (!internal::SeekFile(fp_, offset)) return false;
    buf_pos_ = 0;
    buf_len_ = 0;
    return true;
  }

 private:
  absl::StatusOr<bool> FillBuffer() {
    buf_pos_ = 0;
    errno = 0;
    buf_len_ = std::fread(buf_.data(), 1, buf_.size(), fp_);
    const int saved_errno = errno;
    if (std::ferror(fp_)) {
      buf_len_ = 0;
      return internal::MakeIoError("read", filename_, saved_errno);
    }
    return buf_len_ > 0;
  }

  template <typename Container>
  absl::Status ReadAllImpl(Container& contents) {
    if (!owns_file_) {
      return absl::UnimplementedError("ReadAll is not supported for stdin.");
    }
    contents.clear();
    if (is_regular_file_) {
      const std::optional<std::size_t> size = Size();
      if (size.has_value()) {
        const std::int64_t raw_cur = internal::TellFile(fp_);
        const std::size_t buffered = buf_len_ - buf_pos_;
        if (raw_cur >= 0 &&
            static_cast<std::uint64_t>(raw_cur) <=
                std::numeric_limits<std::size_t>::max() &&
            static_cast<std::size_t>(raw_cur) >= buffered) {
          const std::size_t pos = static_cast<std::size_t>(raw_cur) - buffered;
          const std::size_t remaining = *size > pos ? *size - pos : 0;
          constexpr std::size_t kMaxInitialReserve = 64 * 1024 * 1024;
          if (remaining > 0 && remaining <= contents.max_size()) {
            contents.reserve(std::min(remaining, kMaxInitialReserve));
          }
        }
      }
    }
    if (buf_pos_ < buf_len_) {
      contents.insert(contents.end(), buf_.data() + buf_pos_,
                      buf_.data() + buf_len_);
      buf_pos_ = buf_len_;
    }
    constexpr std::size_t kChunkSize = 64 * 1024;
    std::vector<char> chunk(kChunkSize);
    while (true) {
      errno = 0;
      const std::size_t got = std::fread(chunk.data(), 1, chunk.size(), fp_);
      const int saved_errno = errno;
      if (std::ferror(fp_)) {
        contents.clear();
        return internal::MakeIoError("read", filename_, saved_errno);
      }
      if (got > 0) {
        contents.insert(contents.end(), chunk.data(), chunk.data() + got);
        continue;
      }
      break;
    }
    return absl::OkStatus();
  }

  std::string filename_;
  std::FILE* fp_;
  bool owns_file_;
  bool is_regular_file_;
  internal::ScopedBinaryStdio binary_mode_;
  std::array<char, 4096> buf_{};
  std::size_t buf_pos_ = 0;
  std::size_t buf_len_ = 0;
};

class OstreamWritableFile : public WritableFile {
 public:
  static absl::StatusOr<std::unique_ptr<WritableFile>> Open(
      absl::string_view filename, bool is_binary) {
    if (filename == "/dev/stdout") {
      if (!std::cout) {
        const int saved_errno = errno;
        return absl::StatusBuilder(absl::StatusCode::kPermissionDenied)
               << "\"" << filename << "\": "
               << std::error_code(saved_errno, std::generic_category())
                      .message();
      }
      internal::ScopedBinaryStdio binary_mode;
      if (is_binary) {
        ABSL_ASSIGN_OR_RETURN(binary_mode, internal::ScopedBinaryStdio::Enable(
                                               stdout, filename, &std::cout));
      }
      return std::make_unique<OstreamWritableFile>(
          std::string(filename), &std::cout, std::move(binary_mode));
    }
    ABSL_ASSIGN_OR_RETURN(std::unique_ptr<std::ofstream> ofs,
                          internal::OpenWritable(filename, is_binary));
    return std::make_unique<OstreamWritableFile>(std::string(filename),
                                                 std::move(ofs));
  }

  OstreamWritableFile(std::string filename, std::ostream* os,
                      internal::ScopedBinaryStdio binary_mode)
      : filename_(std::move(filename)),
        os_(os),
        binary_mode_(std::move(binary_mode)) {}

  OstreamWritableFile(std::string filename,
                      std::unique_ptr<std::ofstream> owned_os)
      : filename_(std::move(filename)),
        owned_os_(std::move(owned_os)),
        os_(owned_os_.get()) {}

  ~OstreamWritableFile() override {
    if (binary_mode_.active()) {
      if (os_ != nullptr) os_->flush();
      binary_mode_.Reset();
    }
  }

  using WritableFile::Write;

  absl::Status Write(absl::string_view text) override {
    if (os_ == nullptr) {
      return absl::FailedPreconditionError("File is already closed.");
    }
    if (text.empty()) return absl::OkStatus();
    errno = 0;
    os_->write(text.data(), text.size());
    const int saved_errno = errno;
    if (!os_->good()) {
      return internal::MakeIoError("write", filename_, saved_errno);
    }
    return absl::OkStatus();
  }

  absl::Status WriteLine(absl::string_view text) override {
    ABSL_RETURN_IF_ERROR(Write(text));
    return Write("\n");
  }

  absl::Status Close() override {
    if (os_ == nullptr) {
      return absl::FailedPreconditionError("File is already closed.");
    }
    std::ostream* const os = os_;
    os_ = nullptr;
    if (owned_os_ == nullptr) {
      errno = 0;
      os->flush();
      const int saved_errno = errno;
      const bool ok = os->good();
      binary_mode_.Reset();
      if (!ok) return internal::MakeIoError("flush", filename_, saved_errno);
      return absl::OkStatus();
    }
    std::unique_ptr<std::ofstream> ofs = std::move(owned_os_);
    errno = 0;
    ofs->close();
    const int saved_errno = errno;
    if (ofs->fail() || ofs->bad()) {
      return internal::MakeIoError("close", filename_, saved_errno);
    }
    return absl::OkStatus();
  }

 private:
  std::string filename_;
  std::unique_ptr<std::ofstream> owned_os_;
  std::ostream* os_ = nullptr;
  internal::ScopedBinaryStdio binary_mode_;
};

// Return the parts of the basename of path, split on the final ".".
// If there is no "." in the basename or "." is the final character in the
// basename, the second value will be empty.
std::pair<absl::string_view, absl::string_view> SplitBasename(
    absl::string_view path) {
  path = Basename(path);
  const auto pos = path.find_last_of('.');
  if (pos == absl::string_view::npos)
    return std::make_pair(path, absl::ClippedSubstr(path, path.size(), 0));
  return std::make_pair(path.substr(0, pos),
                        absl::ClippedSubstr(path, pos + 1));
}

}  // namespace

absl::StatusOr<std::unique_ptr<ReadableFile>> NewReadableFile(
    absl::string_view filename, bool is_binary) {
  return StdioReadableFile::Open(filename, is_binary);
}

absl::StatusOr<std::unique_ptr<WritableFile>> NewWritableFile(
    absl::string_view filename, bool is_binary) {
  return OstreamWritableFile::Open(filename, is_binary);
}

absl::StatusOr<std::string> ExpandUserHome(absl::string_view path) {
  const bool windows_style = internal::UsesWindowsStylePaths();
  if (!internal::HasUserHomePrefix(path, windows_style)) {
    return std::string(path);
  }
  ABSL_ASSIGN_OR_RETURN(const absl::string_view home, internal::GetUserHome());
  return internal::ExpandUserHomeWith(path, home, windows_style);
}

absl::StatusOr<std::vector<std::string>> Match(absl::string_view pattern) {
  ABSL_RETURN_IF_ERROR(internal::PathFromUtf8(pattern).status());
  // TODO: Implement file glob.
  return std::vector<std::string>{{std::string(pattern)}};
}

absl::Status GetTextProto(absl::string_view filename,
                          google::protobuf::Message* proto) {
  std::string contents;
  // Read in binary mode so Windows text-mode translation does not treat 0x1A
  // (Ctrl-Z) as EOF; the protobuf text-format tokenizer already handles CRLF.
  ABSL_RETURN_IF_ERROR(GetContents(filename, &contents, /*is_binary=*/true));
  ABSL_RETURN_IF_ERROR(subako_nlp::ParseProtoTextFormat(contents, proto))
      << "in file '" << filename << "'";
  return absl::OkStatus();
}

absl::Status GetBinaryProto(absl::string_view filename,
                            google::protobuf::Message* proto) {
  std::string contents;
  ABSL_RETURN_IF_ERROR(GetContents(filename, &contents, /*is_binary=*/true));
  if (!proto->ParseFromString(contents)) {
    return absl::FailedPreconditionError(absl::StrCat(
        "Could not parse file contents of ", filename,
        " as wire-format protobuf of type ", proto->GetTypeName()));
  }
  if (!proto->IsInitialized()) {
    return absl::FailedPreconditionError(absl::StrCat(
        "Could not parse file contents of ", filename,
        ", result uninitialized: ", proto->InitializationErrorString()));
  }
  return absl::OkStatus();
}

absl::string_view Dirname(absl::string_view path) {
  return internal::SplitPath(path, internal::UsesWindowsStylePaths()).first;
}

absl::string_view Basename(absl::string_view path) {
  return internal::SplitPath(path, internal::UsesWindowsStylePaths()).second;
}

absl::string_view Stem(absl::string_view path) {
  return SplitBasename(path).first;
}

absl::string_view Extension(absl::string_view path) {
  return SplitBasename(path).second;
}

absl::Status RecursivelyCreateDir(absl::string_view path) {
  ABSL_ASSIGN_OR_RETURN(const std::filesystem::path fs_path,
                        internal::PathFromUtf8(path));
  std::error_code error;
  std::filesystem::create_directories(fs_path, error);
  if (error) {
    return absl::InternalError(absl::StrCat(
        "std::filesystem::create_directories failed: ", error.message()));
  }
  return absl::OkStatus();
}

absl::StatusOr<bool> Exists(absl::string_view path) {
  ABSL_ASSIGN_OR_RETURN(const std::filesystem::path fs_path,
                        internal::PathFromUtf8(path));
  std::error_code error;
  const bool result = std::filesystem::exists(fs_path, error);
  if (error)
    return absl::InternalError(
        absl::StrCat("std::filesystem::exists failed: ", error.message()));
  return result;
}

absl::Status Delete(absl::string_view path) {
  ABSL_ASSIGN_OR_RETURN(const std::filesystem::path fs_path,
                        internal::PathFromUtf8(path));
  std::error_code error;
  std::filesystem::remove(fs_path, error);
  if (error)
    return absl::InternalError(
        absl::StrCat("std::filesystem::remove failed: ", error.message()));
  return absl::OkStatus();
}

}  // namespace filesystem
}  // namespace mecari
