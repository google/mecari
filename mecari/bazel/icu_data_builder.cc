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

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "absl/container/flat_hash_set.h"
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/match.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/str_format.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "lzma.h"

namespace mecari::bazel_internal {
namespace {

constexpr size_t kOutHeaderSize = 32;  // Multiple of 16 bytes.
constexpr size_t kItemAlignment = 16;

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

void WriteLe16(std::string& buf, size_t offset, uint16_t value) {
  buf[offset] = static_cast<char>(value & 0xff);
  buf[offset + 1] = static_cast<char>((value >> 8) & 0xff);
}

void WriteLe32(std::string& buf, size_t offset, uint32_t value) {
  buf[offset] = static_cast<char>(value & 0xff);
  buf[offset + 1] = static_cast<char>((value >> 8) & 0xff);
  buf[offset + 2] = static_cast<char>((value >> 16) & 0xff);
  buf[offset + 3] = static_cast<char>((value >> 24) & 0xff);
}

size_t AlignUp(size_t value, size_t alignment) {
  return (value + alignment - 1) & ~(alignment - 1);
}

bool ShouldKeepIcuEntry(absl::string_view full_name) {
  const size_t slash = full_name.find('/');
  const absl::string_view rel_name = slash == absl::string_view::npos
                                         ? full_name
                                         : full_name.substr(slash + 1);
  if (absl::StartsWith(rel_name, "translit/")) {
    return true;
  }
  static const auto* const kKeepItems =
      new absl::flat_hash_set<absl::string_view>{
          // Unicode character/emoji/layout properties (`unicode`).
          "uemoji.icu",
          "ulayout.icu",
          // Normalization tables (`nfkc`, `nfkc_cf`).
          "nfkc.nrm",
          "nfkc_cf.nrm",
          "nfkc_scf.nrm",
          // Locale / BCP47 / language matching (`bcp47`, `langinfo`).
          "keyTypeData.res",
          "langInfo.res",
          "likelySubtags.res",
          "timezoneTypes.res",
  };
  return kKeepItems->contains(rel_name);
}

}  // namespace

absl::StatusOr<std::string> BuildFilteredIcuCommonData(
    absl::Span<const absl::string_view> dat_blobs) {
  if (dat_blobs.empty()) {
    return absl::InvalidArgumentError("At least one ICU .dat blob is required");
  }

  std::map<std::string, std::string> filtered_entries;
  std::array<uint8_t, 4> data_version = {0, 0, 0, 0};
  bool have_data_version = false;

  for (const absl::string_view blob : dat_blobs) {
    if (blob.size() < 28) {
      return absl::InvalidArgumentError("ICU .dat blob is truncated (< 28 B)");
    }
    const uint16_t header_size = ReadLe16(blob, 0);
    const uint8_t magic1 = static_cast<uint8_t>(blob[2]);
    const uint8_t magic2 = static_cast<uint8_t>(blob[3]);
    if (magic1 != 0xda || magic2 != 0x27 || header_size < 24 ||
        header_size > blob.size()) {
      return absl::InvalidArgumentError("Invalid ICU DataHeader magic or size");
    }
    const uint8_t is_big_endian = static_cast<uint8_t>(blob[8]);
    const uint8_t charset_family = static_cast<uint8_t>(blob[9]);
    if (is_big_endian != 0 || charset_family != 0) {
      return absl::InvalidArgumentError(
          "Only little-endian ASCII ICU .dat archives are supported");
    }
    if (blob.substr(12, 4) != "CmnD" || static_cast<uint8_t>(blob[16]) != 1) {
      return absl::InvalidArgumentError(
          "Unsupported ICU common data format (expected CmnD v1)");
    }
    if (!have_data_version) {
      for (size_t i = 0; i < 4; ++i) {
        data_version[i] = static_cast<uint8_t>(blob[20 + i]);
      }
      have_data_version = true;
    }

    const size_t toc_base = header_size;
    if (toc_base + 4 > blob.size()) {
      return absl::InvalidArgumentError("ICU .dat TOC count out of bounds");
    }
    const uint32_t count = ReadLe32(blob, toc_base);
    const size_t toc_end = toc_base + 4 + static_cast<size_t>(count) * 8;
    if (toc_end > blob.size()) {
      return absl::InvalidArgumentError("ICU .dat TOC entries out of bounds");
    }
    const size_t toc_section_len = blob.size() - toc_base;

    for (uint32_t i = 0; i < count; ++i) {
      const size_t entry_pos = toc_base + 4 + static_cast<size_t>(i) * 8;
      const uint32_t name_offset = ReadLe32(blob, entry_pos);
      const uint32_t data_offset = ReadLe32(blob, entry_pos + 4);
      const uint32_t next_data_offset =
          (i + 1 < count) ? ReadLe32(blob, entry_pos + 8 + 4)
                          : static_cast<uint32_t>(toc_section_len);
      if (name_offset >= toc_section_len || data_offset > next_data_offset ||
          next_data_offset > toc_section_len) {
        return absl::InvalidArgumentError(
            "ICU .dat TOC entry offsets out of bounds");
      }

      const absl::string_view name_tail = blob.substr(toc_base + name_offset);
      const size_t nul_pos = name_tail.find('\0');
      if (nul_pos == absl::string_view::npos) {
        return absl::InvalidArgumentError(
            "Unterminated entry name in ICU .dat TOC");
      }
      const absl::string_view full_name = name_tail.substr(0, nul_pos);
      if (!ShouldKeepIcuEntry(full_name)) {
        continue;
      }
      const absl::string_view item_bytes =
          blob.substr(toc_base + data_offset, next_data_offset - data_offset);
      filtered_entries[std::string(full_name)] = std::string(item_bytes);
    }
  }

  if (filtered_entries.empty()) {
    return absl::InvalidArgumentError(
        "No matching Mecari ICU entries found in input .dat archive(s)");
  }

  const size_t count = filtered_entries.size();
  const size_t toc_table_bytes = 4 + count * 8;

  std::string names_blob;
  std::vector<uint32_t> name_offsets;
  name_offsets.reserve(count);
  for (const auto& [name, unused_payload] : filtered_entries) {
    (void)unused_payload;
    name_offsets.push_back(
        static_cast<uint32_t>(toc_table_bytes + names_blob.size()));
    names_blob.append(name);
    names_blob.push_back('\0');
  }

  std::string toc_and_data(toc_table_bytes, '\0');
  toc_and_data.append(names_blob);
  toc_and_data.resize(AlignUp(toc_and_data.size(), kItemAlignment), '\0');

  std::vector<uint32_t> data_offsets;
  data_offsets.reserve(count);
  for (const auto& [unused_name, payload] : filtered_entries) {
    (void)unused_name;
    data_offsets.push_back(static_cast<uint32_t>(toc_and_data.size()));
    toc_and_data.append(payload);
    toc_and_data.resize(AlignUp(toc_and_data.size(), kItemAlignment), '\0');
  }

  WriteLe32(toc_and_data, 0, static_cast<uint32_t>(count));
  for (size_t i = 0; i < count; ++i) {
    WriteLe32(toc_and_data, 4 + i * 8, name_offsets[i]);
    WriteLe32(toc_and_data, 4 + i * 8 + 4, data_offsets[i]);
  }

  std::string header(kOutHeaderSize, '\0');
  WriteLe16(header, 0, static_cast<uint16_t>(kOutHeaderSize));
  header[2] = static_cast<char>(0xda);
  header[3] = static_cast<char>(0x27);
  WriteLe16(header, 4, 20);  // sizeof(UDataInfo)
  WriteLe16(header, 6, 0);   // reservedWord
  header[8] = 0;             // isBigEndian = U_IS_BIG_ENDIAN (0)
  header[9] = 0;             // charsetFamily = U_ASCII_FAMILY (0)
  header[10] = 2;            // sizeofUChar = 2
  header[11] = 0;            // reservedByte
  std::memcpy(&header[12], "CmnD", 4);
  header[16] = 1;  // formatVersion = 1.0.0.0
  header[17] = 0;
  header[18] = 0;
  header[19] = 0;
  for (size_t i = 0; i < 4; ++i) {
    header[20 + i] = static_cast<char>(data_version[i]);
  }

  std::string out;
  out.reserve(header.size() + toc_and_data.size());
  out.append(header);
  out.append(toc_and_data);
  return out;
}

absl::StatusOr<std::string> CompressIcuDataXz(absl::string_view data) {
  const size_t bound = lzma_stream_buffer_bound(data.size());
  if (bound == 0) {
    return absl::InvalidArgumentError("Input too large for XZ buffer bound");
  }
  std::string out(bound, '\0');
  size_t out_pos = 0;
  const lzma_ret ret = lzma_easy_buffer_encode(
      6, LZMA_CHECK_CRC64, nullptr,
      reinterpret_cast<const uint8_t*>(data.data()), data.size(),
      reinterpret_cast<uint8_t*>(out.data()), &out_pos, out.size());
  if (ret != LZMA_OK) {
    return absl::InternalError(absl::StrCat(
        "lzma_easy_buffer_encode failed with status ", static_cast<int>(ret)));
  }
  out.resize(out_pos);
  return out;
}

std::string FormatCppByteArrayInc(absl::string_view symbol_name,
                                  absl::string_view bytes) {
  std::string out;
  absl::StrAppend(&out, "inline constexpr unsigned char ", symbol_name,
                  "[] = {\n");
  constexpr size_t kBytesPerLine = 12;
  for (size_t i = 0; i < bytes.size(); ++i) {
    if (i % kBytesPerLine == 0) {
      out.append("   ");
    }
    absl::StrAppendFormat(&out, " 0x%02x,", static_cast<uint8_t>(bytes[i]));
    if (i % kBytesPerLine == kBytesPerLine - 1 || i + 1 == bytes.size()) {
      out.push_back('\n');
    }
  }
  if (bytes.empty()) {
    out.append("    0x00,\n");
  }
  out.append("};\n");
  absl::StrAppend(&out, "inline constexpr size_t ", symbol_name,
                  "Len = ", bytes.size(), ";\n");
  return out;
}

}  // namespace mecari::bazel_internal
