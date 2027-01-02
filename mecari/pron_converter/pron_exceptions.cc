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

#include "mecari/pron_converter/pron_exceptions.h"

#include <algorithm>
#include <cstddef>
#include <utility>
#include <vector>

#include "absl/functional/function_ref.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "marisa/agent.h"
#include "marisa/keyset.h"
#include "marisa/trie.h"
#include "mecari/fuzzy_pron/japanese_fuzzy_pron_match.h"
#include "mecari/pron_converter/pron_aligner.h"

namespace mecari::japanese_pron_converter {
namespace {

struct Rule {
  absl::string_view surface;
  std::vector<absl::string_view> prons;
  // Optional Tenji-mode replacements when `prons` contains an elongation that
  // Tenji leaves unelongated (e.g. 兵衛: べー in speech, べえ in Tenji).
  std::vector<absl::string_view> tenji_prons = {};
  // When true, match only when the rule spans the entire alignment (so e.g.
  // としい does not suppress elongation at the end of いとしい).
  bool whole_word_only = false;
};

class RuleTrie {
 public:
  RuleTrie() {
    marisa::Keyset keyset;
    Rule rules[]{
        {"/m3", {"まいりっぽーめーとる"}},
        {"2", {"にー"}},
        {"5", {"ごー"}},
        {"9", {"きゅー"}},
        {"N/A2", {"にゅーとんまいあんぺあまいあんぺあ"}},
        {"NM3", {"のるまるりっぽーめーとる"}},
        {"N・m2/Wb2",
         {"にゅーとんへーほーめーとるまいうぇーばーまいうぇーばー"}},
        {"W/m2", {"わっとまいへーほーめーとる"}},
        {"Wb/m2", {"うぇーばーまいへーほーめーとる"}},
        {"cm2", {"へーほーせんちめーとる"}},
        {"cm3", {"りっぽーせんちめーとる"}},
        {"g/cm3", {"ぐらむまいりっぽーせんちめーとる"}},
        {"g/m3", {"ぐらむまいりっぽーめーとる"}},
        {"kW/m2", {"きろわっとまいへーほーめーとる"}},
        {"kg/m3", {"きろぐらむまいりっぽーめーとる"}},
        {"km2", {"へーほーきろめーとる"}},
        {"m/s2", {"めーとるまいびょーまいびょー"}},
        {"m2", {"へーほーめーとる"}},
        {"m3", {"りっぽーめーとる"}},
        {"mm2", {"へーほーみりめーとる"}},
        {"mm3", {"りっぽーみりめーとる"}},
        {"m・kg/s2", {"めーとるきろぐらむまいびょーまいびょー"}},
        // ASCII letters
        {"H", {"えいち"}},
        {"h", {"えいち"}},
        // Latin script named entities
        {"ebay", {"いーべい"}},
        {"naver", {"ねいばー"}},
        // A subset of Jukujikun where the alignment between the kanji and
        // pronunciation is not defined (e.g. 今日 きょー).
        {"20", {"はたち"}},
        {"20日", {"はつか"}},
        {"20歳", {"はたち"}},
        {"一日", {"ついたち"}},
        {"七夕", {"たなばた"}},
        {"上手", {"じょーず"}},
        {"下手", {"へた"}},
        {"乳母", {"うば"}},
        {"二十", {"はたち", "はつ"}},
        {"二十歳", {"はたち"}},
        {"五月雨", {"さみだれ"}},
        {"今日", {"きょー"}},
        {"今朝", {"けさ"}},
        {"仮名", {"かな"}},
        {"仲人", {"なこーど"}},
        {"伝馬", {"てんま"}},
        {"伯母", {"おば"}},
        {"伯父", {"おじ"}},
        {"八百長", {"やおちょー"}},
        {"凸凹", {"でこぼこ"}},
        {"十重二十重", {"とえはたえ"}},
        {"博士", {"はかせ"}},
        {"友達", {"ともだち"}},
        {"叔母", {"おば"}},
        {"叔父", {"おじ"}},
        {"名残", {"なごり"}},
        {"吹雪", {"ふぶき"}},
        {"固唾", {"かたず"}},
        {"土産", {"みやげ"}},
        {"大人", {"おとな"}},
        {"大和", {"やまと"}},
        {"太刀", {"たち"}},
        {"寄席", {"よせ"}},
        {"小豆", {"あずき"}},
        {"尻尾", {"しっぽ"}},
        {"居士", {"こじ"}},
        {"山車", {"だし"}},
        {"川原", {"かわら"}},
        {"師走", {"しわす"}},
        {"弥生", {"やよい"}},
        {"息吹", {"いぶき"}},
        {"意気地", {"いくじ"}},
        {"手伝", {"てつだい", "てつだ"}},
        {"投網", {"とあみ"}},
        {"数珠", {"じゅず"}},
        {"日和", {"ひより"}},
        {"早乙", {"さおと"}},
        {"早苗", {"さなえ"}},
        {"明日", {"あす"}},
        {"昨日", {"きのー"}},
        {"時雨", {"しぐれ"}},
        {"景色", {"けしき"}},
        {"最寄", {"もより", "もよ"}},
        {"木綿", {"もめん"}},
        {"梅雨", {"つゆ"}},
        {"河原", {"かわら"}},
        {"浴衣", {"ゆかた"}},
        {"海原", {"うなばら"}},
        {"海士", {"あま"}},
        {"海女", {"あま"}},
        {"為替", {"かわせ"}},
        {"煙草", {"たばこ"}},
        {"猛者", {"もさ"}},
        {"田舎", {"いなか"}},
        {"相撲", {"すもー", "ずもー"}},
        {"砂利", {"じゃり"}},
        {"硫黄", {"いおー"}},
        {"祝詞", {"のりと"}},
        {"神楽", {"かぐら"}},
        {"神酒", {"みき"}},
        {"稚児", {"ちご"}},
        {"竹刀", {"しない"}},
        {"笑顔", {"えがお"}},
        {"紅葉", {"もみじ"}},
        {"老舗", {"しにせ"}},
        {"芝生", {"しばふ"}},
        {"若人", {"わこーど"}},
        {"草履", {"ぞーり"}},
        {"行方", {"ゆくえ"}},
        {"読経", {"どきょー"}},
        {"足袋", {"たび"}},
        {"野良", {"のら"}},
        {"鍛冶", {"かじ"}},
        {"雑魚", {"ざこ"}},
        {"雪崩", {"なだれ"}},
        {"風邪", {"かぜ"}},
        // Single-kanji compound readings, jukujikun, ateji, and 2-kanji
        // contractions whose long-vowel boundary does not match 1-kanji
        // alignment.
        {"三つ尾", {"みっつのお"}},
        {"亀戸", {"かめいど"}},
        {"兵衛", {"べー", "へー"}, {"べえ", "へえ"}},
        {"各々", {"おのおの"}},
        {"小路", {"こーじ"}},
        {"河内", {"こーち", "ごーち", "かうち", "がうち"}},
        {"湖", {"みずうみ"}},
        {"用", {"もちい"}},
        {"筧", {"かけい", "かけひ"}},
        {"西班牙", {"すぺいん"}},
        {"諾威", {"のるうぇー"}},
        {"那威", {"のるうぇー"}},
        {"道臣命", {"みちのおみのみこと"}},
        {"閾", {"しきい", "じきい"}},
        {"飲兵衛", {"のんべー"}, {"のんべえ"}},
        {"鳩尾", {"みぞおち"}},
        // Hiragana names that would otherwise be elongated by the trailing
        // hiragana suffix heuristic.
        {"あきい", {"あきい"}, {}, /*whole_word_only=*/true},
        {"きみい", {"きみい"}, {}, /*whole_word_only=*/true},
        {"とうのお", {"とうのお"}},
        {"としい", {"としい"}, {}, /*whole_word_only=*/true},
        {"ひろお", {"ひろお"}},
        {"ふじい", {"ふじい"}, {}, /*whole_word_only=*/true},
        {"よしい", {"よしい"}, {}, /*whole_word_only=*/true},
    };
    for (const Rule& rule : rules) {
      keyset.push_back(rule.surface.data(), rule.surface.size());
    }
    surfaces_.build(keyset);
    prons_.resize(keyset.num_keys());
    tenji_prons_.resize(keyset.num_keys());
    whole_word_only_.resize(keyset.num_keys());
    for (std::size_t i = 0; i < keyset.num_keys(); ++i) {
      prons_[keyset[i].id()] = std::move(rules[i].prons);
      tenji_prons_[keyset[i].id()] = std::move(rules[i].tenji_prons);
      whole_word_only_[keyset[i].id()] = rules[i].whole_word_only;
    }
  }

  void CommonPrefixSearch(
      absl::string_view prefix, PronExceptionMode mode,
      absl::FunctionRef<void(absl::string_view surface,
                             absl::Span<const absl::string_view> prons,
                             bool whole_word_only)>
          fn) const {
    marisa::Agent agent;
    agent.set_query(prefix.data(), prefix.size());
    const bool for_tenji = mode == PronExceptionMode::kForTenji;
    while (surfaces_.common_prefix_search(agent)) {
      const std::size_t id = agent.key().id();
      const auto& prons = for_tenji && !tenji_prons_[id].empty()
                              ? tenji_prons_[id]
                              : prons_[id];
      fn(prefix.substr(0, agent.key().length()), prons, whole_word_only_[id]);
    }
  }

 private:
  marisa::Trie surfaces_;
  std::vector<std::vector<absl::string_view>> prons_;
  std::vector<std::vector<absl::string_view>> tenji_prons_;
  std::vector<bool> whole_word_only_;
};
}  // namespace

void RewriteAlignmentWithExceptions(
    japanese_pron_aligner::PronAlignment* alignments,
    std::vector<bool>* keep_as_is, PronExceptionMode mode) {
  if (alignments->empty()) return;

  if (keep_as_is != nullptr) {
    keep_as_is->resize(alignments->size(), false);
    std::fill(keep_as_is->begin(), keep_as_is->end(), false);
  }

  const auto get_end_index = [&alignments](int begin_index,
                                           absl::string_view surface) {
    for (int i = begin_index; i < alignments->size(); ++i) {
      const std::size_t size = (*alignments)[i].first.data() +
                               (*alignments)[i].first.size() -
                               (*alignments)[begin_index].first.data();
      if (surface.size() == size) return i;
      if (surface.size() < size) return -1;
    }
    return -1;
  };

  const auto get_surface_slice = [&alignments](int begin_index, int end_index) {
    return absl::string_view((*alignments)[begin_index].first.data(),
                             (*alignments)[end_index].first.data() +
                                 (*alignments)[end_index].first.size() -
                                 (*alignments)[begin_index].first.data());
  };

  const auto get_pron_slice = [&alignments](int begin_index, int end_index) {
    return absl::string_view((*alignments)[begin_index].second.data(),
                             (*alignments)[end_index].second.data() +
                                 (*alignments)[end_index].second.size() -
                                 (*alignments)[begin_index].second.data());
  };

  static const auto* kRuleTrie = new RuleTrie;

  const char* end =
      alignments->back().first.data() + alignments->back().first.size();

  for (int begin_index = 0; begin_index < alignments->size();) {
    absl::string_view prefix((*alignments)[begin_index].first.data(),
                             end - (*alignments)[begin_index].first.data());
    int best_end_index = -1;
    absl::string_view best_pron;
    kRuleTrie->CommonPrefixSearch(
        prefix, mode,
        [alignments, begin_index, &get_end_index, &get_pron_slice, &best_pron,
         &best_end_index](absl::string_view surface,
                          absl::Span<const absl::string_view> prons,
                          bool whole_word_only) {
          const int end_index = get_end_index(begin_index, surface);
          if (end_index == -1 || end_index <= best_end_index) return;
          if (whole_word_only &&
              (begin_index != 0 || end_index + 1 != alignments->size())) {
            return;
          }
          absl::string_view pron = get_pron_slice(begin_index, end_index);
          // Prefer an exact match so distinct readings that FuzzyPronMatch
          // treats as equivalent (e.g. かけひ vs かけい for 筧) stay intact.
          absl::string_view fuzzy_match;
          for (absl::string_view rule_pron : prons) {
            if (pron == rule_pron) {
              best_end_index = end_index;
              best_pron = rule_pron;
              return;
            }
            if (fuzzy_match.empty() && FuzzyPronMatch(pron, rule_pron)) {
              fuzzy_match = rule_pron;
            }
          }
          if (!fuzzy_match.empty()) {
            best_end_index = end_index;
            best_pron = fuzzy_match;
          }
        });

    if (best_pron.empty()) {
      ++begin_index;
    } else {
      (*alignments)[begin_index].first =
          get_surface_slice(begin_index, best_end_index);
      (*alignments)[begin_index].second = best_pron;
      if (keep_as_is != nullptr) (*keep_as_is)[begin_index] = true;
      for (int i = begin_index + 1; i <= best_end_index; ++i) {
        if (keep_as_is != nullptr) (*keep_as_is)[i] = true;
        (*alignments)[i].first = absl::string_view(
            get_surface_slice(best_end_index, best_end_index).data(), 0);
        (*alignments)[i].second = absl::string_view(
            get_pron_slice(best_end_index, best_end_index).data(), 0);
      }
      begin_index = best_end_index + 1;
    }
  }
}
}  // namespace mecari::japanese_pron_converter
