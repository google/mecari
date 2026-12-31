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

#ifndef MECARI_FLATBUFFER_VALIDATION_H_
#define MECARI_FLATBUFFER_VALIDATION_H_

#include <algorithm>
#include <cstddef>
#include <cstdint>

#include "absl/status/status.h"
#include "absl/strings/escaping.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "flatbuffers/base.h"
#include "flatbuffers/buffer.h"
#include "flatbuffers/flatbuffer_builder.h"
#include "flatbuffers/vector.h"
#include "flatbuffers/verifier.h"

namespace mecari {

inline constexpr std::size_t kMinFlatBufferHeaderWithIdentifierSize =
    sizeof(flatbuffers::uoffset_t) +
    flatbuffers::FlatBufferBuilder::kFileIdentifierLength;

// Builds verifier options with recursive nested-FlatBuffer verification
// disabled because each Mecari loader explicitly calls
// `VerifyNestedFlatBuffer()` (including pointer-alignment checks) on its direct
// children before reading `*_nested_root()`.
inline flatbuffers::Verifier::Options MakeFlatBufferVerifierOptions(
    flatbuffers::uoffset_t max_tables = 1000000,
    std::size_t max_size = FLATBUFFERS_MAX_BUFFER_SIZE) {
  flatbuffers::Verifier::Options opts;
  opts.check_nested_flatbuffers = false;
  opts.max_tables = max_tables;
  opts.max_size = std::min<std::size_t>(max_size, FLATBUFFERS_MAX_BUFFER_SIZE);
  return opts;
}

inline absl::Status CheckFlatBufferIdentifier(const void* buffer,
                                              const char* expected,
                                              absl::string_view type_name) {
  if (buffer == nullptr) {
    return absl::InvalidArgumentError("buffer is null");
  }
  const absl::string_view actual(
      flatbuffers::GetBufferIdentifier(buffer),
      flatbuffers::FlatBufferBuilder::kFileIdentifierLength);
  if (actual != expected) {
    return absl::InvalidArgumentError(
        absl::StrCat("Invalid identifier for ", type_name, ": expected ",
                     expected, ", got ", absl::CHexEscape(actual)));
  }
  return absl::OkStatus();
}

// Verifies nullability, size, alignment, optional file identifier, and
// FlatBuffer framing for a root buffer of type `T` without recursing into
// `nested_flatbuffer` fields.
template <typename T>
absl::Status VerifyRootFlatBuffer(
    const void* buffer, std::size_t size, const char* expected_identifier,
    absl::string_view type_name, flatbuffers::uoffset_t max_tables = 1000000,
    std::size_t max_size = FLATBUFFERS_MAX_BUFFER_SIZE) {
  if (buffer == nullptr) {
    return absl::InvalidArgumentError("buffer is null");
  }
  const std::size_t min_size = expected_identifier != nullptr
                                   ? kMinFlatBufferHeaderWithIdentifierSize
                                   : 1;
  if (size < min_size) {
    return absl::InvalidArgumentError("buffer too small");
  }
  const std::size_t clamped_max_size =
      std::min<std::size_t>(max_size, FLATBUFFERS_MAX_BUFFER_SIZE);
  if (size >= clamped_max_size) {
    return absl::InvalidArgumentError(
        absl::StrCat(type_name, " buffer exceeds maximum FlatBuffer size."));
  }
  const auto* raw_data = reinterpret_cast<const std::uint8_t*>(buffer);
  if (reinterpret_cast<std::uintptr_t>(raw_data) %
          alignof(flatbuffers::uoffset_t) !=
      0) {
    return absl::InvalidArgumentError(
        absl::StrCat(type_name, " buffer is not properly aligned."));
  }
  if (expected_identifier != nullptr) {
    if (absl::Status status =
            CheckFlatBufferIdentifier(buffer, expected_identifier, type_name);
        !status.ok()) {
      return status;
    }
  }
  flatbuffers::Verifier verifier(
      raw_data, size,
      MakeFlatBufferVerifierOptions(max_tables, clamped_max_size));
  if (!verifier.VerifyBuffer<T>(expected_identifier)) {
    return absl::InvalidArgumentError(
        absl::StrCat("Invalid ", type_name, " FlatBuffer."));
  }
  return absl::OkStatus();
}

// Verifies size, root alignment, and FlatBuffer framing for a nested byte
// vector of type `T` without recursing into deeper `nested_flatbuffer` fields.
// Complexity is O(num_tables + num_strings) for `T`; `[ubyte]` and scalar
// vectors are bounds-checked in O(1).
template <typename T>
absl::Status VerifyNestedFlatBuffer(
    const flatbuffers::Vector<std::uint8_t>* vec, absl::string_view parent_name,
    absl::string_view field_name, flatbuffers::uoffset_t max_tables = 1000000,
    std::size_t max_size = FLATBUFFERS_MAX_BUFFER_SIZE) {
  const std::size_t clamped_max_size =
      std::min<std::size_t>(max_size, FLATBUFFERS_MAX_BUFFER_SIZE);
  if (vec == nullptr || vec->empty() || vec->size() >= clamped_max_size) {
    return absl::InvalidArgumentError(absl::StrCat(
        parent_name, " has invalid ", field_name, " FlatBuffer size."));
  }
  if (reinterpret_cast<std::uintptr_t>(vec->data()) %
          alignof(flatbuffers::uoffset_t) !=
      0) {
    return absl::InvalidArgumentError(absl::StrCat(
        parent_name, " has unaligned ", field_name, " FlatBuffer."));
  }
  flatbuffers::Verifier verifier(
      vec->data(), vec->size(),
      MakeFlatBufferVerifierOptions(max_tables, clamped_max_size));
  if (!verifier.VerifyBuffer<T>(nullptr)) {
    return absl::InvalidArgumentError(
        absl::StrCat(parent_name, " has invalid ", field_name, " FlatBuffer."));
  }
  return absl::OkStatus();
}

}  // namespace mecari

#endif  // MECARI_FLATBUFFER_VALIDATION_H_
