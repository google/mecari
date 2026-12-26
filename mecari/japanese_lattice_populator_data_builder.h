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

#ifndef MECARI_JAPANESE_LATTICE_POPULATOR_DATA_BUILDER_H_
#define MECARI_JAPANESE_LATTICE_POPULATOR_DATA_BUILDER_H_

#include <cstdint>

#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "flatbuffers/buffer.h"
#include "flatbuffers/flatbuffer_builder.h"
#include "flatbuffers/flatbuffers.h"
#include "flatbuffers/vector.h"
#include "mecari/japanese_lattice_populator.lite.fbs.h"

namespace mecari {

absl::StatusOr<flatbuffers::Offset<flatbuffers::Vector<std::uint8_t>>>
BuildNestedJapaneseLatticePopulatorDataFromFiles(
    const flatbuffers::FlatBufferBuilder& dictionary_fbb,
    absl::string_view japanese_suffix_word_verbalizer_data_path,
    absl::string_view japanese_monetary_data_path,
    absl::string_view time_zone_data_path,
    absl::string_view foreign_to_kana_model_path,
    JapaneseOutputType output_type, flatbuffers::FlatBufferBuilder* fbb);

// Copies all embedded populator resources and `output_type` from
// `base_populator`, replacing only the compiled dictionary with
// `dictionary_fbb`.
flatbuffers::Offset<flatbuffers::Vector<std::uint8_t>>
BuildNestedJapaneseLatticePopulatorDataWithDictionary(
    const JapaneseLatticePopulatorData& base_populator,
    const flatbuffers::FlatBufferBuilder& dictionary_fbb,
    flatbuffers::FlatBufferBuilder& fbb);

}  // namespace mecari
#endif  // MECARI_JAPANESE_LATTICE_POPULATOR_DATA_BUILDER_H_
