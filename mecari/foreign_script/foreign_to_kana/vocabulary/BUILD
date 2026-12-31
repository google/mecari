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
    name = "g2p_vocabulary_fbs",
    srcs = ["g2p_vocabulary.fbs"],
)

cc_lite_flatbuffers_library(
    name = "g2p_vocabulary_cc_fbs_lite",
    deps = [":g2p_vocabulary_fbs"],
)

cc_library(
    name = "g2p_vocabulary",
    srcs = ["g2p_vocabulary.cc"],
    hdrs = ["g2p_vocabulary.h"],
    deps = [
        ":g2p_vocabulary_cc_fbs_lite",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:status_macros",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings:string_view",
        "@abseil-cpp//absl/types:span",
        "@gloop//gloop/util/coding/elias_fano:coding",
        "@gloop//gloop/util/gtl/extend",
        "@gloop//gloop/util/gtl/extend:debug_printing",
        "@gloop//gloop/util/gtl/extend:equality",
        "@subako_nlp//subako_nlp/hamlex:list_offsets",
        "@subako_nlp//subako_nlp/hamlex:trie",
        "@subako_nlp//subako_nlp/int_encoding:int_decode",
    ],
)

cc_test(
    name = "g2p_vocabulary_test",
    srcs = ["g2p_vocabulary_test.cc"],
    deps = [
        ":g2p_vocabulary",
        ":g2p_vocabulary_cc_fbs_lite",
        "//mecari/foreign_script/foreign_to_kana/tools:g2p_vocabulary_builder",
        "//mecari/testing:mecari_test_main",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:status_matchers",
        "@abseil-cpp//absl/strings",
        "@flatbuffers//:runtime_cc",
        "@subako_nlp//subako_nlp/hamlex/builder:list_offsets_builder",
        "@subako_nlp//subako_nlp/hamlex/builder:trie_builder",
    ],
)
