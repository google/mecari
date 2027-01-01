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

#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/strings/ascii.h"
#include "absl/strings/match.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "mecari/filesystem.h"
#include "mecari/testing/get_runfiles_dir.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"

namespace mecari::import {
namespace {

using ::absl_testing::IsOk;
using ::absl_testing::StatusIs;
using ::testing::IsEmpty;
using ::testing::Not;
using ::testing::Pair;
using ::testing::UnorderedElementsAre;

constexpr absl::string_view kUnidicExcludeTsvPath =
    "mecari/mecari/importers/unidic_exclude.tsv";

TEST(DictionaryExcludeTest, EmptyPathsReturnsEmptyList) {
  ABSL_ASSERT_OK_AND_ASSIGN(const DictionaryExcludeList excluded,
                            LoadDictionaryExcludeList(""));
  EXPECT_TRUE(excluded.empty());
  EXPECT_EQ(excluded.size(), 0);
  EXPECT_FALSE(excluded.Contains("states", "すてーと"));
}

TEST(DictionaryExcludeTest, ParsesTwoColumnTsvAndMultipleFiles) {
  const std::string path1 = absl::StrCat(::testing::TempDir(), "/excl1.tsv");
  const std::string path2 = absl::StrCat(::testing::TempDir(), "/excl2.tsv");
  ABSL_ASSERT_OK(filesystem::SetContents(path1,
                                         "# Top comment\n"
                                         "\n"
                                         "   # Indented comment\n"
                                         "   \t  \n"
                                         "states\tすてーと\n"
                                         "島内\tしまのーち\r\n"));
  ABSL_ASSERT_OK(filesystem::SetContents(path2,
                                         "# Second file\n"
                                         "Google Chrome\tぐーぐるくろむ\n"
                                         "states\tすてーと\n"));

  ABSL_ASSERT_OK_AND_ASSIGN(
      const DictionaryExcludeList excluded,
      LoadDictionaryExcludeList(absl::StrCat(path1, ",", path2),
                                /*allow_surface_only=*/false));
  EXPECT_THAT(excluded.surfaces, IsEmpty());
  EXPECT_THAT(excluded.surface_prons,
              UnorderedElementsAre(Pair("states", "すてーと"),
                                   Pair("島内", "しまのーち"),
                                   Pair("Google Chrome", "ぐーぐるくろむ")));
  EXPECT_TRUE(excluded.Contains("states", "すてーと"));
  EXPECT_FALSE(excluded.Contains("states", "すてーつ"));
}

TEST(DictionaryExcludeTest, ParsesSurfaceOnlyAndSurfacePronWhenAllowed) {
  const std::string path =
      absl::StrCat(::testing::TempDir(), "/unidic_like.tsv");
  ABSL_ASSERT_OK(filesystem::SetContents(path,
                                         "# Surface-only exclusions\n"
                                         "00\n"
                                         "まだまだ\r\n"
                                         "\n"
                                         "# (surface, pron) exclusions\n"
                                         "三星\tみほし\n"
                                         "秋月\tしゅーげつ\n"));

  ABSL_ASSERT_OK_AND_ASSIGN(
      const DictionaryExcludeList excluded,
      LoadDictionaryExcludeList(path, /*allow_surface_only=*/true));
  EXPECT_THAT(excluded.surfaces, UnorderedElementsAre("00", "まだまだ"));
  EXPECT_THAT(
      excluded.surface_prons,
      UnorderedElementsAre(Pair("三星", "みほし"), Pair("秋月", "しゅーげつ")));
  EXPECT_TRUE(excluded.Contains("00", "ぜろぜろ"));
  EXPECT_TRUE(excluded.Contains("まだまだ", "まだまだ"));
  EXPECT_TRUE(excluded.Contains("三星", "みほし"));
  EXPECT_FALSE(excluded.Contains("三星", "みつぼし"));
}

TEST(DictionaryExcludeTest, RejectsMalformedLinesWhenSurfaceOnlyDisallowed) {
  const std::string missing_tab =
      absl::StrCat(::testing::TempDir(), "/missing_tab.tsv");
  ABSL_ASSERT_OK(filesystem::SetContents(missing_tab, "states すてーと\n"));
  EXPECT_THAT(
      LoadDictionaryExcludeList(missing_tab, /*allow_surface_only=*/false),
      StatusIs(absl::StatusCode::kInvalidArgument));

  const std::string extra_tab =
      absl::StrCat(::testing::TempDir(), "/extra_tab.tsv");
  ABSL_ASSERT_OK(
      filesystem::SetContents(extra_tab, "states\tすてーと\textra\n"));
  EXPECT_THAT(
      LoadDictionaryExcludeList(extra_tab, /*allow_surface_only=*/false),
      StatusIs(absl::StatusCode::kInvalidArgument));

  const std::string empty_surface =
      absl::StrCat(::testing::TempDir(), "/empty_surface.tsv");
  ABSL_ASSERT_OK(filesystem::SetContents(empty_surface, "\tすてーと\n"));
  EXPECT_THAT(
      LoadDictionaryExcludeList(empty_surface, /*allow_surface_only=*/false),
      StatusIs(absl::StatusCode::kInvalidArgument));

  const std::string empty_pron =
      absl::StrCat(::testing::TempDir(), "/empty_pron.tsv");
  ABSL_ASSERT_OK(filesystem::SetContents(empty_pron, "states\t\n"));
  EXPECT_THAT(
      LoadDictionaryExcludeList(empty_pron, /*allow_surface_only=*/false),
      StatusIs(absl::StatusCode::kInvalidArgument));

  const std::string whitespace_surface =
      absl::StrCat(::testing::TempDir(), "/whitespace_surface.tsv");
  ABSL_ASSERT_OK(
      filesystem::SetContents(whitespace_surface, "   \tすてーと\n"));
  EXPECT_THAT(LoadDictionaryExcludeList(whitespace_surface,
                                        /*allow_surface_only=*/false),
              StatusIs(absl::StatusCode::kInvalidArgument));

  const std::string whitespace_pron =
      absl::StrCat(::testing::TempDir(), "/whitespace_pron.tsv");
  ABSL_ASSERT_OK(filesystem::SetContents(whitespace_pron, "states\t   \n"));
  EXPECT_THAT(
      LoadDictionaryExcludeList(whitespace_pron, /*allow_surface_only=*/false),
      StatusIs(absl::StatusCode::kInvalidArgument));
}

TEST(DictionaryExcludeTest, RejectsMalformedLinesWhenSurfaceOnlyAllowed) {
  const std::string extra_tab =
      absl::StrCat(::testing::TempDir(), "/so_extra_tab.tsv");
  ABSL_ASSERT_OK(filesystem::SetContents(extra_tab, "三星\tみほし\textra\n"));
  EXPECT_THAT(LoadDictionaryExcludeList(extra_tab, /*allow_surface_only=*/true),
              StatusIs(absl::StatusCode::kInvalidArgument));

  const std::string trailing_tab =
      absl::StrCat(::testing::TempDir(), "/so_trailing_tab.tsv");
  ABSL_ASSERT_OK(filesystem::SetContents(trailing_tab, "三星\t\n"));
  EXPECT_THAT(
      LoadDictionaryExcludeList(trailing_tab, /*allow_surface_only=*/true),
      StatusIs(absl::StatusCode::kInvalidArgument));

  const std::string leading_tab =
      absl::StrCat(::testing::TempDir(), "/so_leading_tab.tsv");
  ABSL_ASSERT_OK(filesystem::SetContents(leading_tab, "\tみほし\n"));
  EXPECT_THAT(
      LoadDictionaryExcludeList(leading_tab, /*allow_surface_only=*/true),
      StatusIs(absl::StatusCode::kInvalidArgument));

  const std::string whitespace_surface =
      absl::StrCat(::testing::TempDir(), "/so_ws_surface.tsv");
  ABSL_ASSERT_OK(filesystem::SetContents(whitespace_surface, "   \tみほし\n"));
  EXPECT_THAT(LoadDictionaryExcludeList(whitespace_surface,
                                        /*allow_surface_only=*/true),
              StatusIs(absl::StatusCode::kInvalidArgument));

  const std::string whitespace_pron =
      absl::StrCat(::testing::TempDir(), "/so_ws_pron.tsv");
  ABSL_ASSERT_OK(filesystem::SetContents(whitespace_pron, "三星\t   \n"));
  EXPECT_THAT(
      LoadDictionaryExcludeList(whitespace_pron, /*allow_surface_only=*/true),
      StatusIs(absl::StatusCode::kInvalidArgument));
}

TEST(DictionaryExcludeTest, RejectsEmptyPathSegmentAndMissingFile) {
  const std::string path = absl::StrCat(::testing::TempDir(), "/valid.tsv");
  ABSL_ASSERT_OK(filesystem::SetContents(path, "states\tすてーと\n"));
  EXPECT_THAT(LoadDictionaryExcludeList(absl::StrCat(path, ",")),
              StatusIs(absl::StatusCode::kInvalidArgument));

  EXPECT_THAT(LoadDictionaryExcludeList(
                  absl::StrCat(::testing::TempDir(), "/does_not_exist.tsv")),
              Not(IsOk()));
}

TEST(DictionaryExcludeTest, CheckedInUnidicExcludeTsvLoadsCleanly) {
  const std::string path =
      ::mecari::testing::GetDataDependencyFilepath(kUnidicExcludeTsvPath);
  ABSL_ASSERT_OK_AND_ASSIGN(
      const DictionaryExcludeList excluded,
      LoadDictionaryExcludeList(path, /*allow_surface_only=*/true));

  ABSL_ASSERT_OK_AND_ASSIGN(std::unique_ptr<filesystem::ReadableFile> input,
                            filesystem::NewReadableFile(path));
  std::size_t data_lines = 0;
  std::string line;
  while (true) {
    ABSL_ASSERT_OK_AND_ASSIGN(const bool has_line, input->ReadLine(line));
    if (!has_line) break;
    const absl::string_view trimmed = absl::StripAsciiWhitespace(line);
    if (trimmed.empty() || absl::StartsWith(trimmed, "#")) continue;
    ++data_lines;
  }

  EXPECT_GT(data_lines, 100);
  EXPECT_EQ(excluded.size(), data_lines)
      << "Duplicate entries found in " << path;
  for (const auto& [surface, pron] : excluded.surface_prons) {
    EXPECT_FALSE(excluded.surfaces.contains(surface))
        << "Redundant (surface, pron) entry (" << surface << ", " << pron
        << ") whose surface is already excluded";
  }

  // Spot-check 1-column surface exclusions.
  EXPECT_TRUE(excluded.Contains("00", "ぜろぜろ"));
  EXPECT_TRUE(excluded.Contains("1,2", "いちに"));
  EXPECT_TRUE(excluded.Contains("801", "やおい"));
  EXPECT_TRUE(excluded.Contains("まだまだ", "まだまだ"));
  EXPECT_TRUE(excluded.Contains("1人", "ひとり"));
  EXPECT_TRUE(excluded.Contains("思い出で", "おもいいで"));

  // Spot-check 2-column (surface, pron) exclusions.
  EXPECT_TRUE(excluded.Contains("二十", "にじゅっ"));
  EXPECT_TRUE(excluded.Contains("NHK", "えぬえいちけー"));
  EXPECT_TRUE(excluded.Contains("NISA", "えぬあいえすえー"));
  EXPECT_TRUE(excluded.Contains(".com", "どっとこむ"));
  EXPECT_TRUE(excluded.Contains("よふ", "みよー"));
  EXPECT_TRUE(excluded.Contains("権守", "ごんもり"));
  EXPECT_TRUE(excluded.Contains("三星", "みほし"));
  EXPECT_FALSE(excluded.Contains("三星", "みつぼし"));
  EXPECT_TRUE(excluded.Contains("秋月", "しゅーげつ"));
  EXPECT_TRUE(excluded.Contains("秋月", "しゅうげつ"));
  EXPECT_FALSE(excluded.Contains("秋月", "あきずき"));
  EXPECT_TRUE(excluded.Contains("美里", "みり"));
  EXPECT_FALSE(excluded.Contains("美里", "みさと"));
  EXPECT_TRUE(excluded.Contains("徳郎", "よしお"));
}

}  // namespace
}  // namespace mecari::import
