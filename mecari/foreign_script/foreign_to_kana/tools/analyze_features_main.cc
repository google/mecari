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

// Analyzes trained feature weights per category.
//
// For each feature category (everything before '=' in the feature key), counts
// how many times the category fires across all lattice nodes in the input data,
// and how many of those fires have a non-zero model weight.
//
// Usage:
//   analyze_features_main \
//     --model=/path/to/foreign_to_kana.bin \
//     --input=/path/to/foreign_to_kana_train_aligned.tsv
//
// Output (sorted by category name):
//   category                     fires    nonzero  kept_%
//   -------------------------------------------------------
//   EM                              ...      ...    ...%
//   R                               ...      ...    ...%
//   R+G                             ...      ...    ...%
//   ...

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "absl/algorithm/container.h"
#include "absl/container/btree_map.h"
#include "absl/flags/flag.h"
#include "absl/log/check.h"
#include "absl/log/log.h"
#include "absl/strings/str_split.h"
#include "absl/strings/string_view.h"
#include "flatbuffers/buffer.h"
#include "gloop/base/init_google.h"
#include "gloop/base/sysinfo.h"
#include "gloop/thread/fiber/bundle.h"
#include "gloop/thread/fiber/channel.h"
#include "gloop/thread/fiber/fiber-options.h"
#include "gloop/thread/fiber/fiber.h"
#include "gloop/thread/fiber/init-domain.h"
#include "mecari/filesystem.h"
#include "mecari/foreign_script/foreign_to_kana/foreign_to_kana.h"
#include "mecari/foreign_script/foreign_to_kana/foreign_to_kana_model_data.lite.fbs.h"
#include "mecari/foreign_script/foreign_to_kana/g2p_feature_extractor.h"
#include "mecari/foreign_script/foreign_to_kana/g2p_lattice.h"
#include "mecari/foreign_script/foreign_to_kana/lattice_populator.h"
#include "mecari/foreign_script/foreign_to_kana/vocabulary/g2p_vocabulary.h"
#include "mecari/foreign_script/foreign_to_kana/vocabulary/g2p_vocabulary.lite.fbs.h"
#include "subako_nlp/structured_perceptron/feature.h"
#include "subako_nlp/structured_perceptron/feature_indexer.h"
#include "subako_nlp/unicode/grapheme_clusters.h"
#include "unicode/brkiter.h"

ABSL_FLAG(std::string, model, "",
          "Path to the trained model binary (size-prefixed FlatBuffer).");
ABSL_FLAG(std::string, input, "",
          "Path to a TSV file whose first column contains the surface words to "
          "analyse (e.g. the aligned training TSV).");

namespace mecari::foreign_to_kana {
namespace {

struct CategoryStats {
  int64_t total_fires = 0;
  int64_t nonzero_fires = 0;
  double total_score = 0.0;

  CategoryStats& operator+=(const CategoryStats& other) {
    total_fires += other.total_fires;
    nonzero_fires += other.nonzero_fires;
    total_score += other.total_score;
    return *this;
  }
};

void Run() {
  const std::string model_path = absl::GetFlag(FLAGS_model);
  const std::string input_path = absl::GetFlag(FLAGS_input);
  QCHECK(!model_path.empty()) << "--model is required";
  QCHECK(!input_path.empty()) << "--input is required";

  // Load model.
  std::string model_data;
  QCHECK_OK(mecari::filesystem::GetContents(model_path, &model_data,
                                            /*is_binary=*/true));
  QCHECK(ForeignToKanaModelDataBufferHasIdentifier(model_data.data()))
      << "Model file is not a valid ForeignToKanaModelData FlatBuffer.";
  const ForeignToKanaModelData* model_fb =
      GetForeignToKanaModelData(model_data.data());

  // Reconstruct feature indexer (carries the trained weights).
  std::unique_ptr<subako_nlp::FeatureIndexer> feature_indexer =
      subako_nlp::FeatureIndexer::New(model_fb->feature_indexer_nested_root());
  QCHECK(feature_indexer) << "Failed to create FeatureIndexer";
  QCHECK_OK(feature_indexer->status());

  // Reconstruct vocabulary.
  const auto* vocab_bytes = model_fb->vocabulary();
  QCHECK(vocab_bytes) << "Vocabulary missing in model";
  const auto* vocab_fb =
      flatbuffers::GetRoot<G2PVocabularyFb>(vocab_bytes->data());
  auto vocab_or = G2PVocabulary::From(vocab_fb);
  QCHECK_OK(vocab_or);
  G2PVocabulary vocabulary = std::move(*vocab_or);
  G2PFeatureExtractor feature_extractor;

  const int num_workers = NumCPUs();
  std::vector<absl::btree_map<std::string, CategoryStats>> stats_per_worker(
      num_workers);
  std::atomic<int> num_words{0};
  std::atomic<int> num_skipped{0};
  thread::Channel<std::string> channel(1000);
  thread::Bundle bundle;
  for (int i = 0; i < num_workers; ++i) {
    bundle.Add([&, worker_i = i] {
      auto& stats = stats_per_worker[worker_i];
      std::string surface;
      G2PLattice lattice;
      while (channel.reader()->Read(&surface)) {
        // Normalize (fold case + NFC), as done during training/inference.
        auto normalized_or = NormalizeSurface(surface);
        if (!normalized_or.ok()) {
          num_skipped.fetch_add(1, std::memory_order_relaxed);
          continue;
        }
        const std::string& normalized = *normalized_or;

        auto clusters_or = subako_nlp::SplitGraphemeClusters(normalized);
        if (!clusters_or.ok() || clusters_or->empty()) {
          num_skipped.fetch_add(1, std::memory_order_relaxed);
          continue;
        }
        const std::vector<absl::string_view>& clusters = *clusters_or;

        G2PLattice lattice;
        if (!PopulateLattice(lattice, normalized, clusters, vocabulary).ok()) {
          num_skipped.fetch_add(1, std::memory_order_relaxed);
          continue;
        }

        lattice.AllocateFeatureVectors(/*debug=*/true);
        feature_extractor.PopulateFeatures(clusters, *feature_indexer, &lattice,
                                           /*debug=*/true,
                                           /*include_all_in_debug=*/true);

        for (const G2PNode& node : lattice.each_begin_node()) {
          if (node.debug_feature_vector == nullptr) continue;
          for (const subako_nlp::DebugFeature& feat :
               *node.debug_feature_vector) {
            // Category = everything before the first '=' in the key.
            const auto eq_pos = feat.key.find('=');
            const std::string category = (eq_pos == std::string::npos)
                                             ? feat.key
                                             : feat.key.substr(0, eq_pos);
            auto& s = stats[category];
            ++s.total_fires;
            if (feat.score != 0.0f) {
              ++s.nonzero_fires;
              s.total_score += std::abs(feat.score);
            }
          }
        }
        num_words.fetch_add(1, std::memory_order_relaxed);
      }
    });
  }

  auto input_file_or = mecari::filesystem::NewReadableFile(input_path);
  QCHECK_OK(input_file_or.status());
  std::string line;
  while (true) {
    const auto has_line = (*input_file_or)->ReadLine(line);
    QCHECK_OK(has_line.status());
    if (!*has_line) break;
    // Take the first tab-separated column (surface word).
    const absl::string_view surface = *absl::StrSplit(line, '\t').begin();
    if (surface.empty()) continue;
    channel.writer()->Write(std::string(surface));
  }
  channel.writer()->Close();
  bundle.JoinAll();

  LOG(INFO) << "Processed " << num_words.load() << " words, skipped "
            << num_skipped.load() << ".";

  // Combine stats from all workers.
  absl::btree_map<std::string, CategoryStats> stats;
  for (const auto& stats_per_worker : stats_per_worker) {
    for (const auto& [cat, s] : stats_per_worker) {
      stats[cat] += s;
    }
  }

  std::vector<std::pair<std::string, CategoryStats>> sorted_stats;
  for (const auto& [cat, s] : stats) {
    sorted_stats.push_back({cat, s});
  }
  absl::c_sort(sorted_stats, [](const auto& a, const auto& b) {
    return a.second.total_fires > b.second.total_fires;
  });
  std::printf("%-36s %10s %10s %8s %12s\n", "category", "fires", "nonzero",
              "kept_%", "μ(|score!=0|)");
  std::printf("%s\n", std::string(80, '-').c_str());
  for (const auto& [cat, s] : sorted_stats) {
    const double kept_pct =
        s.total_fires > 0 ? 100.0 * s.nonzero_fires / s.total_fires : 0.0;
    std::printf("%-36s %10lld %10lld %7.2f%% %10.4f\n", cat.c_str(),
                static_cast<long long>(s.total_fires),
                static_cast<long long>(s.nonzero_fires), kept_pct,
                s.nonzero_fires > 0 ? s.total_score / s.nonzero_fires : 0);
  }
}

}  // namespace
}  // namespace mecari::foreign_to_kana

int main(int argc, char** argv) {
  InitGoogle(argv[0], &argc, &argv, /*remove_flags=*/true);
  thread::TreeOptions tree_options;
  tree_options.set_max_cpu_slots(thread::DefaultDomain()->max_concurrency());
  thread::NewTree(tree_options, [] { mecari::foreign_to_kana::Run(); })->Join();
  return 0;
}
