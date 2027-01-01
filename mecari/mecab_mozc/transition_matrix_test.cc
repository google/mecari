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

#include "mecari/mecab_mozc/transition_matrix.h"

#include <string>

#include "absl/status/status_matchers.h"
#include "absl/strings/str_cat.h"
#include "flatbuffers/buffer.h"
#include "flatbuffers/flatbuffer_builder.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "mecari/filesystem.h"
#include "mecari/mecab_mozc/japanese_node_mecab.h"
#include "mecari/mecab_mozc/transition_matrix.lite.fbs.h"
#include "mecari/mecab_mozc/transition_matrix_build_from_mecab.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"

#define EXPECT_NOT_OK(expression) \
  EXPECT_THAT(expression, ::testing::Not(::absl_testing::IsOk()))

namespace mecari {

using Node = ::mecari::JapaneseNodeMecab;

TEST(TransitionMatrixTest, BasicTest) {
  const std::string matrix_filename =
      absl::StrCat(::testing::TempDir(), "/matrix.def");
  const std::string unk_filename =
      absl::StrCat(::testing::TempDir(), "/unk.def");

  auto get_cost = [](int l, int r) { return l * r - 2000; };

  {
    std::string content;
    absl::StrAppend(&content, "100 50\n");
    for (int l = 0; l < 100; ++l) {
      for (int r = 0; r < 50; ++r) {
        absl::StrAppend(&content, l, " ", r, " ", get_cost(l, r), "\n");
      }
    }

    ABSL_ASSERT_OK(filesystem::SetContents(matrix_filename, content));
    ABSL_ASSERT_OK(filesystem::SetContents(
        unk_filename, "KATAKANA,10,20,30,名詞,普通名詞,サ変可能\n"));
  }

  flatbuffers::FlatBufferBuilder fbb;
  ABSL_ASSERT_OK_AND_ASSIGN(
      const auto matrix_offset,
      BuildTransitionMatrixFromMeCabFiles(matrix_filename, unk_filename, &fbb));
  fbb.Finish(matrix_offset);
  const auto* data =
      flatbuffers::GetRoot<TransitionMatrixData>(fbb.GetBufferPointer());
  EXPECT_EQ(100, data->left_size());
  EXPECT_EQ(50, data->right_size());
  EXPECT_EQ(100 * 50, data->matrix()->size());
  EXPECT_EQ(10, data->unk_lid());
  EXPECT_EQ(20, data->unk_rid());
  EXPECT_EQ(-30, data->unk_score());

  EXPECT_TRUE(TransitionMatrix::IsValidData(data));

  const TransitionMatrix matrix(data);
  ABSL_EXPECT_OK(matrix.status());

  {
    Node lnode, rnode;
    for (int l = 0; l < 100; ++l) {
      for (int r = 0; r < 50; ++r) {
        lnode.rid = l;
        rnode.lid = r;
        rnode.score = l + r;
        EXPECT_EQ(matrix.GetScore(lnode, rnode), -get_cost(l, r) + l + r);
      }
    }

    lnode.attribute = Node::UNK_NODE;
    lnode.rid = 1;  // UNK
    rnode.lid = 1;
    rnode.score = 100;
    EXPECT_EQ(matrix.GetScore(lnode, rnode), -get_cost(20, 1) + 100);

    lnode.attribute = 0;
    rnode.attribute = Node::UNK_NODE;
    lnode.rid = 1;
    rnode.lid = 1;
    rnode.score = 100;
    EXPECT_EQ(matrix.GetScore(lnode, rnode), -get_cost(1, 10) - 30);

    lnode.attribute = Node::UNK_NODE;
    rnode.attribute = Node::UNK_NODE;
    lnode.rid = 1;
    rnode.lid = 1;
    rnode.score = 100;
    EXPECT_EQ(matrix.GetScore(lnode, rnode), -get_cost(20, 10) - 30);
  }
}

TEST(TransitionMatrixTest, ErrorTest) {
  flatbuffers::FlatBufferBuilder fbb;
  fbb.Finish(CreateTransitionMatrixData(fbb));
  const auto* data =
      flatbuffers::GetRoot<TransitionMatrixData>(fbb.GetBufferPointer());
  EXPECT_FALSE(TransitionMatrix::IsValidData(data));
  const TransitionMatrix matrix(data);
  EXPECT_NOT_OK(matrix.status());
}
}  // namespace mecari
