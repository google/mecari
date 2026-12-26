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

#ifndef MECARI_JAPANESE_NODES_TO_SENTENCE_H_
#define MECARI_JAPANESE_NODES_TO_SENTENCE_H_

#include <vector>

#include "absl/algorithm/container.h"
#include "absl/status/status.h"
#include "absl/strings/match.h"
#include "absl/strings/str_cat.h"
#include "gloop/util/status/ret_check.h"
#include "mecari/corpus.pb.h"
#include "mecari/text.h"

namespace mecari {

// Converts a list of nodes to a sentence that would produce the same output.
// The nodes must be from the same lattice. If requested, record the output
// indices of annotation-inserted tokens, excluding unlabeled context. Node
// indices alone are insufficient because adjacent literals and pauses merge.
template <typename NodeT>
absl::Status PopulateAnalyzerResult(
    const Text& text, const std::vector<NodeT*>& nodes,
    AnnotatedSentence* sentence, bool use_oracle_accent = false,
    std::vector<int>* inserted_tokens = nullptr) {
  sentence->Clear();
  if (inserted_tokens != nullptr) inserted_tokens->clear();
  const NodeT* prev_node = nullptr;
  Token* token = nullptr;
  for (const auto* node : nodes) {
    RET_CHECK(!node->subnodes.empty())
        << "node: [" << node->DebugString() << "] text: [" << text.str() << "]";

    // A node's surface begins later than its span <=> node begins with leading
    // whitespace.
    //
    // This is an implementation detail. In most cases,
    // `lattice.has_leading_whitespace(node)` should be used instead
    // but we do not have access to the lattice here.
    const bool has_leading_spaces =
        text.utf8_to_code_point_index(node->surface().data() -
                                      text.str().data()) != node->begin();
    if (node->has_attribute(NodeT::PASSTHROUGH_NODE)) {
      token = sentence->add_tokens();
      token->set_surface(node->surface());
      token->set_has_preceding_space(has_leading_spaces);
      token->mutable_pron_parts()->Reserve(node->subnodes.size());
      for (const auto& subnode : node->subnodes) {
        token->add_pron_parts()->set_pron(subnode.pron());
      }
      token->set_token_type(Token::PASSTHROUGH);
      continue;
    }
    if (node->has_attribute(NodeT::LITERAL_NODE)) {
      // Merge literal nodes together as they do not carry boundary information,
      // unless they have special pronunciation starting with < (used for
      // paralinguistic nodes).
      if (prev_node != nullptr &&
          prev_node->has_attribute(NodeT::LITERAL_NODE)) {
        if (has_leading_spaces) *token->mutable_surface() += ' ';
        absl::StrAppend(token->mutable_surface(), node->surface());
      } else {
        token = sentence->add_tokens();
        token->set_surface(node->surface());
        token->set_has_preceding_space(has_leading_spaces);
        token->add_pron_parts()->set_pron("*");
        token->set_token_type(Token::LITERAL);
      }
      prev_node = node;
      continue;
    }

    token = sentence->add_tokens();
    token->set_surface(node->surface());
    token->set_has_preceding_space(has_leading_spaces);
    for (const auto& subnode : node->subnodes) {
      Token::PronPart& pron_part = *token->add_pron_parts();
      pron_part.set_pron(subnode.pron());
      absl::c_copy(subnode.lex_accent_type(),
                   google::protobuf::RepeatedFieldBackInserter(
                       pron_part.mutable_lex_accent_type()));
      const auto accent =
          use_oracle_accent ? subnode.accent() : subnode.predicted_accent();
      if (accent.has_value()) {
        pron_part.mutable_accent()->set_begin_group(accent->phrase_start);
        pron_part.mutable_accent()->set_type(accent->type);
      }
    }
    if (node->has_attribute(NodeT::COMPOUND_NODE)) {
      token->set_token_type(Token::COMPOUND);
    } else if (node->has_attribute(NodeT::ANY_SIL_NODE)) {
      if (prev_node != nullptr &&
          prev_node->has_attribute(NodeT::ANY_SIL_NODE)) {
        auto* prev_token =
            sentence->mutable_tokens(sentence->tokens_size() - 2);
        absl::StrAppend(prev_token->mutable_surface(),
                        token->has_preceding_space() ? " " : "",
                        token->surface());
        sentence->mutable_tokens()->RemoveLast();
        token = prev_token;
      }
      token->clear_pron_parts();
      token->add_pron_parts()->set_pron("sil");
      token->set_token_type(Token::COMPOUND);
    }
    if (inserted_tokens != nullptr &&
        node->has_attribute(NodeT::ANNOTATION_INSERTED)) {
      const int token_index = sentence->tokens_size() - 1;
      if (inserted_tokens->empty() || inserted_tokens->back() != token_index) {
        inserted_tokens->push_back(token_index);
      }
    }
    prev_node = node;
  }
  return absl::OkStatus();
}

}  // namespace mecari

#endif  // MECARI_JAPANESE_NODES_TO_SENTENCE_H_
