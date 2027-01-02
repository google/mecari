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
    name = "pron_aligner_data_fbs",
    srcs = ["pron_aligner_data.fbs"],
)

cc_lite_flatbuffers_library(
    name = "pron_aligner_data_cc_fbs",
    deps = [":pron_aligner_data_fbs"],
)

cc_library(
    name = "mecari_pron_converter",
    hdrs = ["mecari_pron_converter.h"],
    deps = [
        "//mecari:corpus_cc_proto",
        "@abseil-cpp//absl/base:core_headers",
        "@abseil-cpp//absl/base:nullability",
        "@abseil-cpp//absl/status:status_macros",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings:string_view",
    ],
)

cc_library(
    name = "pron_aligner",
    srcs = ["pron_aligner.cc"],
    hdrs = [
        "pron_aligner.h",
    ],
    deps = [
        ":pron_aligner_data",
        "//mecari:japanese_moras",
        "//mecari:japanese_util",
        "@abseil-cpp//absl/strings",
        "@flatbuffers//:runtime_cc",
        "@gloop//gloop/util/status",
        "@subako_nlp//subako_nlp/mallocator:freelist",
        "@subako_nlp//subako_nlp/unicode:utf8_decode",
    ],
)

cc_library(
    name = "pron_converter",
    srcs = ["pron_converter.cc"],
    hdrs = [
        "pron_converter.h",
    ],
    deps = [
        ":pron_aligner",
        ":pron_aligner_data",
        ":pron_exceptions",
        "//mecari:japanese_moras",
        "//mecari:japanese_util",
        "//mecari/foreign_script:romaji_to_hiragana_pron",
        "@abseil-cpp//absl/base:no_destructor",
        "@abseil-cpp//absl/strings",
        "@abseil-cpp//absl/types:span",
        "@re2",
        "@subako_nlp//subako_nlp/unicode:utf8_decode",
    ],
)

cc_library(
    name = "pron_exceptions",
    srcs = ["pron_exceptions.cc"],
    hdrs = ["pron_exceptions.h"],
    deps = [
        ":pron_aligner",
        "//mecari/fuzzy_pron:japanese_fuzzy_pron_match",
        "@abseil-cpp//absl/functional:function_ref",
        "@abseil-cpp//absl/strings",
        "@abseil-cpp//absl/types:span",
        "@marisa-trie//:marisa-trie",
    ],
)

cc_library(
    name = "pron_aligner_data",
    hdrs = ["pron_aligner_data.h"],
    deps = [
        ":pron_aligner_data_cc_fbs",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings",
        "@abseil-cpp//absl/types:span",
        "@flatbuffers//:runtime_cc",
        "@gloop//gloop/util/coding/elias_fano:coding",
        "@gloop//gloop/util/hash:farmhash",
    ],
)

cc_library(
    name = "pron_aligner_data_file_loader",
    srcs = ["pron_aligner_data_file_loader.cc"],
    hdrs = ["pron_aligner_data_file_loader.h"],
    deps = [
        ":pron_aligner_data",
        "//mecari:filesystem",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:status_macros",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings:string_view",
        "@abseil-cpp//absl/types:span",
    ],
)

cc_test(
    name = "pron_aligner_data_file_loader_test",
    srcs = ["pron_aligner_data_file_loader_test.cc"],
    deps = [
        ":pron_aligner_data",
        ":pron_aligner_data_cc_fbs",
        ":pron_aligner_data_file_loader",
        "//mecari:filesystem",
        "//mecari/testing:mecari_test_main",
        "@abseil-cpp//absl/algorithm:container",
        "@abseil-cpp//absl/log:check",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:status_matchers",
        "@abseil-cpp//absl/strings",
        "@flatbuffers",
        "@gloop//gloop/util/coding/elias_fano:coding",
        "@gloop//gloop/util/coding/elias_fano:options",
    ],
)

cc_library(
    name = "convert_to_tenji_reading",
    srcs = ["convert_to_tenji_reading.cc"],
    hdrs = ["convert_to_tenji_reading.h"],
    deps = [
        ":pron_aligner",
        ":pron_aligner_data",
        ":pron_exceptions",
        "//mecari:japanese_util",
        "@abseil-cpp//absl/status:status_macros",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings",
        "@abseil-cpp//absl/strings:string_view",
        "@subako_nlp//subako_nlp/unicode:utf8_decode",
    ],
)

cc_test(
    name = "convert_to_tenji_reading_test",
    srcs = ["convert_to_tenji_reading_test.cc"],
    deps = [
        ":convert_to_tenji_reading",
        ":pron_aligner_data",
        ":pron_aligner_data_cc_fbs",
        "//mecari/testing:mecari_test_main",
        "@abseil-cpp//absl/algorithm:container",
        "@abseil-cpp//absl/log:check",
        "@abseil-cpp//absl/status:status_matchers",
        "@abseil-cpp//absl/strings:string_view",
        "@flatbuffers",
        "@gloop//gloop/util/coding/elias_fano:coding",
        "@gloop//gloop/util/coding/elias_fano:options",
    ],
)
