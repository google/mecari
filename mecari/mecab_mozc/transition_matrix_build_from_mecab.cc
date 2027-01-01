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

#include "mecari/mecab_mozc/transition_matrix_build_from_mecab.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "absl/log/check.h"
#include "absl/status/status.h"
#include "absl/status/status_builder.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/match.h"
#include "absl/strings/numbers.h"
#include "absl/strings/str_split.h"
#include "absl/strings/string_view.h"
#include "flatbuffers/buffer.h"
#include "flatbuffers/flatbuffer_builder.h"
#include "flatbuffers/vector.h"
#include "gloop/util/csv/parser.h"
#include "gloop/util/gtl/unique_array.h"
#include "gloop/util/status/ret_check.h"
#include "mecari/filesystem.h"
#include "mecari/mecab_mozc/transition_matrix.lite.fbs.h"
#include "mecari/xz_decompress_file.h"

namespace mecari {

namespace {

struct Matrix {
  std::uint32_t lsize;
  std::uint32_t rsize;
  flatbuffers::Offset<flatbuffers::Vector<std::int16_t>> matrix_offset;
};

struct UnkDef {
  float score;
  std::uint32_t lid;
  std::uint32_t rid;
};

std::size_t GetIndex(std::size_t lsize, std::size_t lid, std::size_t rid) {
  return lid + lsize * rid;
}

absl::StatusOr<Matrix> ReadMatrixDefFile(absl::string_view matrix_def_file,
                                         flatbuffers::FlatBufferBuilder* fbb) {
  ABSL_ASSIGN_OR_RETURN(auto input,
                        filesystem::NewReadableFile(matrix_def_file));
  std::string line;

  ABSL_ASSIGN_OR_RETURN(const bool has_header, input->ReadLine(line));
  RET_CHECK(has_header);
  const std::vector<absl::string_view> v = absl::StrSplit(line, ' ');
  RET_CHECK_EQ(v.size(), 2);

  Matrix result;
  RET_CHECK(absl::SimpleAtoi(v[0], &result.lsize));
  RET_CHECK(absl::SimpleAtoi(v[1], &result.rsize));

  std::vector<std::int16_t> matrix(result.lsize * result.rsize, 0);
  int lid, rid, cost;
  while (true) {
    ABSL_ASSIGN_OR_RETURN(const bool has_line, input->ReadLine(line));
    if (!has_line) break;
    const std::vector<absl::string_view> v = absl::StrSplit(line, ' ');
    RET_CHECK(absl::SimpleAtoi(v[0], &lid));
    RET_CHECK(absl::SimpleAtoi(v[1], &rid));
    RET_CHECK(absl::SimpleAtoi(v[2], &cost));
    RET_CHECK(lid < result.lsize && rid < result.rsize);
    // Original mozc/mecab has a cost, so negate the cost to get the score.
    matrix[GetIndex(result.lsize, lid, rid)] = -cost;
  }
  result.matrix_offset = fbb->CreateVector(matrix);
  return result;
}

absl::StatusOr<Matrix> LoadMatrixBin(std::string matrix_bin_data,
                                     flatbuffers::FlatBufferBuilder* fbb) {
  std::int16_t* const data =
      reinterpret_cast<std::int16_t*>(matrix_bin_data.data());
  Matrix result;
  result.lsize = data[0];
  result.rsize = data[1];
  std::int16_t* const matrix = data + 2;
  const std::size_t size = result.lsize * result.rsize;
  for (int i = 0; i < size; ++i) matrix[i] = -matrix[i];
  result.matrix_offset = fbb->CreateVector(matrix, size);
  return result;
}

absl::StatusOr<Matrix> LoadMatrixFromConnectionSingleColumnTxt(
    std::unique_ptr<filesystem::ReadableFile>&& input,
    flatbuffers::FlatBufferBuilder& fbb) {
  std::string line;
  ABSL_ASSIGN_OR_RETURN(const bool has_size, input->ReadLine(line));
  RET_CHECK(has_size);
  uint32_t size;
  RET_CHECK(absl::SimpleAtoi(line, &size));
  const size_t len = size * size;
  auto matrix = gtl::MakeUniqueArrayForOverwrite<int16_t>(len);
  for (size_t i = 0; i < len; ++i) {
    uint32_t cost;
    ABSL_ASSIGN_OR_RETURN(const bool has_cost, input->ReadLine(line));
    RET_CHECK(has_cost);
    RET_CHECK(absl::SimpleAtoi(line, &cost));
    matrix[i] = -cost;
  }
  Matrix result;
  result.rsize = size;
  result.lsize = size;
  result.matrix_offset = fbb.CreateVector<int16_t>(matrix.data(), len);
  return result;
}

absl::StatusOr<UnkDef> ReadUnkDefFile(absl::string_view unk_def_file,
                                      flatbuffers::FlatBufferBuilder* fbb) {
  ABSL_ASSIGN_OR_RETURN(auto input, filesystem::NewReadableFile(unk_def_file));
  std::string line;

  UnkDef result;
  while (true) {
    ABSL_ASSIGN_OR_RETURN(const bool has_line, input->ReadLine(line));
    if (!has_line) break;
    if (!absl::StrContains(line, "名詞,普通名詞,サ変可能")) continue;
    const auto w = util::csv::ParseLine(line).fields();
    RET_CHECK_GE(w.size(), 4);
    if (w[0] != "KATAKANA") continue;
    int lid, rid, cost;
    RET_CHECK(absl::SimpleAtoi(w[1], &lid));
    RET_CHECK(absl::SimpleAtoi(w[2], &rid));
    RET_CHECK(absl::SimpleAtoi(w[3], &cost));
    result.lid = lid;
    result.rid = rid;
    result.score = -cost;
    break;
  }
  return result;
}

void TweakScores(flatbuffers::FlatBufferBuilder& fbb, Matrix& matrix) {
  auto& scores =
      *flatbuffers::GetMutableTemporaryPointer(fbb, matrix.matrix_offset);

  // Adjust scores for 日本{にっぽん} → 橋{ばし} transition so that it has
  // a lower score than 日本橋{にっぽんばし}, for consistency with
  // 日本橋{にほんばし}.
  //
  // This is only intended for UniDic CWJ version 3.1.
  //
  // The scores are as follows in UniDic CWJ 3.1 (score = -cost):
  //
  // (1) B→にっぽん→ばし→E　-7902   2903   -3501   -2646   -5302   =  -16448
  // (2) B→にっぽんばし→E　　-7252  -5117   -8218                   =  -20587
  // (3) B→にほんばし→E　　　-6610   2062   -8337                   =  -12885
  //
  // はし has the same lid as ばし and a slightly higher bias score of -2453 (vs
  // -2646). We adjust the にっぽん→ばし (1) transition from -3501 to -7832:
  // (1) B→にっぽん→ばし→E　-7902   2903   -7832   -2646   -5302   =  -20779
  //
  // This is lower than (2) by 192 and lower than the →はし variant by 1.
  constexpr std::size_t kNipponR = 458;  // 日本{にっぽん}
  constexpr std::size_t kBashiL = 5342;  // 橋{ばし} or 橋{はし}
  if (const auto idx = GetIndex(matrix.lsize, kNipponR, kBashiL);
      idx < scores.size() && scores.Get(idx) == -3501) {
    scores.Mutate(idx, -7832);
  }
}

}  // namespace

absl::StatusOr<flatbuffers::Offset<TransitionMatrixData>>
BuildTransitionMatrixFromMeCabFiles(absl::string_view matrix_def_file,
                                    absl::string_view unk_def_file,
                                    flatbuffers::FlatBufferBuilder* fbb) {
  RET_CHECK(fbb != nullptr);
  Matrix matrix;
  if (absl::EndsWith(matrix_def_file, ".bin.xz")) {
    std::string matrix_bin_data;
    ABSL_RETURN_IF_ERROR(
        ::mecari::XzDecompressFile(matrix_def_file, matrix_bin_data));
    ABSL_ASSIGN_OR_RETURN(matrix,
                          LoadMatrixBin(std::move(matrix_bin_data), fbb));
  } else if (absl::EndsWith(matrix_def_file, ".bin")) {
    ABSL_ASSIGN_OR_RETURN(auto file, filesystem::NewReadableFile(
                                         matrix_def_file, /*is_binary=*/true));
    std::string matrix_bin_data;
    ABSL_RETURN_IF_ERROR(file->ReadAll(matrix_bin_data));
    ABSL_ASSIGN_OR_RETURN(matrix,
                          LoadMatrixBin(std::move(matrix_bin_data), fbb));
  } else if (absl::EndsWith(matrix_def_file, ".def")) {
    ABSL_ASSIGN_OR_RETURN(matrix, ReadMatrixDefFile(matrix_def_file, fbb));
  } else {
    return absl::StatusBuilder(absl::StatusCode::kUnknown)
           << "Unsupported format: " << matrix_def_file;
  }
  TweakScores(*fbb, matrix);

  ABSL_ASSIGN_OR_RETURN(const auto unk_def, ReadUnkDefFile(unk_def_file, fbb));

  return CreateTransitionMatrixData(*fbb, matrix.lsize, matrix.rsize,
                                    matrix.matrix_offset, unk_def.score,
                                    unk_def.lid, unk_def.rid);
}

absl::StatusOr<flatbuffers::Offset<TransitionMatrixData>>
BuildTransitionMatrixFromMozcConnectionSingleColumnTxt(
    absl::string_view connection_single_column_txt_path,
    flatbuffers::FlatBufferBuilder& fbb) {
  ABSL_ASSIGN_OR_RETURN(
      std::unique_ptr<filesystem::ReadableFile> file,
      filesystem::NewReadableFile(connection_single_column_txt_path,
                                  /*is_binary=*/true));
  ABSL_ASSIGN_OR_RETURN(
      const Matrix matrix,
      LoadMatrixFromConnectionSingleColumnTxt(std::move(file), fbb));
  UnkDef unk_def{.score = -100000.0, .lid = matrix.lsize, .rid = matrix.rsize};
  return CreateTransitionMatrixData(fbb, matrix.lsize, matrix.rsize,
                                    matrix.matrix_offset, unk_def.score,
                                    unk_def.lid, unk_def.rid);
}

}  // namespace mecari
