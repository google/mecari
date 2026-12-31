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

load("@protobuf//bazel:cc_proto_library.bzl", "cc_proto_library")
load("@protobuf//bazel:proto_library.bzl", "proto_library")
load("@rules_cc//cc:cc_library.bzl", "cc_library")
load("@rules_cc//cc:cc_test.bzl", "cc_test")
load("@subako_nlp//subako_nlp/bazel:flatbuffers.bzl", "cc_lite_flatbuffers_library", "flatbuffers_library")

package(
    default_applicable_licenses = ["//mecari:license"],
    default_visibility = ["//visibility:public"],
)

cc_library(
    name = "japanese_accent_label",
    hdrs = ["japanese_accent_label.h"],
    deps = ["@abseil-cpp//absl/strings"],
)

cc_library(
    name = "japanese_accent_state",
    srcs = ["japanese_accent_state.cc"],
    hdrs = ["japanese_accent_state.h"],
    deps = [
        ":japanese_accent_label",
        "@abseil-cpp//absl/log:check",
        "@abseil-cpp//absl/strings",
    ],
)

cc_test(
    name = "japanese_accent_state_test",
    size = "small",
    srcs = ["japanese_accent_state_test.cc"],
    deps = [
        ":japanese_accent_label",
        ":japanese_accent_state",
        "//mecari/testing:mecari_test_main",
    ],
)

cc_library(
    name = "accent_label",
    srcs = ["accent_label.cc"],
    hdrs = ["accent_label.h"],
    deps = [
        ":japanese_accent_label",
        "@abseil-cpp//absl/base:no_destructor",
        "@abseil-cpp//absl/log:check",
        "@abseil-cpp//absl/types:span",
        "@subako_nlp//subako_nlp/mallocator",
        "@subako_nlp//subako_nlp/structured_perceptron:feature",
        "@subako_nlp//subako_nlp/structured_perceptron:feature_indexer",
    ],
)

cc_test(
    name = "accent_label_test",
    srcs = ["accent_label_test.cc"],
    deps = [
        ":accent_label",
        ":japanese_accent_label",
        "//mecari/testing:mecari_test_main",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:status_macros",
        "@abseil-cpp//absl/types:span",
        "@subako_nlp//subako_nlp/mallocator",
        "@subako_nlp//subako_nlp/structured_perceptron:feature",
        "@subako_nlp//subako_nlp/structured_perceptron:feature_indexer_cc_fbs",
        "@subako_nlp//subako_nlp/structured_perceptron:mutable_feature_indexer",
    ],
)

cc_library(
    name = "japanese_allowed_accent_labels",
    srcs = ["japanese_allowed_accent_labels.cc"],
    hdrs = ["japanese_allowed_accent_labels.h"],
    deps = [
        ":japanese_accent_state",
        "//mecari:japanese_util",
        "//mecari:special_prons",
        "@abseil-cpp//absl/strings",
    ],
)

proto_library(
    name = "japanese_accent_feature_extractor_config_proto",
    srcs = ["japanese_accent_feature_extractor_config.proto"],
)

cc_proto_library(
    name = "japanese_accent_feature_extractor_config_cc_proto",
    deps = [":japanese_accent_feature_extractor_config_proto"],
)

flatbuffers_library(
    name = "japanese_accent_feature_extractor_config_fbs",
    srcs = ["japanese_accent_feature_extractor_config.fbs"],
)

cc_lite_flatbuffers_library(
    name = "japanese_accent_feature_extractor_config_cc_fbs",
    deps = [":japanese_accent_feature_extractor_config_fbs"],
)

flatbuffers_library(
    name = "japanese_accent_feature_extractor_fbs",
    srcs = ["japanese_accent_feature_extractor.fbs"],
    deps = [
        ":japanese_accent_feature_extractor_config_fbs",
        "@subako_nlp//subako_nlp/structured_perceptron:feature_indexer_fbs",
    ],
)

cc_lite_flatbuffers_library(
    name = "japanese_accent_feature_extractor_cc_fbs",
    deps = [":japanese_accent_feature_extractor_fbs"],
)

cc_library(
    name = "japanese_accent_feature_extractor_data_manip",
    srcs = ["japanese_accent_feature_extractor_data_manip.cc"],
    hdrs = ["japanese_accent_feature_extractor_data_manip.h"],
    deps = [
        ":japanese_accent_feature_extractor_config_cc_fbs",
        ":japanese_accent_feature_extractor_config_cc_proto",
        "@abseil-cpp//absl/log:check",
        "@flatbuffers",
    ],
)

cc_library(
    name = "japanese_accent_feature_extractor",
    srcs = ["japanese_accent_feature_extractor.cc"],
    hdrs = ["japanese_accent_feature_extractor.h"],
    deps = [
        ":accent_label",
        ":japanese_accent_feature_extractor_cc_fbs",
        ":japanese_accent_feature_extractor_config_cc_fbs",
        ":japanese_accent_label",
        ":japanese_accent_state",
        ":japanese_allowed_accent_labels",
        "//mecari:base_japanese_node",
        "//mecari:japanese_lattice_mecari",
        "//mecari:japanese_moras",
        "//mecari:japanese_node_mecari",
        "//mecari:japanese_util",
        "//mecari:special_prons",
        "//mecari:subnodes_iterator",
        "//mecari/counter_suffix:suffix_word_verbalizer",
        "@abseil-cpp//absl/algorithm:container",
        "@abseil-cpp//absl/container:inlined_vector",
        "@abseil-cpp//absl/log",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:status_macros",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings",
        "@abseil-cpp//absl/types:span",
        "@gloop//gloop/util/gtl:iterator_range",
        "@re2",
        "@subako_nlp//subako_nlp/structured_perceptron:feature",
        "@subako_nlp//subako_nlp/structured_perceptron:feature_indexer",
    ],
)

cc_test(
    name = "japanese_accent_feature_extractor_test",
    srcs = ["japanese_accent_feature_extractor_test.cc"],
    deps = [
        ":japanese_accent_feature_extractor",
        ":japanese_accent_feature_extractor_cc_fbs",
        ":japanese_accent_feature_extractor_config_cc_fbs",
        ":japanese_accent_state",
        "//mecari:japanese_moras",
        "//mecari:japanese_node_mecari",
        "//mecari:subnodes_iterator",
        "//mecari/testing:mecari_test_main",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:status_matchers",
        "@abseil-cpp//absl/strings:string_view",
        "@abseil-cpp//absl/types:span",
        "@flatbuffers",
        "@subako_nlp//subako_nlp/structured_perceptron:feature_indexer_build",
        "@subako_nlp//subako_nlp/structured_perceptron:feature_indexer_cc_fbs",
        "@subako_nlp//subako_nlp/structured_perceptron:mutable_feature_indexer",
    ],
)

cc_library(
    name = "japanese_linear_accent_diagnostics",
    srcs = ["japanese_linear_accent_diagnostics.cc"],
    hdrs = ["japanese_linear_accent_diagnostics.h"],
    deps = [
        "@abseil-cpp//absl/algorithm:container",
        "@abseil-cpp//absl/strings",
        "@abseil-cpp//absl/strings:str_format",
        "@subako_nlp//subako_nlp/structured_perceptron:feature",
    ],
)

cc_test(
    name = "japanese_linear_accent_diagnostics_test",
    srcs = ["japanese_linear_accent_diagnostics_test.cc"],
    deps = [
        ":japanese_linear_accent_diagnostics",
        "//mecari/testing:mecari_test_main",
        "@subako_nlp//subako_nlp/structured_perceptron:feature",
    ],
)

cc_library(
    name = "japanese_analyzer_with_linear_accent_scorer",
    hdrs = ["japanese_analyzer_with_linear_accent_scorer.h"],
    deps = [
        ":accent_label",
        ":japanese_accent_feature_extractor",
        ":japanese_accent_feature_extractor_config_cc_fbs",
        ":japanese_accent_label",
        ":japanese_accent_state",
        "//mecari:analyzer_diagnostics",
        "//mecari:base_japanese_analyzer",
        "//mecari:japanese_lattice_populator_resources",
        "//mecari:japanese_moras",
        "//mecari:subnodes_iterator",
        "@abseil-cpp//absl/container:inlined_vector",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:status_macros",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/types:span",
        "@gloop//gloop/util/gtl:unique_array",
        "@gloop//gloop/util/status:ret_check",
        "@subako_nlp//subako_nlp/structured_perceptron:feature",
        "@subako_nlp//subako_nlp/structured_perceptron:feature_indexer",
    ],
)

cc_library(
    name = "accent_trellis_viz",
    srcs = ["accent_trellis_viz.cc"],
    hdrs = ["accent_trellis_viz.h"],
    deps = [
        ":accent_label",
        ":japanese_accent_feature_extractor",
        ":japanese_accent_feature_extractor_config_cc_fbs",
        ":japanese_accent_label",
        ":japanese_accent_state",
        ":japanese_analyzer_with_linear_accent_scorer",
        ":japanese_linear_accent_diagnostics",
        "//mecari:base_japanese_node",
        "//mecari:japanese_moras",
        "//mecari:japanese_node_debug",
        "//mecari:japanese_node_mecari",
        "@abseil-cpp//absl/base:core_headers",
        "@abseil-cpp//absl/status:status_macros",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings",
        "@abseil-cpp//absl/strings:str_format",
        "@abseil-cpp//absl/types:span",
        "@subako_nlp//subako_nlp/structured_perceptron:feature",
        "@subako_nlp//subako_nlp/structured_perceptron:feature_indexer",
        "@subako_nlp//subako_nlp/text_lattice",
        "@subako_nlp//subako_nlp/text_lattice:lattice_viz",
        "@subako_nlp//subako_nlp/text_lattice:text_lattice_node",
        "@subako_nlp//subako_nlp/unicode:utf8_decode",
    ],
)

cc_test(
    name = "accent_trellis_viz_test",
    srcs = ["accent_trellis_viz_test.cc"],
    deps = [
        ":accent_label",
        ":accent_trellis_viz",
        ":japanese_accent_feature_extractor",
        ":japanese_accent_feature_extractor_config_cc_fbs",
        "//mecari:japanese_lattice_mecari",
        "//mecari:japanese_node_mecari",
        "//mecari/testing:mecari_test_main",
        "@abseil-cpp//absl/status:status_matchers",
        "@abseil-cpp//absl/strings:string_view",
        "@abseil-cpp//absl/types:span",
        "@flatbuffers",
        "@subako_nlp//subako_nlp/structured_perceptron:feature",
        "@subako_nlp//subako_nlp/structured_perceptron:feature_indexer_cc_fbs",
        "@subako_nlp//subako_nlp/structured_perceptron:mutable_feature_indexer",
    ],
)

cc_test(
    name = "japanese_analyzer_with_linear_accent_scorer_test",
    srcs = ["japanese_analyzer_with_linear_accent_scorer_test.cc"],
    deps = [
        ":accent_label",
        ":japanese_accent_feature_extractor",
        ":japanese_accent_feature_extractor_config_cc_fbs",
        ":japanese_accent_label",
        ":japanese_analyzer_with_linear_accent_scorer",
        "//mecari:base_japanese_analyzer",
        "//mecari:japanese_lattice_mecari",
        "//mecari:japanese_lattice_populator_resources",
        "//mecari:japanese_node_mecari",
        "//mecari/testing:mecari_test_main",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/strings",
        "@abseil-cpp//absl/strings:string_view",
        "@abseil-cpp//absl/types:span",
        "@flatbuffers",
        "@subako_nlp//subako_nlp/structured_perceptron:feature",
        "@subako_nlp//subako_nlp/structured_perceptron:feature_indexer",
        "@subako_nlp//subako_nlp/structured_perceptron:feature_indexer_cc_fbs",
        "@subako_nlp//subako_nlp/structured_perceptron:mutable_feature_indexer",
    ],
)

cc_library(
    name = "japanese_corpus_pitch_accent",
    srcs = ["japanese_corpus_pitch_accent.cc"],
    hdrs = ["japanese_corpus_pitch_accent.h"],
    deps = [
        "//mecari:corpus_cc_proto",
        "//mecari:special_prons",
        "@abseil-cpp//absl/strings",
        "@protobuf//:protobuf_lite",
    ],
)

cc_test(
    name = "japanese_corpus_pitch_accent_test",
    srcs = ["japanese_corpus_pitch_accent_test.cc"],
    deps = [
        ":japanese_corpus_pitch_accent",
        "//mecari:corpus_cc_proto",
        "//mecari:special_prons",
        "//mecari/testing:mecari_test_main",
        "@abseil-cpp//absl/strings",
    ],
)

cc_library(
    name = "japanese_pitch_accent_annotation_parser",
    srcs = ["japanese_pitch_accent_annotation_parser.cc"],
    hdrs = ["japanese_pitch_accent_annotation_parser.h"],
    deps = [
        "//mecari:corpus_cc_proto",
        "//mecari:corpus_to_ltsv",
        "//mecari:japanese_moras",
        "//mecari:japanese_pron_and_lex_accent",
        "@abseil-cpp//absl/algorithm:container",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:status_builder",
        "@abseil-cpp//absl/status:status_macros",
        "@abseil-cpp//absl/strings",
        "@abseil-cpp//absl/types:source_location",
        "@abseil-cpp//absl/types:span",
        "@protobuf//:protobuf_lite",
    ],
)

cc_test(
    name = "japanese_pitch_accent_annotation_parser_test",
    srcs = ["japanese_pitch_accent_annotation_parser_test.cc"],
    deps = [
        ":japanese_corpus_pitch_accent",
        ":japanese_pitch_accent_annotation_parser",
        "//mecari:corpus_cc_proto",
        "//mecari:japanese_pron_and_lex_accent",
        "//mecari/testing:mecari_test_main",
        "//mecari/testing:parse_text_proto",
        "@protobuf//:protobuf_lite",
    ],
)
