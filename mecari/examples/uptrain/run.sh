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

readonly DEFAULT_MODEL_NAME="mecari_prons_pitch.bin"
readonly DEFAULT_MODEL_URL="https://github.com/google/mecari/releases/latest/download/${DEFAULT_MODEL_NAME}"
DOWNLOAD_TMP_MODEL=""

cleanup_download() {
  if [[ -n "${DOWNLOAD_TMP_MODEL}" ]]; then
    rm -f "${DOWNLOAD_TMP_MODEL}"
  fi
}

usage() {
  cat >&2 <<EOF
Usage: $0 [--model <path>] [--out_dir <dir>] [--no_quantize] [-- <build_args...>]

Downloads the latest released ${DEFAULT_MODEL_NAME} model (unless --model is
provided or it is already present in --out_dir), uptrains it on the example
software engineering / ML dictionary, pronunciation, and pitch-accent data,
optionally re-quantizes it to fixed8, and prints before/after evaluation
metrics and sample outputs.

Options:
  --model <path>     Path to an existing Mecari model (.bin) to uptrain.
  --out_dir <dir>    Directory for downloaded/output artifacts
                     (default: \${XDG_CACHE_HOME:-\${HOME}/.cache}/mecari_uptrain_example,
                     or a private temporary directory if HOME is unset).
  --no_quantize      Skip post-uptraining fixed8 quantization.
  -h, --help         Show this help message.
EOF
}

run_built_bin() {
  local bin="$1"
  shift
  RUNFILES_DIR="${bin}.runfiles" "${bin}" "$@"
}

print_summary_metrics() {
  local label="$1"
  local metrics_file="$2"
  echo "--- ${label} ---"
  awk -F'\t' '
    $1 == "/segmentation_pron/accuracy" ||
    $1 == "/segmentation_pron/exact_accuracy" ||
    $1 == "/segmentation_pron_accent/accuracy" ||
    $1 == "/segmentation_pron_accent/exact_accuracy" ||
    $1 == "/pron_1gram/accuracy" ||
    $1 == "/pron_1gram/exact_accuracy" {
      printf "  %-42s %.4f\n", $1, $2
    }
  ' "${metrics_file}"
}

main() {
  local model_path=""
  local out_dir="${OUT_DIR:-}"
  local quantize=1
  local build_args=()

  while [[ $# -gt 0 ]]; do
    case "$1" in
      --model) model_path="${2:?--model requires a path}"; shift 2 ;;
      --model=*) model_path="${1#*=}"; shift ;;
      --out_dir | --out-dir) out_dir="${2:?$1 requires a path}"; shift 2 ;;
      --out_dir=* | --out-dir=*) out_dir="${1#*=}"; shift ;;
      --no_quantize | --no-quantize) quantize=0; shift ;;
      -h | --help) usage; exit 0 ;;
      --) shift; build_args+=("$@"); break ;;
      *) echo "Error: Unknown argument: $1" >&2; usage; exit 1 ;;
    esac
  done

  if [[ -z "${out_dir}" ]]; then
    if [[ -n "${HOME:-}" ]]; then
      out_dir="${XDG_CACHE_HOME:-${HOME}/.cache}/mecari_uptrain_example"
      mkdir -p -m 700 "${out_dir}"
    else
      out_dir="$(mktemp -d "${TMPDIR:-/tmp}/mecari_uptrain_example.XXXXXX")"
    fi
  else
    mkdir -p "${out_dir}"
  fi
  out_dir="$(cd "${out_dir}" && pwd -P)"

  if [[ -z "${model_path}" ]]; then
    model_path="${out_dir}/${DEFAULT_MODEL_NAME}"
    if [[ ! -s "${model_path}" ]]; then
      echo "==> Downloading ${DEFAULT_MODEL_URL} -> ${model_path}..."
      DOWNLOAD_TMP_MODEL="$(mktemp "${model_path}.tmp.XXXXXX")"
      trap cleanup_download EXIT
      curl -fSL "${DEFAULT_MODEL_URL}" -o "${DOWNLOAD_TMP_MODEL}"
      mv -f "${DOWNLOAD_TMP_MODEL}" "${model_path}"
      DOWNLOAD_TMP_MODEL=""
      trap - EXIT
    else
      echo "==> Reusing cached base model: ${model_path}"
    fi
  else
    if [[ ! -s "${model_path}" ]]; then
      echo "Error: Model file not found or empty: ${model_path}" >&2
      exit 1
    fi
    model_path="$(cd "$(dirname "${model_path}")" && pwd -P)/$(basename "${model_path}")"
  fi

  local script_dir repo_root bin_dir
  script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
  repo_root="$(cd "${script_dir}/../../.." && pwd -P)"
  echo "==> Building Mecari binaries..."
  (cd "${repo_root}" && "${BAZEL_BIN:-bazel}" build "${build_args[@]}" \
    --config=opt \
    //mecari:mecari_train_main \
    //mecari:mecari_analyze_main \
    //mecari:mecari_evaluate_main \
    //mecari/tools:quantize_model_main)
  bin_dir="${repo_root}/bazel-bin/mecari"

  local train_bin="${bin_dir}/mecari_train_main"
  local analyze_bin="${bin_dir}/mecari_analyze_main"
  local eval_bin="${bin_dir}/mecari_evaluate_main"
  local quantize_bin="${bin_dir}/tools/quantize_model_main"

  local dict_file="${script_dir}/dictionary.ltsv"
  local train_file="${script_dir}/train.mcorpus"
  local dev_file="${script_dir}/dev.mcorpus"
  local eval_file="${script_dir}/eval.mcorpus"

  echo "==> Evaluating base model on ${eval_file}..."
  run_built_bin "${analyze_bin}" \
    --model="${model_path}" \
    --input="${eval_file}" \
    --output="${out_dir}/base_eval_pred.mcorpus"
  run_built_bin "${eval_bin}" \
    --oracle="${eval_file}" \
    --predicted="${out_dir}/base_eval_pred.mcorpus" \
    --diffs_path="${out_dir}/base_eval_diff.txt" \
    > "${out_dir}/base_eval_metrics.tsv"

  echo "==> Uptraining model..."
  run_built_bin "${train_bin}" \
    --initial_model="${model_path}" \
    --dictionary="${dict_file}" \
    --training_data="${train_file}" \
    --test_data="${dev_file}" \
    --model_prefix="${out_dir}/uptrained" \
    --optimizer_arow_fobos_r=5.0 \
    --optimizer_arow_fobos_c=0.0001 \
    --ja_accent_optimizer_arow_fobos_r=20.0 \
    --ja_accent_optimizer_arow_fobos_c=0.0001 \
    --max_epochs=10 \
    --ja_accent_max_epochs=20 \
    --best_tolerant_epochs=5 \
    --ja_accent_best_tolerant_epochs=5

  local final_model="${out_dir}/uptrained.model"
  if (( quantize )); then
    echo "==> Quantizing uptrained model to fixed8..."
    final_model="${out_dir}/uptrained_fixed8.bin"
    run_built_bin "${quantize_bin}" \
      --model="${out_dir}/uptrained.model" \
      --output="${final_model}" \
      --type=fixed8
  fi

  echo "==> Evaluating uptrained model (${final_model}) on ${eval_file}..."
  run_built_bin "${analyze_bin}" \
    --model="${final_model}" \
    --input="${eval_file}" \
    --output="${out_dir}/uptrained_eval_pred.mcorpus"
  run_built_bin "${eval_bin}" \
    --oracle="${eval_file}" \
    --predicted="${out_dir}/uptrained_eval_pred.mcorpus" \
    --diffs_path="${out_dir}/uptrained_eval_diff.txt" \
    > "${out_dir}/uptrained_eval_metrics.tsv"

  echo ""
  echo "=== Held-out examples (not used for checkpoint selection) ==="
  print_summary_metrics "Base model" "${out_dir}/base_eval_metrics.tsv"
  print_summary_metrics "Uptrained model" "${out_dir}/uptrained_eval_metrics.tsv"

  echo ""
  echo "=== Sample Predictions (Before vs. After) ==="
  paste "${out_dir}/base_eval_pred.mcorpus" "${out_dir}/uptrained_eval_pred.mcorpus" \
    | awk -F'\t' '{
        printf "[%2d] BEFORE: %s\n     AFTER:  %s\n", NR, $1, $2
      }'

  echo ""
  echo "Done! Uptrained model saved to: ${final_model}"
}

main "$@"
