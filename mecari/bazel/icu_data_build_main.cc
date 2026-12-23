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

// Builds either an XZ-compressed C++ byte-array `.inc` header (for WASM) or a
// raw uncompressed filtered ICU common data (`CmnD`) `.dat` archive containing
// the subset of ICU data required by Mecari.

#include <cstddef>
#include <fstream>
#include <ios>
#include <iterator>
#include <string>
#include <vector>

#include "absl/flags/flag.h"
#include "absl/flags/parse.h"
#include "absl/log/check.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "mecari/bazel/icu_data_builder.h"

ABSL_FLAG(std::string, output, "", "Output file path.");
ABSL_FLAG(std::string, symbol_name, "kEmbeddedIcuDataXz",
          "C++ byte array identifier to emit when --raw_dat is false.");
ABSL_FLAG(bool, raw_dat, false,
          "When true, write the uncompressed filtered ICU .dat archive "
          "directly instead of an XZ-compressed C++ byte-array header.");

int main(int argc, char** argv) {
  std::vector<char*> positional = absl::ParseCommandLine(argc, argv);
  const std::string output = absl::GetFlag(FLAGS_output);
  QCHECK(!output.empty()) << "--output is required.";
  QCHECK_GT(positional.size(), 1u)
      << "At least one input ICU .dat file is required.";

  std::vector<std::string> storage;
  storage.reserve(positional.size() - 1);
  std::vector<absl::string_view> blobs;
  blobs.reserve(positional.size() - 1);
  for (size_t i = 1; i < positional.size(); ++i) {
    std::ifstream in(positional[i], std::ios::binary);
    QCHECK(in.good()) << "Failed to open input ICU .dat: " << positional[i];
    storage.emplace_back(std::istreambuf_iterator<char>(in),
                         std::istreambuf_iterator<char>());
    blobs.push_back(storage.back());
  }

  const absl::StatusOr<std::string> filtered_dat =
      mecari::bazel_internal::BuildFilteredIcuCommonData(blobs);
  QCHECK_OK(filtered_dat.status());

  std::string out_bytes;
  if (absl::GetFlag(FLAGS_raw_dat)) {
    out_bytes = *filtered_dat;
  } else {
    const absl::StatusOr<std::string> compressed_xz =
        mecari::bazel_internal::CompressIcuDataXz(*filtered_dat);
    QCHECK_OK(compressed_xz.status());
    out_bytes = mecari::bazel_internal::FormatCppByteArrayInc(
        absl::GetFlag(FLAGS_symbol_name), *compressed_xz);
  }

  std::ofstream out(output, std::ios::binary | std::ios::trunc);
  QCHECK(out.good()) << "Failed to open output file: " << output;
  out.write(out_bytes.data(), static_cast<std::streamsize>(out_bytes.size()));
  QCHECK(out.good()) << "Failed writing output file: " << output;
  return 0;
}
