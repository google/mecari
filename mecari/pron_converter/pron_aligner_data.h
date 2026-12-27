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

#ifndef MECARI_PRON_CONVERTER_PRON_ALIGNER_DATA_H_
#define MECARI_PRON_CONVERTER_PRON_ALIGNER_DATA_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>

#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "flatbuffers/buffer.h"
#include "flatbuffers/vector.h"
#include "flatbuffers/verifier.h"
#include "gloop/util/coding/elias_fano/coding.h"
#include "gloop/util/hash/farmhash.h"
#include "mecari/pron_converter/pron_aligner_data.lite.fbs.h"

namespace mecari::japanese_pron_aligner {

// The data used for pronunciation alignment and reading-to-pron conversion.
//
// Contains surface-pron pairs (as fingerprints) and their alignment costs.
class PronAlignerData {
 public:
  // Validates `bytes` as a `PronAlignerDataFbs` FlatBuffer and constructs
  // `PronAlignerData`. The backing `bytes` buffer must outlive this object.
  static absl::StatusOr<PronAlignerData> FromFlatBuffer(
      absl::Span<const uint8_t> bytes) {
    flatbuffers::Verifier verifier(bytes.data(), bytes.size());
    if (!verifier.VerifyBuffer<PronAlignerDataFbs>(nullptr)) {
      return absl::InvalidArgumentError(
          "Invalid PronAlignerDataFbs FlatBuffer");
    }
    return FromFlatBuffer(
        flatbuffers::GetRoot<PronAlignerDataFbs>(bytes.data()));
  }

  // Validates `data` and constructs `PronAlignerData`.
  // The backing FlatBuffer must outlive this object.
  static absl::StatusOr<PronAlignerData> FromFlatBuffer(
      const PronAlignerDataFbs* data) {
    if (data == nullptr || data->fingerprints() == nullptr ||
        data->costs() == nullptr) {
      return absl::InvalidArgumentError(
          "PronAlignerDataFbs is missing fingerprints or costs");
    }
    absl::StatusOr<elias_fano::Decoder> decoder =
        elias_fano::Decoder::Make(absl::MakeSpan(
            reinterpret_cast<const char*>(data->fingerprints()->data()),
            data->fingerprints()->size()));
    if (!decoder.ok()) {
      return decoder.status();
    }
    if (decoder->size() != data->costs()->size()) {
      return absl::InvalidArgumentError(
          "PronAlignerDataFbs fingerprints and costs size mismatch");
    }
    return PronAlignerData(*std::move(decoder), data->costs());
  }

  // The backing flatbuffer must outlive this object.
  explicit PronAlignerData(const PronAlignerDataFbs* data)
      : decoder_(elias_fano::Decoder::Make(
                     absl::MakeSpan(reinterpret_cast<const char*>(
                                        data->fingerprints()->data()),
                                    data->fingerprints()->size()))
                     .value()),
        costs_(data->costs()) {}

  std::optional<uint16_t> GetCost(absl::string_view surface,
                                  absl::string_view pron) const {
    const uint64_t fp = Fingerprint(surface, pron);
    const std::size_t idx = decoder_.Find(fp);
    if (idx < decoder_.size()) return costs_->Get(static_cast<uint32_t>(idx));
    return std::nullopt;
  }

  static uint64_t Fingerprint(absl::string_view surface,
                              absl::string_view pron) {
    const std::string key = absl::StrCat(surface, "\t", pron);
    return farmhash::farmhashna::Hash64(key.data(), key.size());
  }

 private:
  PronAlignerData(elias_fano::Decoder decoder,
                  const flatbuffers::Vector<uint16_t>* costs)
      : decoder_(std::move(decoder)), costs_(costs) {}

  elias_fano::Decoder decoder_;
  const flatbuffers::Vector<uint16_t>* costs_;
};

}  // namespace mecari::japanese_pron_aligner

#endif  // MECARI_PRON_CONVERTER_PRON_ALIGNER_DATA_H_
