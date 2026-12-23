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

load("@rules_cc//cc:cc_binary.bzl", "cc_binary")
load("@rules_cc//cc:cc_library.bzl", "cc_library")
load("@rules_cc//cc:cc_test.bzl", "cc_test")
load(":icu_data.bzl", "build_icu_stripped_dat")

package(
    default_applicable_licenses = ["//mecari:license"],
    default_visibility = ["//visibility:public"],
)

cc_library(
    name = "icu_data_builder",
    srcs = ["icu_data_builder.cc"],
    hdrs = ["icu_data_builder.h"],
    deps = [
        "@abseil-cpp//absl/container:flat_hash_set",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings",
        "@abseil-cpp//absl/strings:str_format",
        "@abseil-cpp//absl/strings:string_view",
        "@abseil-cpp//absl/types:span",
        "@xz//:lzma",
    ],
)

cc_binary(
    name = "icu_data_build_main",
    srcs = ["icu_data_build_main.cc"],
    deps = [
        ":icu_data_builder",
        "@abseil-cpp//absl/flags:flag",
        "@abseil-cpp//absl/flags:parse",
        "@abseil-cpp//absl/log:check",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings:string_view",
    ],
)

build_icu_stripped_dat(
    name = "mecari_icu_dat",
    icu_deps = ["@icu//icu4c/source/common:full_icu_dat"],
)

cc_test(
    name = "icu_data_builder_test",
    srcs = ["icu_data_builder_test.cc"],
    deps = [
        ":icu_data_builder",
        "//mecari/testing:mecari_test_main",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:status_matchers",
        "@abseil-cpp//absl/strings:string_view",
        "@xz//:lzma",
    ],
)

cc_binary(
    name = "marisa_build_main",
    srcs = ["marisa_build_main.cc"],
    deps = [
        "@abseil-cpp//absl/flags:flag",
        "@abseil-cpp//absl/flags:parse",
        "@abseil-cpp//absl/log:check",
        "@marisa-trie//:marisa-trie",
    ],
)
