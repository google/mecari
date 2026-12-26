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

#ifndef MECARI_IMPORTERS_DICTIONARY_EXCLUDE_H_
#define MECARI_IMPORTERS_DICTIONARY_EXCLUDE_H_

#include <cstddef>
#include <string>
#include <utility>

#include "absl/container/flat_hash_set.h"
#include "absl/hash/hash.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"

namespace mecari::import {

using SurfacePronPair = std::pair<std::string, std::string>;

struct SurfacePronHash {
  using is_transparent = void;

  std::size_t operator()(
      std::pair<absl::string_view, absl::string_view> pair) const {
    return absl::HashOf(pair.first, pair.second);
  }
};

struct SurfacePronEq {
  using is_transparent = void;

  bool operator()(std::pair<absl::string_view, absl::string_view> lhs,
                  std::pair<absl::string_view, absl::string_view> rhs) const {
    return lhs == rhs;
  }
};

using SurfacePronSet =
    absl::flat_hash_set<SurfacePronPair, SurfacePronHash, SurfacePronEq>;

struct DictionaryExcludeList {
  // Excludes all dictionary entries with a matching surface.
  absl::flat_hash_set<std::string> surfaces;
  // Excludes dictionary entries matching an exact (surface, pron) pair.
  SurfacePronSet surface_prons;

  bool Contains(absl::string_view surface, absl::string_view pron) const {
    return surfaces.contains(surface) ||
           surface_prons.contains(
               std::pair<absl::string_view, absl::string_view>{surface, pron});
  }

  bool empty() const { return surfaces.empty() && surface_prons.empty(); }

  std::size_t size() const { return surfaces.size() + surface_prons.size(); }
};

// Loads excluded dictionary entries from a comma-separated list of UTF-8 TSV
// file paths. Blank lines and lines starting with '#' are ignored.
//
// When `allow_surface_only` is false, each non-comment line must contain
// exactly two non-empty tab-separated columns: surface<TAB>pron.
// When `allow_surface_only` is true, each non-comment line may contain either
// one non-empty column (surface, excluding all readings of that surface) or two
// non-empty tab-separated columns (surface<TAB>pron).
//
// Returns an empty list when `paths` is empty.
absl::StatusOr<DictionaryExcludeList> LoadDictionaryExcludeList(
    absl::string_view paths, bool allow_surface_only = false);

}  // namespace mecari::import

#endif  // MECARI_IMPORTERS_DICTIONARY_EXCLUDE_H_
