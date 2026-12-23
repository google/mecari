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
    name = "transition_matrix_fbs",
    srcs = ["transition_matrix.fbs"],
)

cc_lite_flatbuffers_library(
    name = "transition_matrix_cc_fbs",
    deps = [":transition_matrix_fbs"],
)

flatbuffers_library(
    name = "japanese_model_mecab_fbs",
    srcs = ["japanese_model_mecab.fbs"],
    deps = [
        ":transition_matrix_fbs",
        "//mecari:japanese_lattice_populator_fbs",
    ],
)

cc_lite_flatbuffers_library(
    name = "japanese_model_mecab_cc_fbs",
    deps = [":japanese_model_mecab_fbs"],
)

cc_library(
    name = "japanese_node_mecab",
    hdrs = ["japanese_node_mecab.h"],
    deps = [
        "//mecari:base_japanese_node",
        "@subako_nlp//subako_nlp/text_lattice:text_lattice_node",
        "@subako_nlp//subako_nlp/text_lattice:viterbi_decoder_node_data",
    ],
)

cc_library(
    name = "japanese_lattice_mecab",
    hdrs = ["japanese_lattice_mecab.h"],
    deps = [
        ":japanese_node_mecab",
        "//mecari:base_japanese_lattice",
    ],
)

cc_library(
    name = "transition_matrix",
    srcs = ["transition_matrix.cc"],
    hdrs = ["transition_matrix.h"],
    deps = [
        ":transition_matrix_cc_fbs",
        "//mecari:corpus_cc_proto",
        "@abseil-cpp//absl/log:check",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/strings",
        "@flatbuffers//:runtime_cc",
        "@gloop//gloop/util/status",
    ],
)

cc_test(
    name = "transition_matrix_test",
    srcs = ["transition_matrix_test.cc"],
    deps = [
        ":japanese_node_mecab",
        ":transition_matrix",
        ":transition_matrix_build_from_mecab",
        ":transition_matrix_cc_fbs",
        "//mecari:filesystem",
        "//mecari/testing:mecari_test_main",
        "@abseil-cpp//absl/strings",
        "@flatbuffers",
    ],
)

cc_library(
    name = "transition_matrix_build_from_mecab",
    srcs = ["transition_matrix_build_from_mecab.cc"],
    hdrs = ["transition_matrix_build_from_mecab.h"],
    deps = [
        ":transition_matrix_cc_fbs",
        "//mecari:filesystem",
        "//mecari:xz_decompress_file",
        "@abseil-cpp//absl/log:check",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:status_builder",
        "@abseil-cpp//absl/status:status_macros",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings",
        "@flatbuffers",
        "@gloop//gloop/util/csv",
        "@gloop//gloop/util/gtl:unique_array",
        "@gloop//gloop/util/status:ret_check",
    ],
)

cc_library(
    name = "japanese_analyzer_mecab_resources",
    hdrs = ["japanese_analyzer_mecab_resources.h"],
    deps = [
        ":japanese_model_mecab_cc_fbs",
        ":transition_matrix",
        "//mecari:japanese_lattice_populator_resources",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:status_macros",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings",
        "@flatbuffers",
    ],
)

cc_library(
    name = "japanese_analyzer_mecab",
    hdrs = ["japanese_analyzer_mecab.h"],
    deps = [
        ":japanese_analyzer_mecab_resources",
        ":japanese_lattice_mecab",
        ":transition_matrix",
        "//mecari:base_japanese_analyzer",
        "//mecari:corpus_cc_proto",
        "//mecari:path_constraint",
        "//mecari/semiotic:japanese_semiotic_type",
        "@subako_nlp//subako_nlp/text_lattice:viterbi_decoder",
    ],
)

cc_library(
    name = "mozc_input_format",
    srcs = ["mozc_input_format.cc"],
    hdrs = ["mozc_input_format.h"],
    deps = [
        "//mecari:corpus_cc_proto",
        "//mecari/pitch_accent:japanese_pitch_accent_annotation_parser",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:status_macros",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings",
        "@gloop//gloop/util/status:ret_check",
        "@re2",
    ],
)

cc_test(
    name = "mozc_input_format_test",
    srcs = ["mozc_input_format_test.cc"],
    deps = [
        ":mozc_input_format",
        "//mecari:corpus_cc_proto",
        "//mecari/testing:mecari_test_main",
        "//mecari/testing:parse_text_proto",
    ],
)

cc_library(
    name = "mecab_context_info",
    srcs = ["mecab_context_info.cc"],
    hdrs = ["mecab_context_info.h"],
)
