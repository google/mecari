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

#include "mecari/semiotic/japanese_monetary_data/japanese_monetary_data.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <ostream>
#include <string>

#include "absl/algorithm/container.h"
#include "absl/container/inlined_vector.h"
#include "absl/log/log.h"
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/numbers.h"
#include "absl/strings/str_split.h"
#include "absl/strings/string_view.h"
#include "flatbuffers/string.h"
#include "marisa/agent.h"
#include "marisa/trie.h"
#include "mecari/japanese_pron_and_lex_accent.h"
#include "mecari/semiotic/japanese_monetary_data/japanese_monetary_data.lite.fbs.h"

namespace mecari {

namespace {

#ifdef __ANDROID__
constexpr std::uintptr_t kRequiredTrieAlignment = 4;
#else
constexpr std::uintptr_t kRequiredTrieAlignment = 8;
#endif

// Implementation of `str->string_view()` for Abseil string views.
absl::string_view FbStrView(const flatbuffers::String* str) {
  if (str == nullptr) return {};
  return absl::string_view(str->c_str(), str->size());
}

}  // namespace

absl::StatusOr<JapaneseMonetaryData> JapaneseMonetaryData::From(
    const JapaneseMonetaryDataBuffer* data) {
  if (data == nullptr) {
    return absl::InvalidArgumentError("JapaneseMonetaryDataBuffer is null.");
  }
  if (data->symbols_trie() == nullptr || data->symbols_trie()->empty() ||
      data->reverse_symbols_trie() == nullptr ||
      data->reverse_symbols_trie()->empty() || data->symbols() == nullptr ||
      data->reverse_symbols() == nullptr || data->currencies() == nullptr) {
    return absl::InvalidArgumentError(
        "JapaneseMonetaryDataBuffer is missing required fields.");
  }
  if (reinterpret_cast<std::uintptr_t>(data->symbols_trie()->data()) %
              kRequiredTrieAlignment !=
          0 ||
      reinterpret_cast<std::uintptr_t>(data->reverse_symbols_trie()->data()) %
              kRequiredTrieAlignment !=
          0) {
    return absl::InvalidArgumentError(
        "JapaneseMonetaryDataBuffer trie data is not properly aligned.");
  }
  const std::size_t num_currencies = data->currencies()->size();
  for (const CurrencySymbol* sym : *data->symbols()) {
    if (sym->currency_info_index() >= num_currencies) {
      return absl::InvalidArgumentError(
          "JapaneseMonetaryDataBuffer.symbols has out-of-range "
          "currency_info_index.");
    }
  }
  for (const CurrencySymbol* sym : *data->reverse_symbols()) {
    if (sym->currency_info_index() >= num_currencies) {
      return absl::InvalidArgumentError(
          "JapaneseMonetaryDataBuffer.reverse_symbols has out-of-range "
          "currency_info_index.");
    }
  }
  JapaneseMonetaryData result(data);
  if (data->symbols()->size() < result.symbols_trie_->size()) {
    return absl::InvalidArgumentError(
        "JapaneseMonetaryDataBuffer.symbols has fewer entries than "
        "symbols_trie.");
  }
  if (data->reverse_symbols()->size() < result.reverse_symbols_trie_->size()) {
    return absl::InvalidArgumentError(
        "JapaneseMonetaryDataBuffer.reverse_symbols has fewer entries than "
        "reverse_symbols_trie.");
  }
  return result;
}

JapaneseMonetaryData::JapaneseMonetaryData(
    const JapaneseMonetaryDataBuffer* data)
    : data_(data),
      max_symbol_len_(data != nullptr ? data->max_symbol_len() : 0) {
  if (data_ != nullptr) {
    symbols_trie_ = new marisa::Trie;
    symbols_trie_->map(
        reinterpret_cast<const char*>(data_->symbols_trie()->data()),
        data_->symbols_trie()->size());
    reverse_symbols_trie_ = new marisa::Trie;
    reverse_symbols_trie_->map(
        reinterpret_cast<const char*>(data_->reverse_symbols_trie()->data()),
        data_->reverse_symbols_trie()->size());

  } else {
    symbols_trie_ = reverse_symbols_trie_ = nullptr;
  }
}

JapaneseMonetaryData::~JapaneseMonetaryData() {
  delete symbols_trie_;
  delete reverse_symbols_trie_;
}

const CurrencyInfo* JapaneseMonetaryData::FindByIso4217Code(
    absl::string_view code) const {
  const auto symbol_info = FindBySymbol(code);
  if (!symbol_info.has_value() ||
      code != FbStrView(symbol_info->currency_info.iso4217_code()))
    return nullptr;
  return &symbol_info->currency_info;
}

std::optional<JapaneseMonetaryData::SymbolInfo>
JapaneseMonetaryData::FindBySymbol(absl::string_view symbol) const {
  marisa::Agent agent;
  agent.set_query(symbol.data(), symbol.size());
  if (!symbols_trie_->lookup(agent)) return std::nullopt;
  const auto* symbol_info = data_->symbols()->Get(agent.key().id());
  auto* currency_info =
      data_->currencies()->Get(symbol_info->currency_info_index());
  return SymbolInfo{symbol, *currency_info, symbol_info->verbalization_type()};
}

absl::InlinedVector<PronAndLexAccent, 4> JapaneseMonetaryData::GetVerbalization(
    const flatbuffers::String* pron_str) {
  absl::InlinedVector<PronAndLexAccent, 4> result;
  for (const absl::string_view part :
       absl::StrSplit(FbStrView(pron_str), ' ', absl::SkipEmpty())) {
    const auto underscore_pos = part.find('_');
    if (underscore_pos == absl::string_view::npos) {
      result.push_back(PronAndLexAccent{part, PronAndLexAccent::kNoAccent});
    } else {
      std::uint32_t lex_accent;
      if (absl::SimpleAtoi(part.substr(underscore_pos + 1), &lex_accent) &&
          lex_accent < 0xFF) {
        result.push_back(
            PronAndLexAccent{part.substr(0, underscore_pos),
                             static_cast<std::uint8_t>(lex_accent)});
      } else {
        LOG(DFATAL) << "Invalid accent in: " << pron_str;
      }
    }
  }
  return result;
}

std::optional<JapaneseMonetaryData::SymbolInfo>
JapaneseMonetaryData::LongestSymbolPrefix(absl::string_view str) const {
  std::size_t max_len = 0;
  std::uint32_t max_len_id;
  {
    marisa::Agent agent;
    agent.set_query(str.data(), str.size());
    while (symbols_trie_->common_prefix_search(agent)) {
      if (agent.key().length() > max_len) {
        max_len_id = agent.key().id();
        max_len = agent.key().length();
      }
    }
  }
  if (max_len == 0) return std::nullopt;

  const auto* symbol_info = data_->symbols()->Get(max_len_id);
  auto* currency_info =
      data_->currencies()->Get(symbol_info->currency_info_index());
  return SymbolInfo{str.substr(0, max_len), *currency_info,
                    symbol_info->verbalization_type()};
}

std::optional<JapaneseMonetaryData::SymbolInfo>
JapaneseMonetaryData::LongestSymbolSuffix(absl::string_view str) const {
  if (str.size() > max_symbol_len_)
    str.remove_prefix(str.size() - max_symbol_len_);
  std::string reverse_str = std::string(str);
  absl::c_reverse(reverse_str);

  std::size_t max_len = 0;
  std::uint32_t max_len_id;
  {
    marisa::Agent agent;
    agent.set_query(reverse_str.data(), reverse_str.size());
    while (reverse_symbols_trie_->common_prefix_search(agent)) {
      if (agent.key().length() > max_len) {
        max_len_id = agent.key().id();
        max_len = agent.key().length();
      }
    }
  }
  if (max_len == 0) return std::nullopt;

  const auto* symbol_info = data_->reverse_symbols()->Get(max_len_id);
  auto* currency_info =
      data_->currencies()->Get(symbol_info->currency_info_index());
  return SymbolInfo{str.substr(str.size() - max_len), *currency_info,
                    symbol_info->verbalization_type()};
}

std::ostream& operator<<(std::ostream& out, const CurrencyInfo& info) {
  return out << "iso4217_code=" << FbStrView(info.iso4217_code())
             << " subunit_type="
             << EnumNameCurrencySubunitsType(info.subunit_type())
             << " unit_pron_with_country="
             << FbStrView(info.unit_pron_with_country())
             << " unit_pron_without_country="
             << FbStrView(info.unit_pron_without_country())
             << " subunit_pron_with_country="
             << FbStrView(info.subunit_pron_with_country())
             << " subunit_pron_without_country="
             << FbStrView(info.subunit_pron_without_country());
}

}  // namespace mecari
