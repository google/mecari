# Mecari WebAssembly Demo

Interactive client-side WebAssembly demo for
[Mecari](https://github.com/google/mecari) — a C++20 Japanese pronunciation and
pitch-accent predictor — compiled with Emscripten and bundled with TypeScript +
[`<subako-nlp-text-lattice>`](https://github.com/google/subako-nlp).

## Features

-   **5 selectable Tokyo Standard Japanese (標準語) models** dynamically loaded in
    the browser:
    -   `mecari_readings.bin` (**default**) — traditional hiragana furigana
        readings
    -   `mecari_readings_pitch.bin` — traditional furigana readings +
        pitch-accent phrase boundary and downstep prediction
    -   `mecari_prons.bin` — spoken hiragana pronunciations for TTS
    -   `mecari_prons_pitch.bin` — spoken pronunciations + pitch-accent
        prediction
    -   `mecari_tenji.bin` — Braille-compatible hiragana readings used by the
        [Tenji Demo](https://google.github.io/tenji/)
-   **`<mecari-ruby>` furigana & pitch-accent display** powered by
    `mecari_pron_aligner.bin` (`AlignPronunciationAndDetectTrivialSpans`),
    preserving the original unnormalized input text (`icu::Edits` span mapping),
    with fine-grained per-kanji alignment (`?ruby_coarse=1` to group multi-kanji
    tokens), `<rp>(</rp><rt>...</rt><rp>)</rp>` parentheses, Katakana ruby on
    foreign-script words, rich HTML + plain-text clipboard **Copy**, optional
    semiotic span annotations, trivial-kana hiding (`Omit strict`, `Omit fuzzy`,
    custom equivalences, `Show all`), and pause display modes.
-   **Installable PWA & offline reload**: provides a Web App Manifest
    (`manifest.webmanifest`) and maskable/standard icons for standalone desktop
    and mobile installation, caches downloaded `mecari_*.bin*` models in browser
    `CacheStorage` (`HEAD` freshness check via `ETag` / `Last-Modified` +
    `Content-Length` when online), and precaches the app shell (`sw.js`) so
    previously loaded models work offline across reloads.
-   **Optional
    [`mcorpus`](https://github.com/google/mecari/blob/main/mecari/mcorpus/README.md)
    constraints input (`?format=mcorpus`)**: plain text by default, with an
    opt-in **Constraints** toggle below the input that reveals inline examples
    (hiding pitch-accent examples on non-accent models) and a link to the
    `mcorpus` syntax documentation. Constraints and `#` comments end at the line
    break. Mecari joins the lines with newlines, then normalizes and analyzes
    the whole input just like plain text. Annotate words or punctuation, not
    whitespace alone.
-   **Collapsible Analysis Internals (`?internals=1`)** with lazy DOM rendering:
    -   **Input Normalization** (`NormalizeAndRewrite` + `icu::Edits`) 2-row
        diff table (`Original` / `Normalized`).
    -   **Annotated**: serialized `mcorpus` output (with and without pitch
        accent for pitch-accent models) plus plain sentence text when
        constraints mode is enabled, each with a copy button.
    -   **Mecari Lattice** (joint SUW tokenization & pronunciation structured
        perceptron paths) and **Pitch Accent Lattice** (accent phrase boundary &
        downstep Viterbi trellis) rendered with `<subako-nlp-text-lattice>`.

## Running Locally

Build the WebAssembly demo with Bazel, stage the static site into a temporary
directory, and start a local HTTP server on port 8000:

```bash
./mecari/web_demo/run.sh
```

Options:

-   `--port <port>`: HTTP port to listen on (default: `8000` or `$PORT`).
-   `--host <host>`: Bind address passed to `python3 -m http.server --bind`.
-   `--dir <dir>`: Staging directory (default: `/tmp/mecari_web_demo`).
-   `--models_dir <dir>`: Directory containing local `mecari_*.bin*` model files
    (`run.sh` symlinks them into `./models/`).

To build and stage a self-contained static directory (copying model files by
default) without starting a server:

```bash
./mecari/web_demo/build_and_copy_to.sh /tmp/mecari_web_demo_site
```

Pass `--symlink-models` to `build_and_copy_to.sh` to symlink model files instead
of copying them.

### Model Files

The demo loads `mecari_*.bin` and `mecari_pron_aligner.bin` from same-origin
`./models/` (or from `?models_base_url=...` when specified in the URL). On
GitHub Pages, `./models/` is populated automatically during deployment from the
latest [GitHub Release](https://github.com/google/mecari/releases).

When running locally, download the model assets from the latest GitHub Release
into a directory and pass `--models_dir /path/to/dir` to
`./mecari/web_demo/run.sh` (or `./mecari/web_demo/build_and_copy_to.sh`).
