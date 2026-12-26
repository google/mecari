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

#ifndef MECARI_JAPANESE_MCORPUS_FORMAT_H_
#define MECARI_JAPANESE_MCORPUS_FORMAT_H_

#include <iosfwd>
#include <ostream>
#include <string>

#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "mecari/corpus.pb.h"

namespace mecari {

// Parses/Serializes training corpus in the mcorpus format.
absl::Status ParseMcorpus(absl::string_view contents, bool add_line_summary,
                          absl::string_view summary_prefix,
                          TrainingCorpus* corpus);
absl::Status ParseMcorpusSentence(absl::string_view contents,
                                  AnnotatedSentence* sentence);

// Joins mcorpus lines as one sentence with literal newlines. Keeps whitespace
// in token surfaces rather than folding it into has_preceding_space, so callers
// can map the original token boundaries through whole-text normalization.
absl::StatusOr<AnnotatedSentence> ParseMcorpusSentenceWithRawSurfaces(
    absl::string_view contents);

absl::Status SerializeMcorpus(const TrainingCorpus& corpus, std::ostream* out);
absl::StatusOr<std::string> SerializeMcorpus(const TrainingCorpus& corpus);

absl::Status SerializeMcorpusLine(const AnnotatedSentence& sentence,
                                  std::ostream* out);
absl::StatusOr<std::string> SerializeMcorpusLine(
    const AnnotatedSentence& sentence);

}  // namespace mecari

#endif  // MECARI_JAPANESE_MCORPUS_FORMAT_H_
