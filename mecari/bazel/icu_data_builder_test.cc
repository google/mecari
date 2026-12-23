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

#include "mecari/bazel/icu_data_builder.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/strings/string_view.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "lzma.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"

namespace mecari::bazel_internal {
namespace {

using ::absl_testing::IsOkAndHolds;
using ::absl_testing::StatusIs;
using ::testing::HasSubstr;

void WriteLe16(std::string& buf, size_t offset, uint16_t val) {
  buf[offset] = static_cast<char>(val & 0xff);
  buf[offset + 1] = static_cast<char>((val >> 8) & 0xff);
}

void WriteLe32(std::string& buf, size_t offset, uint32_t val) {
  buf[offset] = static_cast<char>(val & 0xff);
  buf[offset + 1] = static_cast<char>((val >> 8) & 0xff);
  buf[offset + 2] = static_cast<char>((val >> 16) & 0xff);
  buf[offset + 3] = static_cast<char>((val >> 24) & 0xff);
}

uint16_t ReadLe16(absl::string_view buf, size_t offset) {
  return static_cast<uint16_t>(static_cast<uint8_t>(buf[offset])) |
         (static_cast<uint16_t>(static_cast<uint8_t>(buf[offset + 1])) << 8);
}

uint32_t ReadLe32(absl::string_view buf, size_t offset) {
  return static_cast<uint32_t>(static_cast<uint8_t>(buf[offset])) |
         (static_cast<uint32_t>(static_cast<uint8_t>(buf[offset + 1])) << 8) |
         (static_cast<uint32_t>(static_cast<uint8_t>(buf[offset + 2])) << 16) |
         (static_cast<uint32_t>(static_cast<uint8_t>(buf[offset + 3])) << 24);
}

std::string MakeSyntheticDat(
    const std::vector<std::pair<std::string, std::string>>& entries) {
  std::string header(32, '\0');
  WriteLe16(header, 0, 32);
  header[2] = static_cast<char>(0xda);
  header[3] = static_cast<char>(0x27);
  WriteLe16(header, 4, 20);
  header[10] = 2;
  std::memcpy(&header[12], "CmnD", 4);
  header[16] = 1;
  header[20] = 78;
  header[21] = 2;

  const size_t count = entries.size();
  const size_t toc_bytes = 4 + count * 8;
  std::string toc_and_data(toc_bytes, '\0');
  std::vector<uint32_t> name_offsets;
  for (const auto& [name, unused_payload] : entries) {
    (void)unused_payload;
    name_offsets.push_back(static_cast<uint32_t>(toc_and_data.size()));
    toc_and_data.append(name);
    toc_and_data.push_back('\0');
  }
  std::vector<uint32_t> data_offsets;
  for (const auto& [unused_name, payload] : entries) {
    (void)unused_name;
    data_offsets.push_back(static_cast<uint32_t>(toc_and_data.size()));
    toc_and_data.append(payload);
  }
  WriteLe32(toc_and_data, 0, static_cast<uint32_t>(count));
  for (size_t i = 0; i < count; ++i) {
    WriteLe32(toc_and_data, 4 + i * 8, name_offsets[i]);
    WriteLe32(toc_and_data, 4 + i * 8 + 4, data_offsets[i]);
  }
  return header + toc_and_data;
}

TEST(IcuDataBuilderTest, FiltersSortsAnd16ByteAlignsEntries) {
  const std::string input_dat = MakeSyntheticDat({
      {"icudt78l/coll/ja.res", "ignored-collation"},
      {"icudt78l/translit/root.res", "translit-root-payload"},
      {"icudt78l/nfkc.nrm", "nfkc-payload"},
      {"icudt78l/uemoji.icu", "uemoji-payload"},
      {"icudt78l/zone/en.res", "ignored-zone"},
  });
  const absl::string_view blobs[] = {input_dat};
  ABSL_ASSERT_OK_AND_ASSIGN(const std::string out_dat,
                            BuildFilteredIcuCommonData(blobs));

  const uint16_t header_size = ReadLe16(out_dat, 0);
  EXPECT_EQ(header_size, 32);
  EXPECT_EQ(header_size % 16, 0);
  EXPECT_EQ(static_cast<uint8_t>(out_dat[20]), 78);
  EXPECT_EQ(static_cast<uint8_t>(out_dat[21]), 2);

  const uint32_t count = ReadLe32(out_dat, header_size);
  ASSERT_EQ(count, 3u);

  std::vector<std::string> names;
  for (uint32_t i = 0; i < count; ++i) {
    const size_t pos = header_size + 4 + static_cast<size_t>(i) * 8;
    const uint32_t name_off = ReadLe32(out_dat, pos);
    const uint32_t data_off = ReadLe32(out_dat, pos + 4);
    EXPECT_EQ((header_size + data_off) % 16, 0u);
    names.emplace_back(out_dat.c_str() + header_size + name_off);
  }
  EXPECT_EQ(names[0], "icudt78l/nfkc.nrm");
  EXPECT_EQ(names[1], "icudt78l/translit/root.res");
  EXPECT_EQ(names[2], "icudt78l/uemoji.icu");

  const uint32_t nfkc_off = ReadLe32(out_dat, header_size + 4 + 4);
  EXPECT_EQ(absl::string_view(out_dat).substr(header_size + nfkc_off, 12),
            "nfkc-payload");
}

TEST(IcuDataBuilderTest, RejectsInvalidOrEmptyInputs) {
  EXPECT_THAT(BuildFilteredIcuCommonData({}),
              StatusIs(absl::StatusCode::kInvalidArgument));

  const std::string unrelated_dat = MakeSyntheticDat({
      {"icudt78l/coll/ja.res", "only-unrelated"},
  });
  const absl::string_view blobs[] = {unrelated_dat};
  EXPECT_THAT(BuildFilteredIcuCommonData(blobs),
              StatusIs(absl::StatusCode::kInvalidArgument));
}

TEST(IcuDataBuilderTest, CompressesXzAndFormatsCppInc) {
  const std::string raw = "Mecari ICU data test payload 1234567890";
  ABSL_ASSERT_OK_AND_ASSIGN(const std::string xz, CompressIcuDataXz(raw));

  std::string decoded(raw.size() + 64, '\0');
  uint64_t memlimit = UINT64_MAX;
  size_t in_pos = 0;
  size_t out_pos = 0;
  ASSERT_EQ(
      lzma_stream_buffer_decode(
          &memlimit, 0, nullptr, reinterpret_cast<const uint8_t*>(xz.data()),
          &in_pos, xz.size(), reinterpret_cast<uint8_t*>(decoded.data()),
          &out_pos, decoded.size()),
      LZMA_OK);
  decoded.resize(out_pos);
  EXPECT_THAT(absl::StatusOr<std::string>(decoded), IsOkAndHolds(raw));

  const std::string inc = FormatCppByteArrayInc("kTestBytes", "AB");
  EXPECT_THAT(inc, HasSubstr("inline constexpr unsigned char kTestBytes[]"));
  EXPECT_THAT(inc, HasSubstr("0x41, 0x42,"));
  EXPECT_THAT(inc, HasSubstr("inline constexpr size_t kTestBytesLen = 2;"));
}

}  // namespace
}  // namespace mecari::bazel_internal
