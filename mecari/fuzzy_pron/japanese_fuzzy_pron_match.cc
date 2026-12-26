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

#include "mecari/fuzzy_pron/japanese_fuzzy_pron_match.h"

#include <algorithm>
#include <cstddef>
#include <utility>
#include <vector>

#include "absl/algorithm/container.h"
#include "absl/container/btree_map.h"
#include "absl/container/inlined_vector.h"
#include "absl/strings/string_view.h"
#include "marisa/agent.h"
#include "marisa/keyset.h"
#include "marisa/trie.h"
#include "subako_nlp/unicode/utf8_decode.h"

namespace mecari {
namespace {
using ::subako_nlp::DecodeUtf8;
int FuzzyPronMatchImpl(absl::string_view text, absl::string_view prefix,
                       bool require_full_text, int* consumed,
                       MatchedAlignments* alignments) {
  class CharMatcher {
   public:
    CharMatcher() {
      // Set of strings that have the same prons.
      static const auto* kRules = new std::vector<std::vector<const char*>>({
          {"ああ", "あぁ", "あー"},
          {"かあ", "かぁ", "かー"},
          {"さあ", "さぁ", "さー"},
          {"たあ", "たぁ", "たー"},
          {"なあ", "なぁ", "なー"},
          {"はあ", "はぁ", "はー"},
          {"まあ", "まぁ", "まー"},
          {"やあ", "やぁ", "やー"},
          {"らあ", "らぁ", "らー"},
          {"わあ", "わぁ", "わー"},
          {"があ", "がぁ", "がー"},
          {"ざあ", "ざぁ", "ざー"},
          {"だあ", "だぁ", "だー"},
          {"ばあ", "ばぁ", "ばー", "ゔぁあ", "ゔぁぁ", "ゔぁー"},
          {"ぱあ", "ぱぁ", "ぱー"},

          {"いい", "いぃ", "いー", "いひ"},
          {"きい", "きぃ", "きー"},
          {"しい", "しぃ", "しー"},
          {"ちい", "ちぃ", "ちー"},
          {"にい", "にぃ", "にー"},
          {"ひい", "ひぃ", "ひー"},
          {"みい", "みぃ", "みー"},
          {"りい", "りぃ", "りー"},
          {"ぎい", "ぎぃ", "ぎー"},
          {"じい", "じぃ", "じー", "ぢい", "ぢぃ", "ぢー"},
          {"びい", "びぃ", "びー", "ゔぃい", "ゔぃぃ", "ゔぃー"},
          {"ぴい", "ぴぃ", "ぴー"},

          {"うう", "うぅ", "うー", "うふ"},
          {"くう", "くぅ", "くー", "くふ"},
          {"すう", "すぅ", "すー", "すふ"},
          {"つう", "つぅ", "つー", "つふ"},
          {"ぬう", "ぬぅ", "ぬー", "ぬふ"},
          {"ふう", "ふぅ", "ふー"},
          {"むう", "むぅ", "むー", "むふ"},
          {"ゆう", "ゆぅ", "ゆー", "ゆふ"},
          {"るう", "るぅ", "るー", "るふ"},
          {"ゔう", "ゔぅ", "ゔー"},
          {"ぐう", "ぐぅ", "ぐー", "ぐふ"},
          {"ずう", "ずぅ", "ずー", "づう", "づぅ", "づー", "ずふ", "づふ"},
          {"ぶう", "ぶぅ", "ぶー", "ぶふ"},
          {"ぷう", "ぷぅ", "ぷー", "ぷふ"},
          {"ぅう", "ぅぅ", "ぅー"},
          {"ゅう", "ゅぅ", "ゅー"},

          {"えい", "えぃ", "ええ", "えぇ", "えー"},
          {"けい", "けぃ", "けえ", "けぇ", "けー"},
          {"せい", "せぃ", "せえ", "せぇ", "せー"},
          {"てい", "てぃ", "てえ", "てぇ", "てー"},
          {"ねい", "ねぃ", "ねえ", "ねぇ", "ねー"},
          {"へい", "へぃ", "へえ", "へぇ", "へー"},
          {"めい", "めぃ", "めえ", "めぇ", "めー"},
          {"れい", "れぃ", "れえ", "れぇ", "れー"},
          {"げい", "げぃ", "げえ", "げぇ", "げー"},
          {"ぜい", "ぜぃ", "ぜえ", "ぜぇ", "ぜー"},
          {"でい", "でぃ", "でえ", "でぇ", "でー"},
          {"べい", "べぃ", "べえ", "べぇ", "べー", "ゔぇい", "ゔぇぃ", "ゔぇー",
           "ゔぇえ", "ゔぇぇ", "ゔぇー"},
          {"ぺい", "ぺぃ", "ぺえ", "ぺぇ", "ぺー"},
          {"ぇい", "ぇぃ", "ぇえ", "ぇぇ", "ぇー"},

          {"おう", "おぅ", "おお", "おぉ", "おー", "あう", "あふ", "おふ",
           "わう", "わふ", "をう", "をふ", "をう", "をぅ", "をお", "をぉ",
           "はう"},
          {"こう", "こぅ", "こお", "こぉ", "こー", "かう", "かふ", "くわう",
           "こふ"},
          {"そう", "そぅ", "そお", "そぉ", "そー", "さう", "さふ", "そふ"},
          {"とう", "とぅ", "とお", "とぉ", "とー", "たう", "たふ", "とふ"},
          {"のう", "のぅ", "のお", "のぉ", "のー", "なう", "なふ", "のふ"},
          {"ほう", "ほぅ", "ほお", "ほぉ", "ほー", "はう", "はふ", "ほふ"},
          {"もう", "もぅ", "もお", "もぉ", "もー", "まう", "まふ", "もふ"},
          {"よう", "よぅ", "よお", "よぉ", "よー", "やう", "やふ", "よふ",
           "えう", "えふ"},
          {"ろう", "ろぅ", "ろお", "ろぉ", "ろー", "らう", "らふ", "ろふ"},
          {"ごう", "ごぅ", "ごお", "ごぉ", "ごー", "がう", "がふ", "ぐわう",
           "ごふ"},
          {"ぞう", "ぞぅ", "ぞお", "ぞぉ", "ぞー", "ざう", "ざふ", "ぞふ"},
          {"どう", "どぅ", "どお", "どぉ", "どー", "だう", "だふ", "どふ"},
          {"ぼう", "ぼぅ", "ぼお", "ぼぉ", "ぼー", "ばう", "ばふ", "ぼふ",
           "ゔぉう", "ゔぉぅ", "ゔぉー", "ゔぉお", "ゔぉぉ", "ゔぉー"},
          {"ぽう", "ぽぅ", "ぽお", "ぽぉ", "ぽー", "ぱう", "ぱふ", "ぽふ"},
          {"ぉう", "ぉぅ", "ぉお", "ぉぉ", "ぉー"},
          {"ょう", "ょぅ", "ょお", "ょぉ", "ょー"},

          {"ゔ", "ぶ"},
          {"ゔぁ", "ば"},
          {"ゔぃ", "び"},
          {"ゔぇ", "べ"},
          {"ゔぉ", "ぼ"},

          {"は", "わ"},
          {"ひ", "い"},
          {"ふ", "う"},
          {"へ", "え"},
          {"ほ", "お"},
          {"じ", "ぢ"},
          {"ず", "づ"},
          {"お", "を"},
          {"い", "ゐ"},
          {"え", "ゑ"},
          {"か", "くわ", "くゎ"},
          {"が", "ぐわ", "ぐゎ"},
          {"ん", "む"},
          {"うぁ", "わ"},

          // Disallowed due to many false positives.
          // e.g. 三叉 みつまた != みっまた.
          // {"つ", "っ"},

          {"きゃ", "きや"},
          {"ぎゃ", "ぎや"},
          {"しゃ", "しや"},
          {"じゃ", "じや", "ぢや", "ぢゃ"},
          {"ちゃ", "ちや"},
          {"にゃ", "にや"},
          {"ひゃ", "ひや"},
          {"びゃ", "びや"},
          {"ぴゃ", "ぴや"},
          {"みゃ", "みや"},
          {"りゃ", "りや"},

          {"きゃあ", "きゃー"},
          {"ぎゃあ", "ぎゃー"},
          {"しゃあ", "しゃー"},
          {"じゃあ", "じゃー", "ぢゃあ", "ぢゃー"},
          {"ちゃあ", "ちゃー"},
          {"にゃあ", "にゃー"},
          {"ひゃあ", "ひゃー"},
          {"びゃあ", "びゃー"},
          {"ぴゃあ", "ぴゃー"},
          {"みゃあ", "みゃー"},
          {"りゃあ", "りゃー"},

          {"きゅ", "きゆ"},
          {"ぎゅ", "ぎゆ"},
          {"しゅ", "しゆ"},
          {"じゅ", "じゆ", "ぢゆ", "ぢゅ"},
          {"ちゅ", "ちゆ"},
          {"にゅ", "にゆ"},
          {"ひゅ", "ひゆ"},
          {"びゅ", "びゆ"},
          {"ぴゅ", "ぴゆ"},
          {"みゅ", "みゆ"},
          {"りゅ", "りゆ"},

          {"きょ", "きよ"},
          {"ぎょ", "ぎよ"},
          {"しょ", "しよ"},
          {"じょ", "じよ", "ぢよ", "ぢょ"},
          {"ちょ", "ちよ"},
          {"にょ", "によ"},
          {"ひょ", "ひよ"},
          {"びょ", "びよ"},
          {"ぴょ", "ぴよ"},
          {"みょ", "みよ"},
          {"りょ", "りよ"},

          // グアバ https://ja.wikipedia.org/wiki/%E3%82%B0%E3%82%A2%E3%83%90
          {"ぐぁ", "ぐあ", "ぐゎ"},

          {"きゅう", "きう", "きふ", "きゆう", "きゅー"},
          {"ぎゅう", "ぎう", "ぎふ", "ぎゆう", "ぎゅー"},
          {"しゅう", "しう", "しふ", "しゆう", "しゅー"},
          {"じゅう", "じう", "じふ", "じゆう", "ぢう", "ぢふ", "ぢゆう",
           "じゅー", "ぢゅー", "ぢゅう", "ぢゅー"},
          {"ちゅう", "ちう", "ちふ", "ちゆう", "ちゅー"},
          {"にゅう", "にう", "にふ", "にゆう", "にゅー"},
          {"ひゅう", "ひう", "ひふ", "ひゆう", "ひゅー"},
          {"びゅう", "びう", "びふ", "びゆう", "びゅー"},
          {"ぴゅう", "ぴう", "ぴふ", "ぴゆう", "ぴゅー"},
          {"みゅう", "みう", "みふ", "みゆう", "みゅー"},
          {"ゆう", "いう", "いふ", "ゆう", "ゆふ", "ゆー"},
          {"りゅう", "りう", "りふ", "りゆう", "りゅー"},
          {"きょう", "けう", "けふ", "きやう", "きよう", "きょー", "きよー",
           "きやふ", "きよふ"},
          {"ぎょう", "げう", "げふ", "ぎやう", "ぎよう", "ぎょー", "ぎよー",
           "ぎやふ", "ぎよふ"},
          {"しょう", "せう", "せふ", "しやう", "しよう", "しょー", "しよー",
           "しよふ", "しやふ"},
          {"じょう", "ぜう",   "ぜふ",   "じやう", "じよう", "ぢやう", "ぢよう",
           "でう",   "でふ",   "ぢょう", "でう",   "でふ",   "じょー", "ぢょー",
           "じよふ", "じやふ", "ぢよふ", "ぢやふ", "じよー", "ぢよー"},
          {"ちょう", "てう", "てふ", "ちやう", "ちよう", "ちょー", "ちよー",
           "ちよふ", "ちやふ"},
          {"にょう", "ねう", "ねふ", "にやう", "によう", "にょー", "によー",
           "にやふ", "によふ"},
          {"ひょう", "へう", "へふ", "ひやう", "ひよう", "ひょー", "ひよー",
           "ひやふ", "ひよふ"},
          {"びょう", "べう", "べふ", "びやう", "びよう", "びょー", "びよー",
           "びやふ", "びよふ"},
          {"ぴょう", "ぺう", "ぺふ", "ぴやう", "ぴよう", "ぴょー", "ぴよー",
           "ぴやふ", "ぴよふ"},
          {"みょう", "めう", "めふ", "みやう", "みよう", "みょー", "みよー",
           "みやふ", "みよふ"},
          {"りょう", "れう", "れふ", "りやう", "りよう", "りょー", "りよー",
           "りやふ", "りよふ"},
      });

      absl::btree_map<absl::string_view, absl::InlinedVector<int, 2>> data_map;
      for (int i = 0; i < kRules->size(); ++i)
        for (const char* p : (*kRules)[i]) data_map[p].emplace_back(i);

      marisa::Keyset keyset;
      for (const auto& it : data_map)
        keyset.push_back(it.first.data(), it.first.size());
      trie_.build(keyset);

      data_.resize(keyset.num_keys());
      std::size_t i = 0;
      for (auto& it : data_map) {
        auto& v = it.second;
        absl::c_sort(v);  // dedup
        v.erase(std::unique(v.begin(), v.end()), v.end());
        data_[keyset[i].id()] = std::move(v);
        ++i;
      }
    }

    int MatchGreedyStep(absl::string_view& text, absl::string_view& prefix,
                        bool& had_ambiguity) const {
      std::size_t best_text_len = 0;
      std::size_t best_prefix_len = 0;
      std::size_t max_matched_len = 0;
      int fuzzy_match_count = 0;

      marisa::Agent agent_prefix;
      agent_prefix.set_query(prefix.data(), prefix.size());
      while (trie_.common_prefix_search(agent_prefix)) {
        const std::size_t p_len = agent_prefix.key().length();
        const std::size_t p_id = agent_prefix.key().id();

        marisa::Agent agent_text;
        agent_text.set_query(text.data(), text.size());
        while (trie_.common_prefix_search(agent_text)) {
          const std::size_t t_len = agent_text.key().length();
          // Skip when seeing the same prefix; exact character matching handles
          // identical substrings with a higher score and finer alignments.
          if (prefix.substr(0, p_len) == text.substr(0, t_len)) continue;

          const std::size_t total_len = p_len + t_len;
          if (had_ambiguity && total_len <= max_matched_len) continue;
          if (!SharesRule(data_[p_id], data_[agent_text.key().id()])) continue;

          ++fuzzy_match_count;
          if (total_len > max_matched_len) {
            max_matched_len = total_len;
            best_prefix_len = p_len;
            best_text_len = t_len;
          }
        }
      }

      if (max_matched_len > 0) {
        if (fuzzy_match_count > 1) {
          had_ambiguity = true;
        } else if (!had_ambiguity) {
          std::size_t exact_text_len = 0;
          std::size_t exact_prefix_len = 0;
          if (DecodeUtf8(text, &exact_text_len) ==
              DecodeUtf8(prefix, &exact_prefix_len)) {
            had_ambiguity = true;
          }
        }
        text.remove_prefix(best_text_len);
        prefix.remove_prefix(best_prefix_len);
        return 1;
      }

      std::size_t exact_text_len = 0;
      std::size_t exact_prefix_len = 0;
      if (DecodeUtf8(text, &exact_text_len) ==
          DecodeUtf8(prefix, &exact_prefix_len)) {
        text.remove_prefix(exact_text_len);
        prefix.remove_prefix(exact_prefix_len);
        return 2;
      }

      return 0;
    }

    // Exact forward DP fallback used only when greedy matching fails after
    // encountering an ambiguous step (e.g. を+おお vs お+おー, where greedily
    // matching をお against おお strands お against ー).
    int MatchDp(absl::string_view text, absl::string_view prefix,
                bool require_full_text, int* consumed,
                MatchedAlignments* alignments) const {
      struct DpCell {
        int score = 0;
        std::size_t prev_text_pos = 0;
        std::size_t prev_prefix_pos = 0;
      };

      std::vector<absl::btree_map<std::size_t, DpCell>> dp(prefix.size() + 1);
      dp[0].emplace(0, DpCell{0, 0, 0});

      auto relax = [&](std::size_t next_t, std::size_t next_p, int next_score,
                       std::size_t prev_t, std::size_t prev_p) {
        auto [it, inserted] =
            dp[next_p].emplace(next_t, DpCell{next_score, prev_t, prev_p});
        if (!inserted && next_score > it->second.score) {
          it->second = DpCell{next_score, prev_t, prev_p};
        }
      };

      for (std::size_t p_pos = 0; p_pos < prefix.size(); ++p_pos) {
        if (dp[p_pos].empty()) continue;
        const absl::string_view p_rem = prefix.substr(p_pos);

        absl::InlinedVector<std::pair<std::size_t, std::size_t>, 4>
            prefix_matches;
        marisa::Agent agent_prefix;
        agent_prefix.set_query(p_rem.data(), p_rem.size());
        while (trie_.common_prefix_search(agent_prefix)) {
          prefix_matches.emplace_back(agent_prefix.key().length(),
                                      agent_prefix.key().id());
        }

        std::size_t exact_p_len = 0;
        const char32_t p_cp = DecodeUtf8(p_rem, &exact_p_len);

        for (const auto& [t_pos, cell] : dp[p_pos]) {
          if (t_pos >= text.size()) continue;
          const absl::string_view t_rem = text.substr(t_pos);

          std::size_t exact_t_len = 0;
          if (DecodeUtf8(t_rem, &exact_t_len) == p_cp) {
            relax(t_pos + exact_t_len, p_pos + exact_p_len, cell.score + 2,
                  t_pos, p_pos);
          }

          if (!prefix_matches.empty()) {
            marisa::Agent agent_text;
            agent_text.set_query(t_rem.data(), t_rem.size());
            while (trie_.common_prefix_search(agent_text)) {
              const std::size_t t_len = agent_text.key().length();
              const auto& t_rules = data_[agent_text.key().id()];
              const absl::string_view t_sub = t_rem.substr(0, t_len);
              for (const auto& [p_len, p_id] : prefix_matches) {
                if (p_rem.substr(0, p_len) == t_sub) continue;
                if (!SharesRule(data_[p_id], t_rules)) continue;
                relax(t_pos + t_len, p_pos + p_len, cell.score + 1, t_pos,
                      p_pos);
              }
            }
          }
        }
      }

      const auto& end_states = dp[prefix.size()];
      if (end_states.empty()) return 0;

      std::size_t best_t = 0;
      int best_score = 0;
      if (require_full_text) {
        const auto it = end_states.find(text.size());
        if (it == end_states.end()) return 0;
        best_t = it->first;
        best_score = it->second.score;
      } else {
        for (const auto& [t_pos, cell] : end_states) {
          if (cell.score > best_score ||
              (cell.score == best_score && t_pos > best_t)) {
            best_score = cell.score;
            best_t = t_pos;
          }
        }
      }

      if (consumed != nullptr) *consumed = static_cast<int>(best_t);
      if (alignments != nullptr) {
        alignments->clear();
        std::size_t cur_t = best_t;
        std::size_t cur_p = prefix.size();
        alignments->emplace_back(cur_t, cur_p);
        while (cur_p > 0) {
          const DpCell& cell = dp[cur_p].at(cur_t);
          cur_t = cell.prev_text_pos;
          cur_p = cell.prev_prefix_pos;
          alignments->emplace_back(cur_t, cur_p);
        }
        absl::c_reverse(*alignments);
      }
      return best_score;
    }

   private:
    static bool SharesRule(const absl::InlinedVector<int, 2>& v1s,
                           const absl::InlinedVector<int, 2>& v2s) {
      for (const int v1 : v1s) {
        for (const int v2 : v2s) {
          if (v1 == v2) return true;
        }
      }
      return false;
    }

    std::vector<absl::InlinedVector<int, 2>> data_;
    marisa::Trie trie_;
  };

  static const auto* matcher = new CharMatcher;

  if (alignments != nullptr) alignments->clear();
  if (text.empty() || prefix.empty()) {
    if (consumed != nullptr) *consumed = 0;
    if (alignments != nullptr) alignments->emplace_back(0, 0);
    return 0;
  }

  int total_score = 0;
  const absl::string_view original_text = text;
  const absl::string_view original_prefix = prefix;
  bool had_ambiguity = false;

  auto add_alignments = [&]() {
    if (alignments != nullptr) {
      alignments->emplace_back(original_text.size() - text.size(),
                               original_prefix.size() - prefix.size());
    }
  };

  while (!prefix.empty() && !text.empty()) {
    add_alignments();
    const int score = matcher->MatchGreedyStep(text, prefix, had_ambiguity);
    if (score == 0) break;
    total_score += score;
  }

  add_alignments();

  const int greedy_consumed =
      static_cast<int>(original_text.size() - text.size());
  if (prefix.empty() && (!require_full_text || text.empty())) {
    if (consumed != nullptr) *consumed = greedy_consumed;
    return total_score;
  }

  if (had_ambiguity) {
    const int dp_score =
        matcher->MatchDp(original_text, original_prefix, require_full_text,
                         consumed, alignments);
    if (dp_score > 0) return dp_score;
  }

  if (consumed != nullptr) *consumed = greedy_consumed;
  return 0;
}

}  // namespace

int FuzzyPronMatch(absl::string_view pron1, absl::string_view pron2,
                   MatchedAlignments* alignments) {
  int consumed = 0;
  return FuzzyPronMatchImpl(pron1, pron2, /*require_full_text=*/true, &consumed,
                            alignments);
}

int FuzzyPronStartsWith(absl::string_view text, absl::string_view prefix,
                        int* consumed, MatchedAlignments* alignments) {
  return FuzzyPronMatchImpl(text, prefix, /*require_full_text=*/false, consumed,
                            alignments);
}

}  // namespace mecari
