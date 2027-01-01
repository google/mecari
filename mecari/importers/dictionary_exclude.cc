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

#include "mecari/importers/dictionary_exclude.h"

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/ascii.h"
#include "absl/strings/match.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/str_split.h"
#include "absl/strings/string_view.h"
#include "mecari/filesystem.h"

namespace mecari::import {

absl::StatusOr<DictionaryExcludeList> LoadDictionaryExcludeList(
    absl::string_view paths, bool allow_surface_only) {
  DictionaryExcludeList excluded;
  if (paths.empty()) return excluded;

  for (const absl::string_view raw_path : absl::StrSplit(paths, ',')) {
    const absl::string_view path = absl::StripAsciiWhitespace(raw_path);
    if (path.empty()) {
      return absl::InvalidArgumentError(absl::StrCat(
          "Empty path in excluded entries TSV list: '", paths, "'"));
    }
    ABSL_ASSIGN_OR_RETURN(std::unique_ptr<filesystem::ReadableFile> input,
                          filesystem::NewReadableFile(path));
    std::string raw_line;
    std::size_t line_num = 0;
    while (true) {
      ABSL_ASSIGN_OR_RETURN(const bool has_line, input->ReadLine(raw_line));
      if (!has_line) break;
      ++line_num;
      absl::string_view line = raw_line;
      if (!line.empty() && line.back() == '\r') {
        line.remove_suffix(1);
      }
      const absl::string_view trimmed = absl::StripAsciiWhitespace(line);
      if (trimmed.empty() || absl::StartsWith(trimmed, "#")) continue;

      const std::vector<absl::string_view> columns = absl::StrSplit(line, '\t');
      if (columns.size() == 1 && allow_surface_only) {
        excluded.surfaces.emplace(columns[0]);
      } else if (columns.size() == 2 &&
                 !absl::StripAsciiWhitespace(columns[0]).empty() &&
                 !absl::StripAsciiWhitespace(columns[1]).empty()) {
        excluded.surface_prons.emplace(std::string(columns[0]),
                                       std::string(columns[1]));
      } else {
        return absl::InvalidArgumentError(absl::StrCat(
            "Malformed excluded entry at ", path, ":", line_num,
            allow_surface_only
                ? " (expected 1 or 2 non-empty tab-separated columns): '"
                : " (expected 2 non-empty tab-separated columns): '",
            line, "'"));
      }
    }
  }
  return excluded;
}

}  // namespace mecari::import
