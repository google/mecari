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

#include "mecari/pron_converter/pron_aligner_data_file_loader.h"

#include <cstdint>
#include <memory>
#include <string>
#include <utility>

#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "mecari/filesystem.h"
#include "mecari/pron_converter/pron_aligner_data.h"

namespace mecari::japanese_pron_aligner {

absl::StatusOr<OwnedPronAlignerData> OwnedPronAlignerData::Build(
    std::unique_ptr<std::string> buffer) {
  if (buffer == nullptr) {
    return absl::InvalidArgumentError("PronAlignerData buffer is null");
  }
  ABSL_ASSIGN_OR_RETURN(
      PronAlignerData data,
      PronAlignerData::FromFlatBuffer(absl::MakeSpan(
          reinterpret_cast<const uint8_t*>(buffer->data()), buffer->size())));
  return OwnedPronAlignerData(std::move(buffer), std::move(data));
}

absl::StatusOr<OwnedPronAlignerData> LoadPronAlignerDataFromFile(
    absl::string_view filename) {
  auto buf = std::make_unique<std::string>();
  ABSL_ASSIGN_OR_RETURN(
      auto input, filesystem::NewReadableFile(filename, /*is_binary=*/true));
  ABSL_RETURN_IF_ERROR(input->ReadAll(*buf));
  return OwnedPronAlignerData::Build(std::move(buf));
}

}  // namespace mecari::japanese_pron_aligner
