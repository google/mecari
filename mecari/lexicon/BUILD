# Copyright 2026 Google LLC.
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

load("@rules_cc//cc:cc_library.bzl", "cc_library")
load("@rules_cc//cc:cc_test.bzl", "cc_test")
load("@subako_nlp//subako_nlp/bazel:flatbuffers.bzl", "cc_lite_flatbuffers_library", "flatbuffers_library")

package(
    default_applicable_licenses = ["//mecari:license"],
    default_visibility = ["//visibility:public"],
)

flatbuffers_library(
    name = "japanese_pronunciation_list_data_fbs",
    srcs = ["japanese_pronunciation_list_data.fbs"],
    deps = [
        "@subako_nlp//subako_nlp/hamlex/decoders:shrunk_array_fbs",
    ],
)

cc_lite_flatbuffers_library(
    name = "japanese_pronunciation_list_data_cc_fbs",
    deps = [":japanese_pronunciation_list_data_fbs"],
)

cc_library(
    name = "japanese_pronunciation_list_data_cc_fbs_transitive_deps",
    tags = ["keep_dep"],
    deps = [
        ":japanese_pronunciation_list_data_cc_fbs",
        "@subako_nlp//subako_nlp/hamlex/decoders:shrunk_array_cc_fbs",
    ],
)

flatbuffers_library(
    name = "japanese_lexicon_data_fbs",
    srcs = ["japanese_lexicon_data.fbs"],
    deps = [
        ":japanese_pronunciation_list_data_fbs",
        "@subako_nlp//subako_nlp/hamlex:entry_list_trie_fbs",
    ],
)

cc_lite_flatbuffers_library(
    name = "japanese_lexicon_data_cc_fbs",
    deps = [":japanese_lexicon_data_fbs"],
)

cc_library(
    name = "japanese_lexicon_data_cc_fbs_transitive_deps",
    tags = ["keep_dep"],
    deps = [
        ":japanese_lexicon_data_cc_fbs",
        ":japanese_pronunciation_list_data_cc_fbs_transitive_deps",
        "@subako_nlp//subako_nlp/hamlex:entry_list_trie_cc_fbs",
    ],
)

cc_library(
    name = "japanese_dictionary_tag",
    srcs = ["japanese_dictionary_tag.cc"],
    hdrs = ["japanese_dictionary_tag.h"],
    deps = [
        "//mecari:corpus_cc_proto",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings",
    ],
)

cc_test(
    name = "japanese_dictionary_tag_test",
    srcs = ["japanese_dictionary_tag_test.cc"],
    deps = [
        ":japanese_dictionary_tag",
        "//mecari/testing:mecari_test_main",
    ],
)

cc_library(
    name = "japanese_pronunciation_codebook",
    srcs = ["japanese_pronunciation_codebook.cc"],
    hdrs = ["japanese_pronunciation_codebook.h"],
    deps = [
        "//mecari:special_prons",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:status_builder",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings",
    ],
)

cc_library(
    name = "japanese_lexicon_data",
    srcs = ["japanese_lexicon_data.cc"],
    hdrs = ["japanese_lexicon_data.h"],
    deps = [
        ":japanese_dictionary_tag",
        ":japanese_lexicon_data_cc_fbs",
        ":japanese_pronunciation_list_data",
        "//mecari:flatbuffer_validation",
        "//mecari/lexicon/field_decoders:japanese_mecab_context_info_decoder",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:status_macros",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings",
        "@abseil-cpp//absl/types:span",
        "@flatbuffers//:runtime_cc",
        "@gloop//gloop/util/coding/elias_fano:coding",
        "@gloop//gloop/util/coding/elias_fano:options",
        "@subako_nlp//subako_nlp/hamlex:entry_list_trie",
        "@subako_nlp//subako_nlp/hamlex:entry_list_trie_cc_fbs",
        "@subako_nlp//subako_nlp/hamlex:field_decoder",
        "@subako_nlp//subako_nlp/hamlex:field_id",
        "@subako_nlp//subako_nlp/hamlex:trie",
        "@subako_nlp//subako_nlp/hamlex/decoders:varint32_decoder",
        "@subako_nlp//subako_nlp/int_encoding:elias_fano_validation",
        "@subako_nlp//subako_nlp/int_encoding:int_decode",
    ],
)

cc_library(
    name = "japanese_pronunciation_list_data",
    srcs = ["japanese_pronunciation_list_data.cc"],
    hdrs = ["japanese_pronunciation_list_data.h"],
    deps = [
        ":japanese_pronunciation_codebook",
        ":japanese_pronunciation_list_data_cc_fbs",
        ":japanese_pronunciation_list_data_cc_fbs_transitive_deps",
        "@abseil-cpp//absl/algorithm:container",
        "@abseil-cpp//absl/container:inlined_vector",
        "@abseil-cpp//absl/log",
        "@abseil-cpp//absl/log:check",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:status_macros",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings",
        "@gloop//gloop/util/status:ret_check",
        "@subako_nlp//subako_nlp/hamlex:trie",
        "@subako_nlp//subako_nlp/hamlex/decoders:shrunk_array_element_decoder",
    ],
)

cc_library(
    name = "japanese_lexicon",
    srcs = ["japanese_lexicon.cc"],
    hdrs = ["japanese_lexicon.h"],
    deps = [
        ":japanese_dictionary_tag",
        ":japanese_lexicon_data",
        ":japanese_lexicon_data_cc_fbs",
        ":japanese_pronunciation_list_data",
        "//mecari/mecab_mozc:mecab_context_info",
        "@abseil-cpp//absl/log",
        "@abseil-cpp//absl/log:check",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:status_macros",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings",
        "@flatbuffers//:runtime_cc",
        "@subako_nlp//subako_nlp/hamlex:entry_list_decoder",
        "@subako_nlp//subako_nlp/hamlex:entry_list_trie",
        "@subako_nlp//subako_nlp/hamlex:trie",
    ],
)

cc_test(
    name = "japanese_pronunciation_codebook_test",
    srcs = ["japanese_pronunciation_codebook_test.cc"],
    deps = [
        ":japanese_pronunciation_codebook",
        "//mecari/testing:mecari_test_main",
        "@abseil-cpp//absl/strings",
        "@abseil-cpp//absl/strings:str_format",
        "@subako_nlp//subako_nlp/unicode:utf8_decode",
    ],
)

cc_library(
    name = "japanese_lexicon_export",
    srcs = ["japanese_lexicon_export.cc"],
    hdrs = ["japanese_lexicon_export.h"],
    deps = [
        ":japanese_dictionary_tag",
        ":japanese_lexicon",
        ":japanese_pronunciation_list_data",
        "//mecari:corpus_cc_proto",
    ],
)

cc_test(
    name = "japanese_lexicon_export_test",
    srcs = ["japanese_lexicon_export_test.cc"],
    deps = [
        ":japanese_lexicon",
        ":japanese_lexicon_data_cc_fbs",
        ":japanese_lexicon_export",
        "//mecari:corpus_cc_proto",
        "//mecari/lexicon/builder:japanese_dictionary_builder",
        "//mecari/testing:mecari_test_main",
        "//mecari/testing:parse_text_proto",
        "@flatbuffers//:runtime_cc",
    ],
)

cc_test(
    name = "japanese_lexicon_test",
    srcs = ["japanese_lexicon_test.cc"],
    data = ["//mecari/lexicon/testdata:basic_dictionary.textproto"],
    deps = [
        ":japanese_dictionary_tag",
        ":japanese_lexicon",
        ":japanese_lexicon_data",
        ":japanese_lexicon_data_cc_fbs",
        ":japanese_pronunciation_codebook",
        ":japanese_pronunciation_list_data",
        ":japanese_pronunciation_list_data_cc_fbs",
        "//mecari:corpus_cc_proto",
        "//mecari:filesystem",
        "//mecari/lexicon/builder:japanese_lexicon_builder",
        "//mecari/testing:get_runfiles_dir",
        "//mecari/testing:mecari_test_main",
        "@abseil-cpp//absl/log:check",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:status_matchers",
        "@abseil-cpp//absl/strings",
        "@flatbuffers//:runtime_cc",
        "@gloop//gloop/util/coding/elias_fano:coding",
        "@gloop//gloop/util/coding/elias_fano:options",
        "@subako_nlp//subako_nlp/hamlex:entry_list_trie_cc_fbs",
        "@subako_nlp//subako_nlp/hamlex/builder:list_offsets_builder",
        "@subako_nlp//subako_nlp/hamlex/builder:shrunk_array_builder",
        "@subako_nlp//subako_nlp/hamlex/builder:trie_builder",
        "@subako_nlp//subako_nlp/hamlex/decoders:shrunk_array_cc_fbs",
    ],
)

cc_library(
    name = "dictionary_prune",
    srcs = ["dictionary_prune.cc"],
    hdrs = ["dictionary_prune.h"],
    deps = [
        "//mecari:corpus_cc_proto",
        "//mecari:corpus_to_ltsv",
        "//mecari:japanese_lattice_populator",
        "//mecari:proto_util",
        "//mecari:special_prons",
        "//mecari:text",
        "//mecari:util",
        "@abseil-cpp//absl/algorithm:container",
        "@abseil-cpp//absl/container:btree",
        "@abseil-cpp//absl/container:flat_hash_map",
        "@abseil-cpp//absl/container:flat_hash_set",
        "@abseil-cpp//absl/log",
        "@abseil-cpp//absl/log:check",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:status_macros",
        "@abseil-cpp//absl/strings",
        "@re2",
        "@subako_nlp//subako_nlp/unicode:utf8_decode",
        "@subako_nlp//subako_nlp/unicode:utf8_fold_case",
    ],
)

cc_test(
    name = "dictionary_prune_test",
    srcs = ["dictionary_prune_test.cc"],
    deps = [
        ":dictionary_prune",
        "//mecari:corpus_cc_proto",
        "//mecari:special_prons",
        "//mecari/testing:corpus",
        "//mecari/testing:mecari_test_main",
        "@abseil-cpp//absl/strings",
    ],
)
