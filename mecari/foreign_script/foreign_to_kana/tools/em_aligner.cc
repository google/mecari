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

#include "mecari/foreign_script/foreign_to_kana/tools/em_aligner.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "absl/container/flat_hash_map.h"
#include "absl/container/flat_hash_set.h"
#include "absl/log/check.h"
#include "absl/log/log.h"
#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/ascii.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/str_join.h"
#include "absl/strings/str_split.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "gloop/thread/threadpool.h"
#include "mecari/filesystem.h"
#include "mecari/foreign_script/foreign_to_kana/hiragana_to_romaji.h"
#include "mecari/foreign_script/foreign_to_kana/romaji_to_kana.h"
#include "subako_nlp/unicode/grapheme_clusters.h"

namespace mecari::foreign_to_kana {

namespace {

constexpr double kFailedToAlign = -1e37;

// Return exp(log(x) + log(y))
// If flag is true, return y.
double LogSumExp(double x, double y, bool flg) {
  if (flg) return y;
  const double vmin = std::min(x, y);
  const double vmax = std::max(x, y);
  if (vmax > vmin + 50) {
    return vmax;
  } else {
    return vmax + std::log(std::exp(vmin - vmax) + 1.0);
  }
}

bool IsAsciiVowel(char c) {
  return c == 'a' || c == 'i' || c == 'u' || c == 'e' || c == 'o';
}

}  // namespace

absl::Status EMAligner::Train(absl::Span<const TrainingPair> input) {
  std::vector<std::string> input_romaji;
  input_romaji.reserve(input.size());
  for (const auto& [surface, hiragana] : input) {
    ABSL_ASSIGN_OR_RETURN(std::string romaji, HiraganaToRomaji(hiragana));
    input_romaji.push_back(std::move(romaji));
  }

  std::vector<std::pair<std::vector<absl::string_view>, absl::string_view>>
      parsed_inputs;
  for (std::size_t i = 0; i < input.size(); ++i) {
    ABSL_ASSIGN_OR_RETURN(std::vector<absl::string_view> graphemes,
                          subako_nlp::SplitGraphemeClusters(input[i].surface));
    parsed_inputs.emplace_back(std::move(graphemes), input_romaji[i]);
  }

  // Warm-start logprob_ from supervised token pairs as a Bayesian prior.
  // For each surface span seen in supervised alignments, emission probabilities
  // are initialized uniformly over the known readings, while all other readings
  // fall back to kDefaultCost. This guides the first E-step toward correct
  // (typically shorter) alignments without requiring the length penalty to
  // discover them from a flat prior.
  for (const auto& [g, readings] : supervised_token_readings_) {
    const double log_p = std::log(1.0 / readings.size());
    for (const auto& m : readings) {
      logprob_[g][m] = log_p;
    }
  }

  double old_gain = 1.0;
  for (int iter = 0; iter < iterations_; ++iter) {
    // We use a fixed number of threads to ensure determinism.
    constexpr int kNumThreads = 64;
    std::vector<EmissionTable> soft_freq(kNumThreads);
    std::vector<double> gains(kNumThreads, 0.0);

    {
      auto pool = std::make_unique<ThreadPool>(kNumThreads);
      for (int n = 0; n < kNumThreads; ++n) {
        pool->Schedule([&, n, iter]() {
          for (size_t i = n; i < parsed_inputs.size(); i += kNumThreads) {
            const auto& [graphemes, romaji] = parsed_inputs[i];
            Alignment viterbi;
            const double g =
                RunEStep(graphemes, romaji, &viterbi, &soft_freq[n]);
            if (g == kFailedToAlign) {
              if (iter == 0) {
                LOG(WARNING)
                    << "Failed to align [" << absl::StrJoin(graphemes, "")
                    << "] to [" << romaji << "]";
              }
            } else {
              gains[n] += g;
            }
          }
        });
      }
    }

    soft_freq_.clear();
    double gain = 0.0;
    for (int n = 0; n < kNumThreads; ++n) {
      gain += gains[n];
      for (const auto& it : soft_freq[n]) {
        for (const auto& it2 : it.second) {
          soft_freq_[it.first][it2.first] += it2.second;
        }
      }
    }

    LOG(INFO) << "Iteration: " << iter << " Gain: " << gain;

    constexpr double kEPS = 0.0001;
    if (iter > 0 && std::fabs((gain - old_gain) / old_gain) <= kEPS) break;
    old_gain = gain;

    RunMStep();
    size_t num_logprob_entries = 0;
    for (const auto& it : logprob_) num_logprob_entries += it.second.size();
    LOG(INFO) << "  logprob_ entries: " << num_logprob_entries;
  }
  return absl::OkStatus();
}
absl::Status EMAligner::LoadSupervisedAlignments(absl::string_view path) {
  absl::flat_hash_set<std::string> unique_tokens;
  ABSL_ASSIGN_OR_RETURN(auto file, mecari::filesystem::NewReadableFile(path));
  std::string line;
  while (true) {
    ABSL_ASSIGN_OR_RETURN(const bool has_line, file->ReadLine(line));
    if (!has_line) break;
    const std::vector<absl::string_view> parts =
        absl::StrSplit(line, '\t', absl::SkipEmpty());

    if (parts.size() != 3) continue;
    std::string surface = std::string(absl::StripAsciiWhitespace(parts[0]));
    absl::string_view target_reading = absl::StripAsciiWhitespace(parts[1]);
    absl::string_view alignment_str = absl::StripAsciiWhitespace(parts[2]);

    Alignment alignment;
    std::string reconstructed_reading;
    std::string reconstructed_surface;
    for (const absl::string_view token :
         absl::StrSplit(alignment_str, ' ', absl::SkipEmpty())) {
      auto parts = absl::StrSplit(token, '|');
      auto it = parts.begin();
      if (it == parts.end()) {
        return absl::InvalidArgumentError(
            absl::StrCat("Invalid alignment: ", alignment_str));
      }
      absl::string_view g = *it++;
      if (it == parts.end()) {
        return absl::InvalidArgumentError(
            absl::StrCat("Invalid alignment: ", alignment_str));
      }
      absl::string_view m = *it++;
      if (it != parts.end()) {
        return absl::InvalidArgumentError(
            absl::StrCat("Invalid alignment: ", alignment_str));
      }
      alignment.emplace_back(g, m);
      absl::StrAppend(&reconstructed_reading, m);
      absl::StrAppend(&reconstructed_surface, g);
    }
    auto reconstructed_hiragana_or = RomajiToHiragana(reconstructed_reading);
    if (!reconstructed_hiragana_or.ok()) {
      return absl::InvalidArgumentError(
          absl::StrCat("Failed to convert Romaji '", reconstructed_reading,
                       "' to Hiragana for word '", surface,
                       "': ", reconstructed_hiragana_or.status().message()));
    }
    std::string reconstructed_hiragana = *reconstructed_hiragana_or;

    if (reconstructed_hiragana != target_reading) {
      return absl::InvalidArgumentError(
          absl::StrCat("Reconstructed reading '", reconstructed_hiragana,
                       "' does not match target reading '", target_reading,
                       "' for word '", surface, "'"));
    }
    if (reconstructed_surface != surface) {
      return absl::InvalidArgumentError(
          absl::StrCat("Reconstructed surface '", reconstructed_surface,
                       "' does not match target surface '", surface, "'"));
    }
    for (const auto& [g, r] : alignment) {
      supervised_token_readings_[g].insert(r);
      unique_tokens.insert(absl::StrCat(g, "|", r));
    }
    supervised_alignments_[surface] = std::move(alignment);
  }
  LOG(INFO) << "Loaded " << supervised_alignments_.size()
            << " supervised alignments (" << unique_tokens.size()
            << " unique grapheme-romaji token pairs)";
  return absl::OkStatus();
}

absl::StatusOr<EMAligner::Alignment> EMAligner::Align(
    absl::string_view surface, absl::string_view hiragana) const {
  ABSL_ASSIGN_OR_RETURN(auto input_graphemes,
                        subako_nlp::SplitGraphemeClusters(surface));
  ABSL_ASSIGN_OR_RETURN(std::string romaji, HiraganaToRomaji(hiragana));
  Alignment viterbi;
  EmissionTable soft_freq;
  RunEStep(input_graphemes, romaji, &viterbi, &soft_freq);
  return viterbi;
}

double EMAligner::RunEStep(absl::Span<const absl::string_view> graphemes,
                           absl::string_view romaji,
                           Alignment* viterbi_alignment,
                           EmissionTable* soft_freq) const {
  const int n = graphemes.size();
  const int m = romaji.size();

  // Check if we have a supervised alignment for this word.
  const std::string surface = absl::StrJoin(graphemes, "");
  auto it = supervised_alignments_.find(surface);
  if (it != supervised_alignments_.end()) {
    *viterbi_alignment = it->second;
    for (const auto& [g, m] : it->second) {
      (*soft_freq)[g][m] += 10.0;
    }
    return 0.0;
  }

  std::vector<std::vector<Token*>> begin_tokens_list(m + 1);
  std::vector<std::vector<Token*>> end_tokens_list(m + 1);

  std::vector<std::unique_ptr<Token>> token_pool;
  auto allocate_token = [&token_pool]() {
    token_pool.push_back(std::make_unique<Token>());
    return token_pool.back().get();
  };

  // add BOS
  {
    Token* token = allocate_token();
    token->surface = "BOS";
    token->reading = "";
    token->surface_begin = -1;
    token->surface_end = 0;
    end_tokens_list[0].push_back(token);
  }

  // add EOS
  {
    Token* token = allocate_token();
    token->surface = "EOS";
    token->reading = "";
    token->surface_begin = n;
    token->surface_end = n + 1;
    begin_tokens_list[m].push_back(token);
  }

  // Lattice construction.
  const auto add_token = [&](std::string&& surface, int grapheme_begin,
                             int grapheme_len, int romaji_begin, int romaji_len,
                             bool is_supervised) {
    Token* token = allocate_token();
    token->surface = std::move(surface);
    token->reading = romaji.substr(romaji_begin, romaji_len);
    token->surface_begin = grapheme_begin;
    token->surface_end = grapheme_begin + grapheme_len;
    const double span = grapheme_len + romaji_len;
    token->logprob = GetLogProb(token->surface, token->reading) -
                     (is_supervised ? 0.0 : length_penalty_) * span * span;

    begin_tokens_list[romaji_begin].push_back(token);
    end_tokens_list[romaji_begin + romaji_len].push_back(token);
  };

  constexpr int kMaxSupervisedGraphemeSpan = 5;
  constexpr int kMaxSupervisedRomajiSpan = 6;
  for (int g_i = 0; g_i < n; ++g_i) {
    for (int g_len = 1;
         g_len <= std::max(kMaxSupervisedGraphemeSpan, max_grapheme_span_) &&
         g_i + g_len <= n;
         ++g_len) {
      // Diagonal band constraint: only consider romaji positions near the
      // expected position on the diagonal, to enforce monotone alignment.
      const int j_expected =
          (n > 0)
              ? static_cast<int>(std::round(static_cast<double>(g_i) / n * m))
              : 0;
      const int j_min = std::max(0, j_expected - diagonal_band_);
      const int j_max = std::min(m - 1, j_expected + diagonal_band_);
      for (int r_i = j_min; r_i <= j_max; ++r_i) {
        for (int r_len = 1;
             r_len <= std::max(kMaxSupervisedRomajiSpan, max_romaji_span_) &&
             r_i + r_len <= m;
             ++r_len) {
          std::string surface;
          for (int i = g_i; i < g_i + g_len; ++i) {
            absl::StrAppend(&surface, graphemes[i]);
          }
          const auto sup_it = supervised_token_readings_.find(surface);
          const bool is_supervised =
              sup_it != supervised_token_readings_.end() &&
              sup_it->second.contains(romaji.substr(r_i, r_len));
          if (!is_supervised &&
              (g_len > max_grapheme_span_ || r_len > max_romaji_span_)) {
            continue;
          }

          // Can't start at in the middle of "n."
          if (romaji[r_i] == '.') continue;

          // A single ASCII vowel cannot be aligned to a span that
          // starts or ends with a consonant
          if (g_len == 1 && IsAsciiVowel(graphemes[g_i][0]) &&
              (!IsAsciiVowel(romaji[r_i]) ||
               (!IsAsciiVowel(romaji[r_i + r_len - 1]) &&
                romaji[r_i + r_len - 1] != '-'))) {
            continue;
          }

          add_token(std::move(surface), g_i, g_len, r_i, r_len, is_supervised);
        }
      }
    }
  }

  // Viterbi
  for (int pos = 0; pos <= m; ++pos) {
    for (Token* right_token : begin_tokens_list[pos]) {
      const Token* best_token = nullptr;
      double best_logprob = kFailedToAlign;
      for (const Token* left_token : end_tokens_list[pos]) {
        if (left_token->surface_end == right_token->surface_begin) {
          const double logprob = left_token->sum_logprob + right_token->logprob;
          if (best_logprob < logprob) {
            best_token = left_token;
            best_logprob = logprob;
          }
        }
      }
      right_token->prev = best_token;
      right_token->sum_logprob = best_logprob;
    }
  }

  // Extract Viterbi path
  viterbi_alignment->clear();
  if (begin_tokens_list[m].empty() ||
      begin_tokens_list[m][0]->prev == nullptr) {
    return kFailedToAlign;
  }

  for (const Token* token = begin_tokens_list[m][0]->prev;
       token->prev != nullptr; token = token->prev) {
    viterbi_alignment->emplace_back(token->surface, token->reading);
  }
  std::reverse(viterbi_alignment->begin(), viterbi_alignment->end());

  // Forward pass. Initialize alpha to -inf so tokens with no valid
  // predecessor produce exp(-inf) = 0 marginals instead of exp(0) = 1.
  constexpr double kNegInf = -std::numeric_limits<double>::infinity();
  for (int pos = 0; pos <= m; ++pos) {
    for (Token* right_token : begin_tokens_list[pos]) {
      right_token->alpha = kNegInf;
      int num_added = 0;
      for (const Token* left_token : end_tokens_list[pos]) {
        if (left_token->surface_end == right_token->surface_begin) {
          if (std::isinf(left_token->alpha)) continue;  // left is unreachable
          right_token->alpha = LogSumExp(
              right_token->alpha, right_token->logprob + left_token->alpha,
              num_added == 0);
          ++num_added;
        }
      }
    }
  }

  // Backward pass. Initialize beta to -inf symmetrically.
  for (int pos = m; pos >= 0; --pos) {
    for (Token* left_token : end_tokens_list[pos]) {
      left_token->beta = kNegInf;
      int num_added = 0;
      for (const Token* right_token : begin_tokens_list[pos]) {
        if (left_token->surface_end == right_token->surface_begin) {
          if (std::isinf(right_token->beta)) continue;  // right is unreachable
          left_token->beta = LogSumExp(left_token->beta,
                                       left_token->logprob + right_token->beta,
                                       num_added == 0);
          ++num_added;
        }
      }
    }
  }

  const double Z = begin_tokens_list[m][0]->alpha;

  // Collect soft frequencies. Skip tokens that are unreachable from either
  // end (alpha=-inf or beta=-inf): they produce a 0 marginal and should not
  // contribute noise to soft_freq.
  for (int pos = 0; pos < m; ++pos) {
    for (const Token* token : begin_tokens_list[pos]) {
      if (token->surface_begin >= 0 && token->surface_end <= n &&
          !std::isinf(token->alpha) && !std::isinf(token->beta)) {
        const double marginal_prob =
            std::exp(token->alpha + token->beta - token->logprob - Z);
        (*soft_freq)[token->surface][token->reading] += marginal_prob;
      }
    }
  }

  return Z;
}

void EMAligner::RunMStep() {
  // Inject virtual counts for supervised token pairs (Constrained EM).
  // This acts as a Dirichlet prior concentrated on supervised (surface,
  // reading) pairs, preventing them from being pruned out of the model when
  // they are outvoted by EM soft-counts from unsupervised words.
  for (const auto& [g, readings] : supervised_token_readings_) {
    for (const auto& m : readings) {
      soft_freq_[g][m] += supervised_token_weight_;
    }
  }

  logprob_.clear();
  constexpr double kSmoothingFreq = 0.00001;
  for (const auto& it : soft_freq_) {
    double sum = 0.0;
    for (const auto& it2 : it.second) {
      sum += it2.second + kSmoothingFreq;
    }
    const double logsum = std::log(sum);
    for (const auto& it2 : it.second) {
      const double log_p = std::log(it2.second + kSmoothingFreq) - logsum;
      // Store all pairs that appeared in soft_freq_, including those whose
      // learned probability is below kDefaultCost. Rare seen pairs should be
      // penalized more in the E-step than truly unseen pairs (for which
      // GetLogProb returns kDefaultCost). This is numerically safe because
      // orphan tokens (alpha=-inf or beta=-inf) are excluded from soft_freq
      // collection, so marginals are always in [0, 1].
      logprob_[it.first][it2.first] = log_p;
    }
  }
}

double EMAligner::GetLogProb(absl::string_view surface,
                             absl::string_view reading) const {
  const auto it = logprob_.find(std::string(surface));
  if (it == logprob_.end()) return kDefaultCost;
  const auto it2 = it->second.find(std::string(reading));
  if (it2 == it->second.end()) return kDefaultCost;
  return it2->second;
}

}  // namespace mecari::foreign_to_kana
