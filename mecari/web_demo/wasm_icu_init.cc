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

#include "mecari/web_demo/wasm_icu_init.h"

#include "absl/status/status.h"

#if defined(MECARI_EMBED_WASM_ICU_DATA) || defined(__EMSCRIPTEN__)
#include "unicode/putil.h"
#endif

#ifdef MECARI_EMBED_WASM_ICU_DATA
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "absl/strings/string_view.h"
#include "mecari/web_demo/mecari_icu_wasm_data.h"
#include "mecari/xz_decompress.h"
#include "unicode/udata.h"
#include "unicode/utypes.h"
#endif

namespace mecari::web_demo {
namespace {

struct IcuInitState {
  absl::Status status;
#ifdef MECARI_EMBED_WASM_ICU_DATA
  std::vector<std::uint8_t> aligned_storage;
  std::size_t aligned_offset = 0;
#endif
};

IcuInitState InitIcuDataOnce() {
  IcuInitState state;
#if defined(MECARI_EMBED_WASM_ICU_DATA) || defined(__EMSCRIPTEN__)
  // Prevent BCR @icu's u_getDataDirectory() fallback from invoking
  // bazel::tools::cpp::runfiles::Runfiles::Create() when no runfiles
  // environment variables are present.
  u_setDataDirectory("");
#endif
#ifdef MECARI_EMBED_WASM_ICU_DATA
  UErrorCode icu_error = U_ZERO_ERROR;
  udata_setFileAccess(UDATA_NO_FILES, &icu_error);
  if (U_FAILURE(icu_error)) {
    state.status = absl::InternalError(u_errorName(icu_error));
    return state;
  }

  std::string decoded;
  state.status = mecari::XzDecompress(
      absl::string_view(reinterpret_cast<const char*>(kEmbeddedIcuDataXz),
                        kEmbeddedIcuDataXzLen),
      &decoded);
  if (!state.status.ok()) {
    return state;
  }
  if (decoded.empty()) {
    state.status = absl::InternalError("Embedded ICU data slice is empty.");
    return state;
  }
  // ICU requires common data registered with udata_setCommonData() to remain
  // valid for the lifetime of the process and be 16-byte aligned.
  constexpr std::size_t kIcuDataAlignment = 16;
  state.aligned_storage.resize(decoded.size() + kIcuDataAlignment);
  const std::uintptr_t raw_addr =
      reinterpret_cast<std::uintptr_t>(state.aligned_storage.data());
  const std::size_t rem = raw_addr % kIcuDataAlignment;
  state.aligned_offset = rem == 0 ? 0 : kIcuDataAlignment - rem;
  std::memcpy(state.aligned_storage.data() + state.aligned_offset,
              decoded.data(), decoded.size());
  udata_setCommonData(state.aligned_storage.data() + state.aligned_offset,
                      &icu_error);
  if (U_FAILURE(icu_error)) {
    state.status = absl::InternalError(u_errorName(icu_error));
    return state;
  }
#endif
  state.status = absl::OkStatus();
  return state;
}

}  // namespace

absl::Status EnsureIcuDataInitialized() {
  static const IcuInitState* const state = new IcuInitState(InitIcuDataOnce());
  return state->status;
}

}  // namespace mecari::web_demo
