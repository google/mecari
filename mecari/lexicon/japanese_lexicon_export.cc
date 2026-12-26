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

#include "mecari/lexicon/japanese_lexicon_export.h"

#include <cstdint>

#include "mecari/corpus.pb.h"
#include "mecari/lexicon/japanese_dictionary_tag.h"
#include "mecari/lexicon/japanese_lexicon.h"
#include "mecari/lexicon/japanese_pronunciation_list_data.h"

namespace mecari {

TextDictionary ExportJapaneseLexiconToTextDictionary(
    const HamlexJapaneseLexicon& lexicon) {
  TextDictionary result;
  if (lexicon.size() == 0) return result;

  for (const HamlexJapaneseLexicon::Entries& spelling_entries :
       lexicon.PredictiveSearch("")) {
    for (const HamlexJapaneseLexicon::Entry& entry : spelling_entries.entries) {
      Token& token = *result.add_entries();
      token.set_surface(spelling_entries.spelling);
      for (const JapanesePronunciationListData::PronunciationPart& part :
           entry.pronunciation) {
        Token::PronPart& pron_part = *token.add_pron_parts();
        pron_part.set_pron(part.pron);
        for (const std::uint8_t accent : part.accents) {
          pron_part.add_lex_accent_type(accent);
        }
        if (!part.spelling.empty()) {
          pron_part.set_spelling(part.spelling);
        }
      }
      if (token.pron_parts().empty()) {
        token.add_pron_parts()->set_pron("*");
      }
      JapaneseDictionaryTagMaskType mask = entry.tags;
      while (mask != 0) {
        const auto bit = static_cast<JapaneseDictionaryTagMaskType>(
            mask & static_cast<JapaneseDictionaryTagMaskType>(-mask));
        mask = static_cast<JapaneseDictionaryTagMaskType>(mask - bit);
        token.add_tags(JapaneseDictionaryTagToProto(
            static_cast<JapaneseDictionaryTag>(bit)));
      }
      if (entry.mecab_context_info.has_value()) {
        token.set_cost(entry.mecab_context_info->cost);
        token.set_lid(entry.mecab_context_info->lid);
        token.set_rid(entry.mecab_context_info->rid);
      }
    }
  }
  return result;
}

}  // namespace mecari
