#!/bin/bash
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

set -euo pipefail

stage_model() {
  local src="$1" dst="$2" symlink_models="$3"
  [[ -f "${src}" ]] || return 0
  [[ "${src}" == "${dst}" ]] && return 0
  [[ ! -L "${dst}" && "${src}" -ef "${dst}" ]] && return 0
  if [[ "${src}" == *.xz && "${dst}" != *.xz ]]; then
    local tmp="${dst}.tmp.$$"
    if xz -dc "${src}" > "${tmp}" && chmod 0644 "${tmp}" && mv -f "${tmp}" "${dst}"; then
      return 0
    fi
    rm -f "${tmp}"
    return 1
  elif (( symlink_models )); then
    rm -f "${dst}"
    ln -s "${src}" "${dst}"
  else
    rm -f "${dst}"
    cp -L "${src}" "${dst}" && chmod 0644 "${dst}"
  fi
}

usage() {
  echo "Usage: $0 <output-dir> [--models_dir <dir>] [--symlink-models]" \
    "[-- <build_args...>]" >&2
}

main() {
  local out_dir="" models_dir="${MODELS_DIR:-}" symlink_models=0 build_args=()

  while [[ $# -gt 0 ]]; do
    case "$1" in
      --models_dir | --models-dir)
        models_dir="${2:?$1 requires a path}"; shift 2 ;;
      --models_dir=* | --models-dir=*) models_dir="${1#*=}"; shift ;;
      --symlink-models | --symlink_models) symlink_models=1; shift ;;
      -h | --help) usage; exit 0 ;;
      --) shift; build_args+=("$@"); break ;;
      -*) echo "Error: Unknown option: $1" >&2; usage; exit 1 ;;
      *)
        [[ -z "${out_dir}" ]] || { echo "Error: Extra argument: $1" >&2; exit 1; }
        out_dir="$1"; shift ;;
    esac
  done

  [[ -n "${out_dir}" ]] || { usage; exit 1; }
  mkdir -p "${out_dir}"
  out_dir="$(cd "${out_dir}" && pwd -P)"
  [[ -z "${models_dir}" ]] || models_dir="$(cd "${models_dir}" && pwd -P)"

  local script_dir repo_root bin_demo_dir
  script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
  repo_root="$(cd "${script_dir}/../.." && pwd)"
  (cd "${repo_root}" && "${BAZEL_BIN:-bazel}" build "${build_args[@]}" \
    --config=opt //mecari/web_demo:mecari_wasm \
    //mecari/web_demo:index_js //mecari/web_demo:sw_js)
  bin_demo_dir="${repo_root}/bazel-bin/mecari/web_demo"

  : > "${out_dir}/.nojekyll"
  cp -f "${bin_demo_dir}/sw_js.js" "${out_dir}/sw.js"
  cp -f "${script_dir}/index.html" "${script_dir}/index.css" \
    "${script_dir}/manifest.webmanifest" "${script_dir}/icon.svg" \
    "${script_dir}/icon-192.png" "${script_dir}/icon-512.png" \
    "${script_dir}/icon-maskable-512.png" "${script_dir}/apple-touch-icon.png" \
    "${bin_demo_dir}/index_js.js" \
    "${bin_demo_dir}/mecari_wasm/mecari_wasm_wrapper.js" \
    "${bin_demo_dir}/mecari_wasm/mecari_wasm_wrapper.wasm" "${out_dir}/"
  chmod 0644 "${out_dir}/.nojekyll" "${out_dir}/index.html" \
    "${out_dir}/index.css" "${out_dir}/manifest.webmanifest" \
    "${out_dir}/icon.svg" "${out_dir}/icon-192.png" "${out_dir}/icon-512.png" \
    "${out_dir}/icon-maskable-512.png" "${out_dir}/apple-touch-icon.png" \
    "${out_dir}/index_js.js" "${out_dir}/sw.js" \
    "${out_dir}/mecari_wasm_wrapper.js" "${out_dir}/mecari_wasm_wrapper.wasm"

  if [[ -n "${models_dir}" ]]; then
    [[ ! -L "${out_dir}/models" ]] || rm -f "${out_dir}/models"
    mkdir -p "${out_dir}/models"
    local staged=0 base
    for base in \
      mecari_readings.bin \
      mecari_readings_pitch.bin \
      mecari_prons.bin \
      mecari_prons_pitch.bin \
      mecari_tenji.bin \
      mecari_pron_aligner.bin; do
      if [[ -f "${models_dir}/${base}" ]]; then
        stage_model "${models_dir}/${base}" "${out_dir}/models/${base}" "${symlink_models}"
        staged=$((staged + 1))
      elif [[ -f "${models_dir}/${base}.xz" ]]; then
        stage_model "${models_dir}/${base}.xz" "${out_dir}/models/${base}" "${symlink_models}"
        staged=$((staged + 1))
      fi
    done
    (( staged > 0 )) || echo "Warning: No Mecari model .bin/.bin.xz files found in ${models_dir}" >&2
    if [[ -f "${models_dir}/version.json" ]]; then
      stage_model "${models_dir}/version.json" "${out_dir}/models/version.json" "${symlink_models}"
    else
      rm -f "${out_dir}/models/version.json"
    fi
    return 0
  fi

}

main "$@"
