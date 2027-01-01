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

#include <sys/stat.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <ios>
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
#include "absl/strings/match.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "google/protobuf/message.h"
#include "subako_nlp/textproto/textproto_parse.h"

namespace mecari {
namespace filesystem {

namespace {

bool HasEmbeddedNul(absl::string_view filename) {
  return absl::StrContains(filename, '\0');
}

absl::Status MakeIoError(absl::string_view op, absl::string_view filename,
                         int saved_errno) {
  if (saved_errno != 0) {
    return absl::ErrnoToStatus(
        saved_errno, absl::StrCat("Failed to ", op, " \"", filename, "\""));
  }
  return absl::InternalError(
      absl::StrCat("Failed to ", op, " \"", filename, "\"."));
}

// Uses stdio instead of std::ifstream so read errors stay distinguishable from
// EOF under libc++ (whose basic_filebuf::underflow discards ferror()).
class PosixReadableFile : public ReadableFile {
 public:
  static absl::StatusOr<std::unique_ptr<ReadableFile>> Open(
      absl::string_view filename, bool is_binary) {
    if (HasEmbeddedNul(filename)) {
      return absl::InvalidArgumentError("Filename contains a NUL byte.");
    }
    std::string path(filename);
    if (filename == "/dev/stdin") {
      if (std::ferror(stdin)) {
        const int saved_errno = errno;
        return absl::StatusBuilder(absl::StatusCode::kNotFound)
               << "\"" << filename << "\": "
               << std::error_code(saved_errno, std::generic_category())
                      .message();
      }
      return std::make_unique<PosixReadableFile>(std::move(path), stdin,
                                                 /*owns_file=*/false,
                                                 /*is_regular_file=*/false);
    }
    errno = 0;
    std::FILE* fp = std::fopen(path.c_str(), is_binary ? "rb" : "r");
    if (fp == nullptr) {
      const int saved_errno = errno;
      return absl::StatusBuilder(absl::StatusCode::kNotFound)
             << "\"" << filename << "\": "
             << std::error_code(saved_errno, std::generic_category()).message();
    }
    struct stat st;
    if (::fstat(::fileno(fp), &st) != 0) {
      const int saved_errno = errno;
      std::fclose(fp);
      return MakeIoError("stat", filename, saved_errno);
    }
    if (S_ISDIR(st.st_mode)) {
      std::fclose(fp);
      return absl::FailedPreconditionError(
          absl::StrCat("\"", filename, "\": Is a directory"));
    }
    const bool is_regular_file = S_ISREG(st.st_mode);
    return std::make_unique<PosixReadableFile>(
        std::move(path), fp, /*owns_file=*/true, is_regular_file);
  }

  PosixReadableFile(std::string filename, std::FILE* fp, bool owns_file,
                    bool is_regular_file)
      : filename_(std::move(filename)),
        fp_(fp),
        owns_file_(owns_file),
        is_regular_file_(is_regular_file) {}

  ~PosixReadableFile() override {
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
            return MakeIoError("read", filename_, saved_errno);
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
    if (std::ferror(fp_)) return MakeIoError("read", filename_, saved_errno);
    if (got > 0) return got;
    if (std::feof(fp_)) return 0;
    return MakeIoError("read", filename_, saved_errno);
  }

  std::optional<std::size_t> Size() override {
    if (!is_regular_file_ || !owns_file_) return std::nullopt;
    struct stat st;
    if (::fstat(::fileno(fp_), &st) != 0 || st.st_size < 0 ||
        static_cast<std::uint64_t>(st.st_size) >
            std::numeric_limits<std::size_t>::max()) {
      return std::nullopt;
    }
    return static_cast<std::size_t>(st.st_size);
  }

  bool Seek(std::size_t offset) override {
    if (!is_regular_file_ || !owns_file_ || std::ferror(fp_)) return false;
    if (offset > static_cast<std::size_t>(std::numeric_limits<long>::max())) {
      return false;
    }
    if (std::fseek(fp_, static_cast<long>(offset), SEEK_SET) != 0) {
      return false;
    }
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
      return MakeIoError("read", filename_, saved_errno);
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
        const auto raw_cur = std::ftell(fp_);
        const std::size_t buffered = buf_len_ - buf_pos_;
        if (raw_cur >= 0 && static_cast<std::size_t>(raw_cur) >= buffered) {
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
        return MakeIoError("read", filename_, saved_errno);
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
  std::array<char, 4096> buf_{};
  std::size_t buf_pos_ = 0;
  std::size_t buf_len_ = 0;
};

class PosixWritableFile : public WritableFile {
 public:
  static absl::StatusOr<std::unique_ptr<WritableFile>> Open(
      absl::string_view filename, bool is_binary) {
    if (HasEmbeddedNul(filename)) {
      return absl::InvalidArgumentError("Filename contains a NUL byte.");
    }
    std::string path(filename);
    if (filename == "/dev/stdout") {
      if (!std::cout) {
        const int saved_errno = errno;
        return absl::StatusBuilder(absl::StatusCode::kPermissionDenied)
               << "\"" << filename << "\": "
               << std::error_code(saved_errno, std::generic_category())
                      .message();
      }
      return std::make_unique<PosixWritableFile>(std::move(path), &std::cout);
    }
    errno = 0;
    auto ofs = std::make_unique<std::ofstream>(
        std::filesystem::path(filename.begin(), filename.end()),
        is_binary ? std::ios::binary | std::ios::out : std::ios::out);
    const int saved_errno = errno;
    if (!*ofs) {
      return absl::StatusBuilder(absl::StatusCode::kPermissionDenied)
             << "\"" << filename << "\": "
             << std::error_code(saved_errno, std::generic_category()).message();
    }
    return std::make_unique<PosixWritableFile>(std::move(path), std::move(ofs));
  }

  PosixWritableFile(std::string filename, std::ostream* os)
      : filename_(std::move(filename)), os_(os) {}

  PosixWritableFile(std::string filename,
                    std::unique_ptr<std::ofstream> owned_os)
      : filename_(std::move(filename)),
        owned_os_(std::move(owned_os)),
        os_(owned_os_.get()) {}

  using WritableFile::Write;

  absl::Status Write(absl::string_view text) override {
    if (os_ == nullptr) {
      return absl::FailedPreconditionError("File is already closed.");
    }
    if (text.empty()) return absl::OkStatus();
    errno = 0;
    os_->write(text.data(), text.size());
    const int saved_errno = errno;
    if (!os_->good()) return MakeIoError("write", filename_, saved_errno);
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
      if (!os->good()) return MakeIoError("flush", filename_, saved_errno);
      return absl::OkStatus();
    }
    std::unique_ptr<std::ofstream> ofs = std::move(owned_os_);
    errno = 0;
    ofs->close();
    const int saved_errno = errno;
    if (ofs->fail() || ofs->bad()) {
      return MakeIoError("close", filename_, saved_errno);
    }
    return absl::OkStatus();
  }

 private:
  std::string filename_;
  std::unique_ptr<std::ofstream> owned_os_;
  std::ostream* os_ = nullptr;
};

using DefaultReadableFile = PosixReadableFile;
using DefaultWritableFile = PosixWritableFile;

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

absl::StatusOr<std::unique_ptr<ReadableFile>> NewReadableFile(
    absl::string_view filename, bool is_binary) {
  return DefaultReadableFile::Open(filename, is_binary);
}

absl::StatusOr<std::unique_ptr<WritableFile>> NewWritableFile(
    absl::string_view filename, bool is_binary) {
  return DefaultWritableFile::Open(filename, is_binary);
}

std::unique_ptr<ReadableFile> ReadableFileFromString(std::string contents) {
  return std::make_unique<StringReadableFile>(std::move(contents));
}

namespace {

absl::string_view GetUserHome() {
  static const absl::string_view kUserHome =
      absl::NullSafeStringView(std::getenv("HOME"));
  return kUserHome;
}

}  // namespace

absl::StatusOr<std::string> ExpandUserHome(absl::string_view path) {
  if (!absl::StartsWith(path, "~/")) return std::string(path);
  const absl::string_view home = GetUserHome();
  if (home.empty())
    return absl::FailedPreconditionError(
        "Cannot resolve the user's $HOME directory");
  return absl::StrCat(home, path.substr(1));
}

absl::StatusOr<std::vector<std::string>> Match(absl::string_view pattern) {
  // TODO: Implement file glob.
  return std::vector<std::string>{{std::string(pattern)}};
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

absl::Status GetTextProto(absl::string_view filename,
                          google::protobuf::Message* proto) {
  std::string contents;
  ABSL_RETURN_IF_ERROR(GetContents(filename, &contents));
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

namespace {

std::pair<absl::string_view, absl::string_view> SplitPath(
    absl::string_view path) {
  const auto pos = path.find_last_of('/');

  // Handle the case with no '/' in 'path'.
  if (pos == absl::string_view::npos)
    return std::make_pair(path.substr(0, 0), path);

  // Handle the case with a single leading '/' in 'path'.
  if (pos == 0)
    return std::make_pair(path.substr(0, 1), absl::ClippedSubstr(path, 1));

  return std::make_pair(path.substr(0, pos),
                        absl::ClippedSubstr(path, pos + 1));
}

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

absl::string_view Dirname(absl::string_view path) {
  return SplitPath(path).first;
}

absl::string_view Basename(absl::string_view path) {
  return SplitPath(path).second;
}

absl::string_view Stem(absl::string_view path) {
  return SplitBasename(path).first;
}

absl::string_view Extension(absl::string_view path) {
  return SplitBasename(path).second;
}

absl::Status RecursivelyCreateDir(absl::string_view path) {
  std::error_code error;
  std::filesystem::create_directories({path.begin(), path.end()}, error);
  if (error) {
    return absl::InternalError(absl::StrCat(
        "std::filesystem::create_directories failed: ", error.message()));
  }
  return absl::OkStatus();
}

absl::StatusOr<bool> Exists(absl::string_view path) {
  std::error_code error;
  const bool result =
      std::filesystem::exists({path.begin(), path.end()}, error);
  if (error)
    return absl::InternalError(
        absl::StrCat("std::filesystem::exists failed: ", error.message()));
  return result;
}

absl::Status Delete(absl::string_view path) {
  std::error_code error;
  std::filesystem::remove({path.begin(), path.end()}, error);
  if (error)
    return absl::InternalError(
        absl::StrCat("std::filesystem::remove failed: ", error.message()));
  return absl::OkStatus();
}

}  // namespace filesystem
}  // namespace mecari
