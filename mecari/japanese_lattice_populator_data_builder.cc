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

#include "mecari/japanese_lattice_populator_data_builder.h"

#include <cstddef>
#include <cstdint>
#include <string>

#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "flatbuffers/buffer.h"
#include "flatbuffers/flatbuffer_builder.h"
#include "flatbuffers/vector.h"
#include "mecari/filesystem.h"
#include "mecari/japanese_lattice_populator.lite.fbs.h"
#include "subako_nlp/flatbuffers/flatbuffers_build.h"

namespace mecari {

namespace {

using ::subako_nlp::CreateVectorFromFlatBufferBuilder;

// NOTE: Size-prefixed flatbuffers should not be stored as nested flatbuffers
// because that messes up the alignment.
//
// If the file was saved as a size-prefixed flatbuffer, removing the 4-byte
// size prefix would shift the alignment by 4, breaking fields which require
// 8-byte alignment. See
// https://github.com/dvidelabs/flatcc/blob/master/doc/binary-format.md#nested-flatbuffers
//
// The size of a nested flatbuffer is available via the vector size.
absl::StatusOr<flatbuffers::Offset<flatbuffers::Vector<std::uint8_t>>>
CreateVectorFromFile(absl::string_view path,
                     flatbuffers::FlatBufferBuilder* fbb,
                     std::size_t alignment = 8) {
  std::string contents;
  ABSL_RETURN_IF_ERROR(
      filesystem::GetContents(path, &contents, /*is_binary=*/true));
  fbb->ForceVectorAlignment(contents.size(), sizeof(std::uint8_t), alignment);
  return fbb->CreateVector(
      reinterpret_cast<const std::uint8_t*>(contents.data()), contents.size());
}

}  // namespace

absl::StatusOr<flatbuffers::Offset<flatbuffers::Vector<std::uint8_t>>>
BuildNestedJapaneseLatticePopulatorDataFromFiles(
    const flatbuffers::FlatBufferBuilder& dictionary_fbb,
    absl::string_view japanese_suffix_word_verbalizer_data_path,
    absl::string_view japanese_monetary_data_path,
    absl::string_view time_zone_data_path,
    absl::string_view foreign_to_kana_model_path,
    JapaneseOutputType output_type, flatbuffers::FlatBufferBuilder* fbb) {
  flatbuffers::FlatBufferBuilder lattice_populator_fbb;
  const auto dictionary_offset =
      CreateVectorFromFlatBufferBuilder(dictionary_fbb, &lattice_populator_fbb);
  ABSL_ASSIGN_OR_RETURN(
      const auto japanese_suffix_word_verbalizer_offset,
      CreateVectorFromFile(japanese_suffix_word_verbalizer_data_path,
                           &lattice_populator_fbb));
  flatbuffers::Offset<flatbuffers::Vector<std::uint8_t>>
      foreign_to_kana_model_data_offset = {0};
  if (!foreign_to_kana_model_path.empty()) {
    ABSL_ASSIGN_OR_RETURN(
        foreign_to_kana_model_data_offset,
        CreateVectorFromFile(foreign_to_kana_model_path, &lattice_populator_fbb,
                             /*alignment=*/8));
  }
  ABSL_ASSIGN_OR_RETURN(const auto japanese_monetary_data_offset,
                        CreateVectorFromFile(japanese_monetary_data_path,
                                             &lattice_populator_fbb));
  ABSL_ASSIGN_OR_RETURN(
      const auto time_zone_data_offset,
      CreateVectorFromFile(time_zone_data_path, &lattice_populator_fbb));

  lattice_populator_fbb.Finish(CreateJapaneseLatticePopulatorData(
      lattice_populator_fbb, japanese_suffix_word_verbalizer_offset,
      japanese_monetary_data_offset, time_zone_data_offset, dictionary_offset,
      output_type, foreign_to_kana_model_data_offset));

  return CreateVectorFromFlatBufferBuilder(lattice_populator_fbb, fbb);
}

flatbuffers::Offset<flatbuffers::Vector<std::uint8_t>>
BuildNestedJapaneseLatticePopulatorDataWithDictionary(
    const JapaneseLatticePopulatorData& base_populator,
    const flatbuffers::FlatBufferBuilder& dictionary_fbb,
    flatbuffers::FlatBufferBuilder& fbb) {
  flatbuffers::FlatBufferBuilder lattice_populator_fbb;
  const auto copy_optional_vector =
      [&lattice_populator_fbb](const flatbuffers::Vector<std::uint8_t>* vec)
      -> flatbuffers::Offset<flatbuffers::Vector<std::uint8_t>> {
    if (vec == nullptr) return {0};
    return subako_nlp::CreateVectorFromVector(vec, &lattice_populator_fbb);
  };
  const auto dictionary_offset =
      CreateVectorFromFlatBufferBuilder(dictionary_fbb, &lattice_populator_fbb);
  const auto suffix_word_verbalizer_offset =
      copy_optional_vector(base_populator.suffix_word_verbalizer());
  const auto monetary_data_offset =
      copy_optional_vector(base_populator.monetary_data());
  const auto time_zone_data_offset =
      copy_optional_vector(base_populator.time_zone_data());
  const auto foreign_to_kana_model_data_offset =
      copy_optional_vector(base_populator.foreign_to_kana_model_data());

  lattice_populator_fbb.Finish(CreateJapaneseLatticePopulatorData(
      lattice_populator_fbb, suffix_word_verbalizer_offset,
      monetary_data_offset, time_zone_data_offset, dictionary_offset,
      base_populator.output_type(), foreign_to_kana_model_data_offset));

  return CreateVectorFromFlatBufferBuilder(lattice_populator_fbb, &fbb);
}

}  // namespace mecari
