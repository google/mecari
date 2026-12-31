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

#ifndef MECARI_JAPANESE_LATTICE_POPULATOR_RESOURCES_H_
#define MECARI_JAPANESE_LATTICE_POPULATOR_RESOURCES_H_

#include <memory>
#include <string>
#include <utility>

#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/str_cat.h"
#include "mecari/counter_suffix/suffix_word_verbalizer.h"
#include "mecari/counter_suffix/suffix_word_verbalizer.lite.fbs.h"
#include "mecari/flatbuffer_validation.h"
#include "mecari/foreign_script/foreign_to_kana/foreign_to_kana_model_data.lite.fbs.h"
#include "mecari/foreign_script/japanese_transliterator.h"
#include "mecari/japanese_lattice_populator.lite.fbs.h"
#include "mecari/lexicon/japanese_lexicon.h"
#include "mecari/lexicon/japanese_lexicon_data.lite.fbs.h"
#include "mecari/pron_type.h"
#include "mecari/semiotic/japanese_monetary_data/japanese_monetary_data.h"
#include "mecari/semiotic/japanese_monetary_data/japanese_monetary_data.lite.fbs.h"
#include "mecari/semiotic/time_zone_data/time_zone_data.h"
#include "mecari/semiotic/time_zone_data/time_zone_data.lite.fbs.h"

namespace mecari {

struct JapaneseLatticePopulatorResources {
  const HamlexJapaneseLexicon* dictionary = nullptr;
  const counter_suffix::SuffixWordVerbalizer* suffix_word_verbalizer = nullptr;
  const JapaneseMonetaryData* monetary_data = nullptr;  // optional
  const TimeZoneData* time_zone_data = nullptr;         // optional
  const JapaneseTransliterator* japanese_transliterator = nullptr;
  PronType pron_type = PronType::kProns;
};

// Owns the JapaneseLatticePopulator resources, and, optionally, the backing
// buffer.
class OwnedJapaneseLatticePopulatorResources {
 public:
  // Builds and runs structural checks on all required (and any present
  // optional) resources, plus eager validation of `foreign_to_kana_model_data`
  // when present (because construction precomputes edge weights). Call
  // `Validate()` for full linear validation of the dictionary payload on
  // untrusted models.
  //
  // Complexity: O(unique tables + strings) across the small FlatBuffer tables
  // (suffix word verbalizer, monetary data, time zones), linear in
  // `foreign_to_kana_model_data` plus its edge-weight table if present, and
  // O(1) for the dictionary `[ubyte]` payloads.
  static absl::StatusOr<OwnedJapaneseLatticePopulatorResources> Build(
      const JapaneseLatticePopulatorData* data,
      std::unique_ptr<std::string>&& data_buf = {}) {
    if (data == nullptr) {
      return absl::InvalidArgumentError(
          "JapaneseLatticePopulatorData is null.");
    }
    if (data->dictionary() == nullptr) {
      return absl::InvalidArgumentError(
          "JapaneseLatticePopulatorData is missing dictionary.");
    }
    ABSL_RETURN_IF_ERROR(VerifyNestedFlatBuffer<HamlexJapaneseLexiconDataFb>(
        data->dictionary(), "JapaneseLatticePopulatorData", "dictionary",
        /*max_tables=*/64));
    ABSL_ASSIGN_OR_RETURN(
        auto hamlex_japanese_lexicon,
        HamlexJapaneseLexicon::From(data->dictionary_nested_root()));
    auto japanese_dictionary = std::make_unique<HamlexJapaneseLexicon>(
        std::move(hamlex_japanese_lexicon));

    if (data->suffix_word_verbalizer() == nullptr) {
      return absl::InvalidArgumentError(
          "JapaneseLatticePopulatorData is missing suffix_word_verbalizer.");
    }
    ABSL_RETURN_IF_ERROR(
        VerifyNestedFlatBuffer<counter_suffix::SuffixWordVerbalizerData>(
            data->suffix_word_verbalizer(), "JapaneseLatticePopulatorData",
            "suffix_word_verbalizer", /*max_tables=*/16384,
            /*max_size=*/1u << 20));
    auto suffix_word_verbalizer =
        std::make_unique<counter_suffix::SuffixWordVerbalizer>(
            data->suffix_word_verbalizer_nested_root());
    ABSL_RETURN_IF_ERROR(suffix_word_verbalizer->status());

    std::unique_ptr<JapaneseTransliterator> japanese_transliterator;
    if (data->foreign_to_kana_model_data() != nullptr) {
      ABSL_RETURN_IF_ERROR(
          VerifyNestedFlatBuffer<foreign_to_kana::ForeignToKanaModelData>(
              data->foreign_to_kana_model_data(),
              "JapaneseLatticePopulatorData", "foreign_to_kana_model_data",
              /*max_tables=*/64));
      ABSL_ASSIGN_OR_RETURN(
          japanese_transliterator,
          JapaneseTransliterator::Build(
              *data->foreign_to_kana_model_data_nested_root()));
    } else {
      ABSL_ASSIGN_OR_RETURN(japanese_transliterator,
                            JapaneseTransliterator::BuildWithoutData());
    }

    // Optional:
    std::unique_ptr<JapaneseMonetaryData> monetary_data;
    if (data->monetary_data() != nullptr) {
      ABSL_RETURN_IF_ERROR(VerifyNestedFlatBuffer<JapaneseMonetaryDataBuffer>(
          data->monetary_data(), "JapaneseLatticePopulatorData",
          "monetary_data", /*max_tables=*/8192, /*max_size=*/1u << 20));
      ABSL_ASSIGN_OR_RETURN(
          JapaneseMonetaryData parsed_monetary,
          JapaneseMonetaryData::From(data->monetary_data_nested_root()));
      monetary_data =
          std::make_unique<JapaneseMonetaryData>(std::move(parsed_monetary));
    }

    // Optional:
    std::unique_ptr<TimeZoneData> time_zone_data;
    if (data->time_zone_data() != nullptr) {
      ABSL_RETURN_IF_ERROR(VerifyNestedFlatBuffer<TimeZoneDataBuffer>(
          data->time_zone_data(), "JapaneseLatticePopulatorData",
          "time_zone_data", /*max_tables=*/4096, /*max_size=*/256u << 10));
      ABSL_ASSIGN_OR_RETURN(
          TimeZoneData parsed_tz,
          TimeZoneData::From(data->time_zone_data_nested_root()));
      time_zone_data = std::make_unique<TimeZoneData>(std::move(parsed_tz));
    }

    PronType pron_type = PronType::kProns;
    switch (data->output_type()) {
      case JapaneseOutputType::HIRAGANA_PRONUNCIATION:
        pron_type = PronType::kProns;
        break;
      case JapaneseOutputType::HIRAGANA_READING:
        pron_type = PronType::kReadings;
        break;
      case JapaneseOutputType::HIRAGANA_FOR_TENJI:
        pron_type = PronType::kTenji;
        break;
      default:
        return absl::InvalidArgumentError(
            absl::StrCat("Unsupported JapaneseOutputType: ",
                         static_cast<int>(data->output_type())));
    }

    return OwnedJapaneseLatticePopulatorResources(
        std::move(data_buf), std::move(japanese_dictionary),
        std::move(suffix_word_verbalizer), std::move(monetary_data),
        std::move(time_zone_data), std::move(japanese_transliterator),
        pron_type);
  }

  OwnedJapaneseLatticePopulatorResources(
      OwnedJapaneseLatticePopulatorResources&&) noexcept = default;

  // Runs full linear payload validation (dictionary Elias-Fano offsets,
  // entry-list slices, `ShrunkArray` bounds, spelling-to-pronunciation
  // indices, suffix word verbalizer tables, and foreign-to-kana payloads).
  //
  // Complexity: linear in dictionary payload bytes and spelling count, O(1)
  // extra space.
  absl::Status Validate() const {
    if (dictionary_ == nullptr) {
      return absl::InvalidArgumentError(
          "OwnedJapaneseLatticePopulatorResources is missing dictionary.");
    }
    ABSL_RETURN_IF_ERROR(dictionary_->Validate());
    if (suffix_word_verbalizer_ != nullptr) {
      ABSL_RETURN_IF_ERROR(suffix_word_verbalizer_->Validate());
    }
    if (japanese_transliterator_ != nullptr) {
      ABSL_RETURN_IF_ERROR(japanese_transliterator_->Validate());
    }
    return absl::OkStatus();
  }

  JapaneseLatticePopulatorResources AsResources() const {
    return JapaneseLatticePopulatorResources{dictionary_.get(),
                                             suffix_word_verbalizer_.get(),
                                             monetary_data_.get(),
                                             time_zone_data_.get(),
                                             japanese_transliterator_.get(),
                                             pron_type_};
  }

  void set_dictionary(std::unique_ptr<HamlexJapaneseLexicon> dictionary) {
    dictionary_ = std::move(dictionary);
  }

 private:
  OwnedJapaneseLatticePopulatorResources(
      std::unique_ptr<std::string> buffer,
      std::unique_ptr<HamlexJapaneseLexicon> dictionary,
      std::unique_ptr<counter_suffix::SuffixWordVerbalizer>
          suffix_word_verbalizer,
      std::unique_ptr<JapaneseMonetaryData> monetary_data,
      std::unique_ptr<TimeZoneData> time_zone_data,
      std::unique_ptr<JapaneseTransliterator> japanese_transliterator,
      PronType pron_type)
      : buffer_(std::move(buffer)),
        dictionary_(std::move(dictionary)),
        suffix_word_verbalizer_(std::move(suffix_word_verbalizer)),
        monetary_data_(std::move(monetary_data)),
        time_zone_data_(std::move(time_zone_data)),
        japanese_transliterator_(std::move(japanese_transliterator)),
        pron_type_(pron_type) {}

  // Optional: buffer that backs the data.
  //
  // Stored in a unique_ptr so that moves do not invalidate the pointers into
  // this buffer due to small string optimization.
  std::unique_ptr<std::string> buffer_;

  std::unique_ptr<HamlexJapaneseLexicon> dictionary_;
  std::unique_ptr<counter_suffix::SuffixWordVerbalizer> suffix_word_verbalizer_;
  std::unique_ptr<JapaneseMonetaryData> monetary_data_;
  std::unique_ptr<TimeZoneData> time_zone_data_;
  std::unique_ptr<JapaneseTransliterator> japanese_transliterator_;
  PronType pron_type_;
};

}  // namespace mecari

#endif  // MECARI_JAPANESE_LATTICE_POPULATOR_RESOURCES_H_
