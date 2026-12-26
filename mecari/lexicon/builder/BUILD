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

# Hamlex Japanese TTS Lexicon compiler

load("@protobuf//bazel:cc_proto_library.bzl", "cc_proto_library")
load("@protobuf//bazel:proto_library.bzl", "proto_library")
load("@rules_cc//cc:cc_library.bzl", "cc_library")
load("@rules_cc//cc:cc_test.bzl", "cc_test")

package(
    default_applicable_licenses = ["//mecari:license"],
    default_visibility = ["//visibility:public"],
)

cc_library(
    name = "japanese_lexicon_builder",
    srcs = ["japanese_lexicon_builder.cc"],
    hdrs = ["japanese_lexicon_builder.h"],
    deps = [
        ":compile_japanese_lexicon_stats_cc_proto",
        ":japanese_lexicon_normalizer",
        ":japanese_pronunciation_list_data_builder",
        "//mecari:corpus_cc_proto",
        "//mecari/lexicon:japanese_dictionary_tag",
        "//mecari/lexicon:japanese_lexicon",
        "//mecari/lexicon:japanese_lexicon_data",
        "//mecari/lexicon:japanese_lexicon_data_cc_fbs",
        "//mecari/lexicon:japanese_lexicon_data_cc_fbs_transitive_deps",
        "//mecari/lexicon:japanese_pronunciation_list_data_cc_fbs",
        "//mecari/lexicon/builder/field_encoders:japanese_mecab_context_info_encoder",
        "//mecari/mecab_mozc:mecab_context_info",
        "@abseil-cpp//absl/algorithm:container",
        "@abseil-cpp//absl/container:btree",
        "@abseil-cpp//absl/container:flat_hash_map",
        "@abseil-cpp//absl/functional:function_ref",
        "@abseil-cpp//absl/status:status_macros",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings",
        "@abseil-cpp//absl/strings:str_format",
        "@abseil-cpp//absl/types:span",
        "@flatbuffers//:runtime_cc",
        "@gloop//gloop/util/gtl:comparator",
        "@marisa-trie//:marisa-trie",
        "@subako_nlp//subako_nlp/hamlex:entry_list_trie_cc_fbs",
        "@subako_nlp//subako_nlp/hamlex/builder:entry_list_trie_builder",
        "@subako_nlp//subako_nlp/hamlex/builder:field_encoder",
        "@subako_nlp//subako_nlp/hamlex/builder:trie_builder",
        "@subako_nlp//subako_nlp/hamlex/builder/encoders:varint32_encoder",
    ],
)

cc_library(
    name = "japanese_pronunciation_list_data_builder",
    srcs = ["japanese_pronunciation_list_data_builder.cc"],
    hdrs = ["japanese_pronunciation_list_data_builder.h"],
    deps = [
        "//mecari:corpus_cc_proto",
        "//mecari/lexicon:japanese_pronunciation_codebook",
        "//mecari/lexicon:japanese_pronunciation_list_data_cc_fbs",
        "//mecari/lexicon:japanese_pronunciation_list_data_cc_fbs_transitive_deps",
        "@abseil-cpp//absl/container:inlined_vector",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:status_macros",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings",
        "@abseil-cpp//absl/strings:string_view",
        "@abseil-cpp//absl/types:span",
        "@flatbuffers//:runtime_cc",
        "@gloop//gloop/util/gtl:unique_array",
        "@gloop//gloop/util/status:ret_check",
        "@marisa-trie//:marisa-trie",
        "@protobuf//:protobuf_lite",
        "@subako_nlp//subako_nlp/hamlex:trie",
        "@subako_nlp//subako_nlp/hamlex/builder:shrunk_array_builder",
        "@subako_nlp//subako_nlp/hamlex/builder:trie_builder",
        "@subako_nlp//subako_nlp/textproto:textproto_print",
    ],
)

cc_test(
    name = "japanese_pronunciation_list_data_builder_test",
    srcs = ["japanese_pronunciation_list_data_builder_test.cc"],
    deps = [
        ":japanese_pronunciation_list_data_builder",
        "//mecari:corpus_cc_proto",
        "//mecari/lexicon:japanese_pronunciation_list_data",
        "//mecari/lexicon:japanese_pronunciation_list_data_cc_fbs",
        "//mecari/testing:mecari_test_main",
        "@flatbuffers//:runtime_cc",
        "@subako_nlp//subako_nlp/hamlex/builder:trie_builder",
    ],
)

cc_library(
    name = "japanese_lexicon_normalizer",
    srcs = ["japanese_lexicon_normalizer.cc"],
    hdrs = ["japanese_lexicon_normalizer.h"],
    deps = [
        "//mecari:corpus_cc_proto",
        "//mecari:proto_util",
        "//mecari/lexicon:japanese_dictionary_tag",
        "@abseil-cpp//absl/algorithm:container",
        "@abseil-cpp//absl/container:btree",
        "@abseil-cpp//absl/functional:function_ref",
        "@abseil-cpp//absl/log",
        "@abseil-cpp//absl/log:check",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings",
        "@protobuf//:protobuf_lite",
    ],
)

proto_library(
    name = "compile_japanese_lexicon_stats_proto",
    srcs = ["compile_japanese_lexicon_stats.proto"],
    option_deps = ["@protobuf//:cpp_features_proto"],
    deps = ["//mecari:corpus_proto"],
)

cc_proto_library(
    name = "compile_japanese_lexicon_stats_cc_proto",
    deps = [":compile_japanese_lexicon_stats_proto"],
)

cc_test(
    name = "japanese_lexicon_normalizer_test",
    srcs = ["japanese_lexicon_normalizer_test.cc"],
    deps = [
        ":japanese_lexicon_normalizer",
        "//mecari:corpus_cc_proto",
        "//mecari/testing:mecari_test_main",
        "//mecari/testing:parse_text_proto",
    ],
)

cc_library(
    name = "japanese_dictionary_builder",
    srcs = ["japanese_dictionary_builder.cc"],
    hdrs = ["japanese_dictionary_builder.h"],
    deps = [
        ":compile_japanese_lexicon_stats_cc_proto",
        ":japanese_lexicon_builder",
        ":japanese_lexicon_normalizer",
        "//mecari:corpus_cc_proto",
        "//mecari/lexicon:japanese_lexicon_data_cc_fbs",
        "@abseil-cpp//absl/algorithm:container",
        "@abseil-cpp//absl/functional:function_ref",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:status_macros",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings",
        "@flatbuffers",
        "@gloop//gloop/util/status:ret_check",
        "@subako_nlp//subako_nlp/textproto:textproto_print",
        "@subako_nlp//subako_nlp/unicode:utf8_decode",
    ],
)

cc_test(
    name = "japanese_dictionary_builder_test",
    srcs = ["japanese_dictionary_builder_test.cc"],
    deps = [
        ":japanese_dictionary_builder",
        "//mecari:corpus_cc_proto",
        "//mecari/lexicon:japanese_dictionary_tag",
        "//mecari/lexicon:japanese_lexicon",
        "//mecari/lexicon:japanese_lexicon_data_cc_fbs",
        "//mecari/testing:mecari_test_main",
        "@flatbuffers",
    ],
)

cc_library(
    name = "japanese_dictionary_prune",
    srcs = ["japanese_dictionary_prune.cc"],
    hdrs = ["japanese_dictionary_prune.h"],
    deps = [
        ":japanese_dictionary_extract_lseq",
        "//mecari:corpus_cc_proto",
        "//mecari:japanese_util",
        "//mecari:proto_util",
        "//mecari/lexicon:dictionary_prune",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:status_macros",
    ],
)

cc_test(
    name = "japanese_dictionary_prune_test",
    srcs = ["japanese_dictionary_prune_test.cc"],
    deps = [
        ":japanese_dictionary_prune",
        "//mecari:corpus_cc_proto",
        "//mecari/testing:corpus",
        "//mecari/testing:mecari_test_main",
        "//mecari/testing:parse_text_proto",
        "@abseil-cpp//absl/strings",
    ],
)

cc_library(
    name = "japanese_dictionary_extract_lseq",
    srcs = ["japanese_dictionary_extract_lseq.cc"],
    hdrs = ["japanese_dictionary_extract_lseq.h"],
    deps = [
        ":japanese_lexicon_normalizer",
        "//mecari:corpus_cc_proto",
        "//mecari:corpus_to_ltsv",
        "//mecari:japanese_lattice_populator",
        "//mecari:japanese_moras",
        "//mecari:japanese_pron_and_lex_accent",
        "//mecari:proto_util",
        "//mecari:text",
        "//mecari/semiotic:japanese_ascii_verbalization",
        "@abseil-cpp//absl/algorithm:container",
        "@abseil-cpp//absl/container:flat_hash_map",
        "@abseil-cpp//absl/container:flat_hash_set",
        "@abseil-cpp//absl/log",
        "@abseil-cpp//absl/log:check",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:status_builder",
        "@abseil-cpp//absl/status:status_macros",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings",
        "@abseil-cpp//absl/strings:string_view",
        "@gloop//gloop/strings:numbers",
        "@gloop//gloop/util/gtl:comparator",
    ],
)

cc_test(
    name = "japanese_dictionary_extract_lseq_test",
    srcs = ["japanese_dictionary_extract_lseq_test.cc"],
    deps = [
        ":japanese_dictionary_extract_lseq",
        "//mecari:corpus_cc_proto",
        "//mecari/testing:corpus",
        "//mecari/testing:mecari_test_main",
        "@abseil-cpp//absl/status:status_matchers",
    ],
)
