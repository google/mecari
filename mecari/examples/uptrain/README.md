# Uptrain Mecari on software engineering vocabulary

Teach a released Japanese TTS model to pronounce `SIMD` as しむど, choose から for 空
in 空配列, and use a flat pitch accent for コード. These are example preferences for a
particular audience, not universal rules.

## Run the example

From the repository root, with the normal Mecari build prerequisites and `curl`
installed, run:

```bash
./mecari/examples/uptrain/run.sh
```

The script downloads `mecari_prons_pitch.bin` from the latest
[GitHub release](https://github.com/google/mecari/releases/latest) if it is not
already in the output directory. It builds the tools, analyzes the examples,
trains both scorers and quantizes the result to 8-bit weights. It then runs the
same analysis on the new model and prints both predictions.

By default, the script writes to
`${XDG_CACHE_HOME:-${HOME}/.cache}/mecari_uptrain_example` (or a private
temporary directory when `HOME` is unset). Use a fresh directory to fetch a
newer release, or supply a local copy:

```bash
./mecari/examples/uptrain/run.sh \
  --model=/path/to/mecari_prons_pitch.bin --out_dir=/tmp/my_uptrain_run
```

Use `uptrained_fixed8.bin` for inference. The script also saves the larger
`uptrained.model` before quantization. Pass `--no_quantize` to evaluate that
model instead. Put extra Bazel build flags after `--`.

## What each file does

-   [dictionary.ltsv](dictionary.ltsv) adds candidate pronunciations. Separate
    `surface:SIMD` and `pron:しむど_1` with a tab. The optional `_1` is a lexical
    accent hint, not a forced prediction. Existing readings remain available.
    Omit `--dictionary` if the model already knows the candidates.
-   [train.mcorpus](train.mcorpus) teaches the model which candidates to choose.
    `関数が[空]{から}配列を返す` labels just 空, keeping the surrounding text as context.
    `コード(^こーど)` starts a phrase with no pitch drop, unlike `コード(^こ!ーど)`. The
    last section mixes in everyday Japanese to help limit changes outside the
    domain. Check for regressions separately.
-   [dev.mcorpus](dev.mcorpus) is validation data. Despite its name, the
    trainer's `--test_data` flag supplies examples for checkpoint selection.
-   [eval.mcorpus](eval.mcorpus) contains different sentences. The script passes
    only their text to the predictors and scores the predictions against the
    annotations. The trainer never sees these sentences.

`segmentation_pron/exact_accuracy` counts the fraction of sentences with
matching token boundaries and pronunciations. `segmentation_pron_accent` also
checks pitch phrase boundaries and downsteps. It is not a pitch-only score.
Inspect the `*_eval_diff.txt` files for individual changes. These few examples
demonstrate behavior, not general Japanese accuracy.

## Adapt the example

See the [mcorpus syntax guide](../../mcorpus/README.md) for more examples. With
`--initial_model`, the trainer reuses the model's resources and resegments the
pronunciation examples after merging the dictionary. Each path training and
validation split needs at least one aligned label. The pitch trainer reads the
original accent annotations.

By default, uptraining stops if a pronunciation or pitch annotation cannot be
aligned, even when the rest of the sentence is usable. Check the reported span,
correct the annotation or add the missing pronunciation to the dictionary. For
noisy data, `--allow_uptraining_alignment_failures` logs warnings and keeps the
aligned fragments instead. It does not allow an entire required split to have no
usable labels.

A wildcard pause such as `。{sil}` must match an actual pause. Adding `{sil}` to
a word does not make it silent. The aligner always requires each pronunciation
part to be entirely pitch-labeled or entirely unlabeled. For example, if 東京 has
a single pronunciation part, write `東京(^とーきょー)` rather than `東(^とー)京{きょー}`. The
permissive flag changes how uptraining handles the failed match, not which
matches the aligner accepts.

-   Whenever you train pitch, include aligned pitch labels in `--test_data` or
    `--accent_only_test_data` for checkpoint selection. This also applies when
    training pronunciation and pitch together.
-   For pronunciation-only updates, use `{...}` in the training data. Without
    aligned training accents, the trainer keeps the original pitch scorer, even
    if validation sentences have accents.
-   For pitch-only updates, use a pitch model, `--train_best_path=false`,
    `--accent_only_training_data` and `--accent_only_test_data`. Both splits
    need aligned pitch accents. You can omit `--training_data` and `--test_data`
    in this case.
-   Match the annotations to the model's output type. For example, use とーきょー for
    a pronunciation model and とうきょう for a readings model. Models without pitch
    accents only train the pronunciation scorer.

The optimizer scales its L1 penalty increment by `c / N`, where `N` is the
number of training examples. The script uses a small `c` (0.0001) and larger `r`
values (5 for pronunciation and 20 for pitch) to limit updates on this small
corpus. Tune these on validation data, not on the evaluation sentences.
