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

#include "mecari/lexicon/builder/japanese_dictionary_prune.h"

#include <cstddef>
#include <vector>

#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "mecari/corpus.pb.h"
#include "mecari/japanese_util.h"
#include "mecari/lexicon/builder/japanese_dictionary_extract_lseq.h"
#include "mecari/lexicon/dictionary_prune.h"
#include "mecari/proto_util.h"

namespace mecari {

absl::Status DictionaryPrune(TextDictionary& text_dictionary,
                             TrainingCorpus& training_corpus,
                             TextDictionary& lseq_dictionary) {
  ABSL_RETURN_IF_ERROR(
      RemoveUnnecessaryVocab(training_corpus, &text_dictionary));
  ABSL_ASSIGN_OR_RETURN(
      lseq_dictionary, DictionaryExtractLseq(text_dictionary, training_corpus));
  return CaseFoldDictionary(&text_dictionary);
}

absl::Status DictionaryPruneForTenji(TextDictionary& text_dictionary,
                                     TrainingCorpus& training_corpus,
                                     TrainingCorpus& test_corpus) {
  std::vector<size_t> pruned_indices;
  for (size_t i = 0; i < text_dictionary.entries_size(); ++i) {
    const Token& entry = text_dictionary.entries(i);
    if (japanese_util::ContainsNonKanaOrKanjiLetter(entry.surface())) {
      pruned_indices.push_back(i);
    }
  }

  // Mark the pruned entries with an unknown pron.
  for (TrainingCorpus* corpus : {&training_corpus, &test_corpus})
    for (AnnotatedSentence& sentence : *corpus->mutable_sentences()) {
      for (Token& token : *sentence.mutable_tokens()) {
        if (japanese_util::ContainsNonKanaOrKanjiLetter(token.surface())) {
          token.clear_pron_parts();
          token.add_pron_parts()->set_pron("*");
          token.set_token_type(Token::LITERAL);
          token.clear_semiotic_types();
        }
      }
    }

  mecari::RemoveAt(text_dictionary.mutable_entries(), pruned_indices);

  return absl::OkStatus();
}

}  // namespace mecari
