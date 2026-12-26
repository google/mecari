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

import 'subako_nlp/text_lattice/webcomponents/subako_nlp_text_lattice/subako-nlp-text-lattice';
import './mecari-ruby';

import {MecariRuby} from './mecari-ruby';
import {
  AlignedPronSpan,
  PauseRenderMode,
  PronCompareMode,
  RubyAlignmentProvider,
  RubyPronPart,
  RubyRenderConfig,
  RubyToken,
} from './ruby_renderer';

declare interface EmbindHandle {
  delete(): void;
}

declare interface WasmStatus extends EmbindHandle {
  readonly ok: boolean;
  readonly message: string;
}

declare interface WasmStatusOr<T> extends EmbindHandle {
  readonly ok: boolean;
  readonly status: WasmStatus;
  readonly value: T;
}

declare interface WasmVector<T> extends EmbindHandle {
  size(): number;
  get(index: number): T;
}

declare interface WasmIcuEditsIterator extends EmbindHandle {
  next(): WasmStatusOr<boolean>;
  hasChange(): boolean;
  sourceIndex(): number;
  oldLength(): number;
  destinationIndex(): number;
  newLength(): number;
}

declare interface WasmIcuEdits extends EmbindHandle {
  getFineIterator(): WasmIcuEditsIterator;
}

declare interface WasmPronPart {
  readonly pronunciation: string;
  readonly hasAccent: boolean;
  readonly phraseStart: boolean;
  readonly accentType: number;
  readonly isForeignScript: boolean;
}

declare interface WasmToken extends EmbindHandle {
  readonly leadingWhitespace: string;
  readonly surface: string;
  readonly normalizedSurface: string;
  readonly origByteBegin: number;
  readonly origByteEnd: number;
  readonly normByteBegin: number;
  readonly normByteEnd: number;
  readonly isSemiotic: boolean;
  readonly pronParts: WasmVector<WasmPronPart>;
}

declare interface WasmAnalysisResult extends EmbindHandle {
  readonly sourceText: string;
  readonly normalizedText: string;
  readonly normalizationEdits: WasmIcuEdits;
  readonly hasNormalizationChanges: boolean;
  readonly hasPitchAccent: boolean;
  readonly tokens: WasmVector<WasmToken>;
  readonly trailingWhitespace: string;
  readonly sentenceText: string;
  readonly mcorpusWithAccent: string;
  readonly mcorpusWithoutAccent: string;
  readonly latticeJson: string;
  readonly accentLatticeJson: string;
}

declare interface WasmAlignedSpan {
  readonly text: string;
  readonly pronunciation: string;
  readonly isTrivial: boolean;
  readonly isForeignScript: boolean;
}

declare interface WasmPronCompareModeValue {}

declare interface WasmPronCompareModeEnum {
  readonly STRICT: WasmPronCompareModeValue;
  readonly FUZZY: WasmPronCompareModeValue;
  readonly CUSTOM: WasmPronCompareModeValue;
}

declare interface WasmPronCompareOptions {
  mode: WasmPronCompareModeValue;
  vowelEqChoonpu: boolean;
  haEqWa: boolean;
  heEqE: boolean;
  woEqO: boolean;
  fineGrained: boolean;
  mergeTrivialSpans: boolean;
  isSemiotic: boolean;
}

declare interface WasmAlignedByteBuffer extends EmbindHandle {
  reserve(minCapacity: number): boolean;
  appendChunkPtr(ptr: number, len: number): boolean;
  size(): number;
}

declare interface WasmAlignedByteBufferConstructor {
  new (): WasmAlignedByteBuffer;
}

declare interface WasmMecariEngine extends EmbindHandle {
  loadModelFromBuffer(
    modelId: string,
    buffer: WasmAlignedByteBuffer,
  ): WasmStatus;
  loadPronAlignerFromBuffer(buffer: WasmAlignedByteBuffer): WasmStatus;
  hasModel(modelId: string): boolean;
  hasPronAligner(): boolean;
  analyze(
    modelId: string,
    rawInput: string,
    isMcorpus: boolean,
  ): WasmStatusOr<WasmAnalysisResult>;
  alignPronunciation(
    surface: string,
    pronunciation: string,
    options: WasmPronCompareOptions,
  ): WasmStatusOr<WasmVector<WasmAlignedSpan>>;
  alignTokenPronunciation(
    rawInput: string,
    normalizationEdits: WasmIcuEdits,
    origByteBegin: number,
    origByteEnd: number,
    normalizedSurface: string,
    normByteBegin: number,
    pronunciation: string,
    options: WasmPronCompareOptions,
  ): WasmStatusOr<WasmVector<WasmAlignedSpan>>;
}

declare interface WasmMecariEngineConstructor {
  new (): WasmMecariEngine;
  splitIntoMorasForRuby(pron: string): WasmVector<string>;
  countMoras(pron: string): number;
  isSpecialPronunciation(pron: string): boolean;
  toKatakana(pron: string): string;
}

declare interface MecariWasmModule {
  HEAPU8: Uint8Array;
  AllocBuffer(size: number): number;
  FreeBuffer(ptr: number): void;
  PronCompareMode: WasmPronCompareModeEnum;
  AlignedByteBuffer: WasmAlignedByteBufferConstructor;
  MecariWebDemoEngine: WasmMecariEngineConstructor;
}

declare function loadMecariWasm(options?: object): Promise<MecariWasmModule>;

interface ModelSpec {
  readonly id: string;
  readonly filename: string;
  readonly label: string;
  readonly description: string;
  readonly hasPitchAccent: boolean;
}

const MODELS: readonly ModelSpec[] = [
  {
    id: 'mecari_readings',
    filename: 'mecari_readings.bin',
    label: 'Readings',
    description: 'Readings, e.g. 東京 → とうきょう',
    hasPitchAccent: false,
  },
  {
    id: 'mecari_readings_pitch',
    filename: 'mecari_readings_pitch.bin',
    label: 'Readings + Pitch',
    description: 'Readings with pitch accent, e.g. 東京都 → とうきょ↓うと',
    hasPitchAccent: true,
  },
  {
    id: 'mecari_prons',
    filename: 'mecari_prons.bin',
    label: 'Pronunciations',
    description: 'Pronunciations, e.g. 東京 → とーきょー',
    hasPitchAccent: false,
  },
  {
    id: 'mecari_prons_pitch',
    filename: 'mecari_prons_pitch.bin',
    label: 'Pronunciations + Pitch',
    description:
      'Pronunciations with pitch accent, e.g. 東京都 → とーきょ↓ーと',
    hasPitchAccent: true,
  },
  {
    id: 'mecari_tenji',
    filename: 'mecari_tenji.bin',
    label: 'Tenji',
    description: 'Kana for Japanese Braille (点字) conversion',
    hasPitchAccent: false,
  },
];

const DEFAULT_MODEL_ID = 'mecari_readings';
const PRON_ALIGNER_FILENAME = 'mecari_pron_aligner.bin';
const MODELS_VERSION_FILENAME = 'version.json';
const MODEL_CACHE_PREFIX = 'mecari-models-';
const MODEL_CACHE_NAME = `${MODEL_CACHE_PREFIX}v2`;
const HEAD_TIMEOUT_MS = 3000;
const CACHED_GET_TIMEOUT_MS = 5000;
const HEAD_CACHE_TTL_MS = 30_000;
const NETWORK_BACKOFF_MS = 15_000;

interface CachedHeadEntry {
  readonly response: Response;
  readonly fetchedAtMs: number;
}

const recentHeadResponses = new Map<string, CachedHeadEntry>();
let modelNetworkFallbackUntilMs = 0;

const textEncoder = new TextEncoder();
const textDecoder = new TextDecoder();

function formatMegabytes(bytes: number): string {
  return `${(bytes / (1024 * 1024)).toFixed(1)} MB`;
}

function getValidatedModelsBaseUrl(): string | null {
  const params = new URLSearchParams(window.location.search);
  const raw = params.get('models_base_url');
  if (!raw) {
    return null;
  }
  const resolved = new URL(raw, window.location.href);
  if (resolved.protocol !== 'http:' && resolved.protocol !== 'https:') {
    throw new Error(
      `Unsupported protocol for models_base_url: ${resolved.protocol}`,
    );
  }
  const href = resolved.href;
  return href.endsWith('/') ? href : `${href}/`;
}

function resolveModelAssetUrl(filename: string): string {
  const customBase = getValidatedModelsBaseUrl();
  if (customBase !== null) {
    return new URL(filename, customBase).href;
  }
  return new URL(`models/${filename}`, window.location.href).href;
}

let modelCacheCleanupStarted = false;

async function openModelCache(): Promise<Cache | null> {
  if (typeof window === 'undefined' || !('caches' in window)) {
    return null;
  }
  try {
    const cacheStorage = window.caches;
    if (!cacheStorage) {
      return null;
    }
    if (!modelCacheCleanupStarted) {
      modelCacheCleanupStarted = true;
      void cacheStorage
        .keys()
        .then((keys) =>
          Promise.all(
            keys
              .filter(
                (key) =>
                  key.startsWith(MODEL_CACHE_PREFIX) &&
                  key !== MODEL_CACHE_NAME,
              )
              .map((key) => cacheStorage.delete(key)),
          ),
        )
        .catch(() => {});
    }
    return await cacheStorage.open(MODEL_CACHE_NAME);
  } catch {
    return null;
  }
}

function isCachedResponseFresh(
  cached: Response,
  headResp: Response,
  allowContentLengthMatch = false,
): boolean {
  const cachedEtag = cached.headers.get('ETag');
  const liveEtag = headResp.headers.get('ETag');
  if (cachedEtag !== null && liveEtag !== null) {
    return cachedEtag === liveEtag;
  }
  const cachedLastMod = cached.headers.get('Last-Modified');
  const liveLastMod = headResp.headers.get('Last-Modified');
  if (cachedLastMod !== null && liveLastMod !== null) {
    const cachedLen = cached.headers.get('Content-Length');
    const liveLen = headResp.headers.get('Content-Length');
    return (
      cachedLastMod === liveLastMod &&
      (cachedLen === null || liveLen === null || cachedLen === liveLen)
    );
  }
  if (
    allowContentLengthMatch &&
    cachedEtag === null &&
    liveEtag === null &&
    cachedLastMod === null &&
    liveLastMod === null
  ) {
    const cachedLen = cached.headers.get('Content-Length');
    const liveLen = headResp.headers.get('Content-Length');
    return cachedLen !== null && liveLen !== null && cachedLen === liveLen;
  }
  return false;
}

async function deleteCachedAsset(filename: string): Promise<void> {
  const cache = await openModelCache();
  if (cache === null) {
    return;
  }
  try {
    await cache.delete(resolveModelAssetUrl(filename));
  } catch {
    // Ignore CacheStorage deletion errors.
  }
}

interface OpenedAssetResponse {
  readonly response: Response;
  readonly fromCache: boolean;
  readonly cacheDone: Promise<void>;
}

function isLoopbackUrl(url: string): boolean {
  try {
    const hostname = new URL(url).hostname;
    return (
      hostname === 'localhost' ||
      hostname === '127.0.0.1' ||
      hostname === '[::1]' ||
      hostname === '::1'
    );
  } catch {
    return false;
  }
}

function isOfflineForUrl(url: string): boolean {
  return navigator.onLine === false && !isLoopbackUrl(url);
}

function createAbortError(): Error {
  const err = new Error('Request aborted.');
  err.name = 'AbortError';
  return err;
}

function isAbortError(err: unknown): boolean {
  return (
    (err instanceof Error ||
      (typeof DOMException !== 'undefined' && err instanceof DOMException)) &&
    err.name === 'AbortError'
  );
}

async function fetchWithTimeout(
  url: string,
  init: RequestInit,
  timeoutMs: number,
  signal?: AbortSignal,
): Promise<Response> {
  if (signal?.aborted) {
    throw createAbortError();
  }
  if (typeof AbortController === 'undefined') {
    return fetch(url, init);
  }
  const timeoutController = new AbortController();
  const hasAbortSignalAny =
    typeof AbortSignal !== 'undefined' && typeof AbortSignal.any === 'function';
  let onExternalAbort: (() => void) | null = null;
  let fetchSignal: AbortSignal;
  if (signal !== undefined && hasAbortSignalAny) {
    fetchSignal = AbortSignal.any([timeoutController.signal, signal]);
  } else {
    if (signal !== undefined) {
      onExternalAbort = (): void => {
        timeoutController.abort();
      };
      signal.addEventListener('abort', onExternalAbort, {once: true});
    }
    fetchSignal = timeoutController.signal;
  }
  const timer = window.setTimeout(() => {
    timeoutController.abort();
  }, timeoutMs);
  const isHeadRequest = (init.method ?? 'GET').toUpperCase() === 'HEAD';
  let succeeded = false;
  try {
    const resp = await fetch(url, {...init, signal: fetchSignal});
    succeeded = true;
    return resp;
  } catch (err: unknown) {
    if (signal?.aborted) {
      throw createAbortError();
    }
    throw err;
  } finally {
    window.clearTimeout(timer);
    if ((!succeeded || isHeadRequest) && onExternalAbort !== null) {
      signal?.removeEventListener('abort', onExternalAbort);
    }
  }
}

function consumeRecentHeadResponse(url: string): Response | null {
  const recent = recentHeadResponses.get(url);
  if (recent === undefined) {
    return null;
  }
  recentHeadResponses.delete(url);
  if (Date.now() - recent.fetchedAtMs < HEAD_CACHE_TTL_MS) {
    return recent.response;
  }
  return null;
}

async function probeHeadResponse(
  url: string,
  cacheForReuse: boolean,
  signal?: AbortSignal,
): Promise<Response> {
  if (signal?.aborted) {
    throw createAbortError();
  }
  let resp: Response;
  try {
    resp = await fetchWithTimeout(
      url,
      {method: 'HEAD', cache: 'no-store'},
      HEAD_TIMEOUT_MS,
      signal,
    );
  } catch (err: unknown) {
    if (signal?.aborted) {
      throw createAbortError();
    }
    modelNetworkFallbackUntilMs = Date.now() + NETWORK_BACKOFF_MS;
    recentHeadResponses.delete(url);
    throw err;
  }
  if (resp.ok) {
    modelNetworkFallbackUntilMs = 0;
    if (cacheForReuse) {
      recentHeadResponses.set(url, {response: resp, fetchedAtMs: Date.now()});
    }
  } else {
    if (resp.status >= 500 || resp.status === 429) {
      modelNetworkFallbackUntilMs = Date.now() + NETWORK_BACKOFF_MS;
    }
    recentHeadResponses.delete(url);
  }
  return resp;
}

let onLiveAssetNetworkSuccess: (() => void) | null = null;

async function openAssetResponse(
  filename: string,
  signal?: AbortSignal,
): Promise<OpenedAssetResponse> {
  if (signal?.aborted) {
    throw createAbortError();
  }
  const url = resolveModelAssetUrl(filename);
  const allowContentLengthMatch = filename !== MODELS_VERSION_FILENAME;
  const cache = await openModelCache();
  if (signal?.aborted) {
    throw createAbortError();
  }
  let cached: Response | null = null;
  if (cache !== null) {
    try {
      cached = (await cache.match(url)) ?? null;
    } catch {
      cached = null;
    }
  }
  if (signal?.aborted) {
    throw createAbortError();
  }

  if (cached !== null) {
    if (isOfflineForUrl(url)) {
      return {
        response: cached,
        fromCache: true,
        cacheDone: Promise.resolve(),
      };
    }
    const recentHead = consumeRecentHeadResponse(url);
    if (recentHead !== null) {
      if (isCachedResponseFresh(cached, recentHead, allowContentLengthMatch)) {
        return {
          response: cached,
          fromCache: true,
          cacheDone: Promise.resolve(),
        };
      }
    } else if (Date.now() < modelNetworkFallbackUntilMs) {
      return {
        response: cached,
        fromCache: true,
        cacheDone: Promise.resolve(),
      };
    } else {
      try {
        const headResp = await probeHeadResponse(url, false, signal);
        if (headResp.ok) {
          if (
            isCachedResponseFresh(cached, headResp, allowContentLengthMatch)
          ) {
            return {
              response: cached,
              fromCache: true,
              cacheDone: Promise.resolve(),
            };
          }
        } else if (headResp.status >= 500 || headResp.status === 429) {
          return {
            response: cached,
            fromCache: true,
            cacheDone: Promise.resolve(),
          };
        }
      } catch {
        if (signal?.aborted) {
          throw createAbortError();
        }
        // Offline or timed out: serve the previously cached model response.
        return {
          response: cached,
          fromCache: true,
          cacheDone: Promise.resolve(),
        };
      }
    }
  }

  if (signal?.aborted) {
    throw createAbortError();
  }
  recentHeadResponses.delete(url);
  let response: Response;
  try {
    response =
      cached !== null
        ? await fetchWithTimeout(
            url,
            {cache: 'no-store'},
            CACHED_GET_TIMEOUT_MS,
            signal,
          )
        : await fetch(url, {cache: 'no-store', signal});
  } catch (err: unknown) {
    if (signal?.aborted) {
      throw createAbortError();
    }
    modelNetworkFallbackUntilMs = Date.now() + NETWORK_BACKOFF_MS;
    if (cached !== null) {
      return {
        response: cached,
        fromCache: true,
        cacheDone: Promise.resolve(),
      };
    }
    throw err;
  }
  if (signal?.aborted) {
    await response.body?.cancel().catch(() => {});
    throw createAbortError();
  }
  if (response.status !== 200) {
    if (response.status >= 500 || response.status === 429) {
      modelNetworkFallbackUntilMs = Date.now() + NETWORK_BACKOFF_MS;
      if (cached !== null) {
        await response.body?.cancel().catch(() => {});
        return {
          response: cached,
          fromCache: true,
          cacheDone: Promise.resolve(),
        };
      }
    }
    await response.body?.cancel().catch(() => {});
    const statusDetail = response.statusText
      ? `${response.status} (${response.statusText})`
      : `${response.status}`;
    throw new Error(
      `Model asset "${filename}" was not found at ${url} (HTTP ${
        statusDetail
      }).`,
    );
  }
  modelNetworkFallbackUntilMs = 0;
  onLiveAssetNetworkSuccess?.();
  const cacheDone =
    cache !== null && !response.redirected
      ? cache.put(url, response.clone()).catch((err: unknown) => {
          if (!signal?.aborted && !isAbortError(err)) {
            console.warn(`Failed to cache model asset "${filename}":`, err);
          }
        })
      : Promise.resolve();
  return {response, fromCache: false, cacheDone};
}

async function fetchModelsVersionLabel(): Promise<string | null> {
  try {
    const {response, cacheDone} = await openAssetResponse(
      MODELS_VERSION_FILENAME,
    );
    const parsed: unknown = await response.json();
    await cacheDone;
    if (typeof parsed !== 'object' || parsed === null) {
      return null;
    }
    const raw = (parsed as Record<string, unknown>)['version'];
    if (typeof raw !== 'string') {
      return null;
    }
    const trimmed = raw.trim();
    return trimmed.length > 0 ? trimmed : null;
  } catch {
    return null;
  }
}

function registerServiceWorker(): void {
  if (!window.isSecureContext || !('serviceWorker' in navigator)) {
    return;
  }
  void navigator.serviceWorker.register('./sw.js').catch(() => {});
}

function setupTooltipAnchor(anchor: HTMLElement): void {
  const tooltip = anchor.querySelector<HTMLElement>('.mecari-tooltip');
  const clampToViewport = (): void => {
    if (!tooltip) {
      return;
    }
    tooltip.style.setProperty('--tooltip-shift-x', '0px');
    const rect = tooltip.getBoundingClientRect();
    if (rect.width === 0) {
      return;
    }
    const margin = 8;
    let shiftX = 0;
    if (rect.left < margin) {
      shiftX = margin - rect.left;
    } else if (rect.right > window.innerWidth - margin) {
      shiftX = window.innerWidth - margin - rect.right;
    }
    if (shiftX !== 0) {
      tooltip.style.setProperty('--tooltip-shift-x', `${Math.round(shiftX)}px`);
    }
  };
  anchor.addEventListener('pointerenter', clampToViewport);
  anchor.addEventListener('focusin', clampToViewport);
  anchor.addEventListener('keydown', (event: KeyboardEvent) => {
    if (event.key === 'Escape') {
      anchor.classList.add('is-dismissed');
    }
  });
  anchor.addEventListener('pointerleave', () => {
    anchor.classList.remove('is-dismissed');
  });
  anchor.addEventListener('focusout', () => {
    anchor.classList.remove('is-dismissed');
  });
}

const CHUNK_SCRATCH_BYTES = 256 * 1024;
const MAX_RESERVE_HINT_BYTES = 128 * 1024 * 1024;

function parseReserveHintBytes(response: Response): number {
  const contentLengthHeader = response.headers.get('Content-Length');
  if (contentLengthHeader === null || contentLengthHeader.trim() === '') {
    return 0;
  }
  const parsed = Number(contentLengthHeader);
  if (
    !Number.isInteger(parsed) ||
    parsed <= 0 ||
    parsed > MAX_RESERVE_HINT_BYTES
  ) {
    return 0;
  }
  return parsed;
}

async function readResponseToAlignedBuffer(
  wasmModule: MecariWasmModule,
  response: Response,
  label: string,
  progress: ProgressPresenter,
  fromCache = false,
  signal?: AbortSignal,
): Promise<WasmAlignedByteBuffer> {
  if (signal?.aborted) {
    await response.body?.cancel().catch(() => {});
    throw createAbortError();
  }
  const scratchPtr = wasmModule.AllocBuffer(CHUNK_SCRATCH_BYTES);
  if (!scratchPtr) {
    await response.body?.cancel().catch(() => {});
    throw new Error(
      `Out of WebAssembly memory allocating ${CHUNK_SCRATCH_BYTES} bytes.`,
    );
  }
  let buffer: WasmAlignedByteBuffer | null = null;
  let keepBuffer = false;
  let bodyConsumed = false;
  try {
    buffer = new wasmModule.AlignedByteBuffer();
    const activeBuffer = buffer;
    const hint = parseReserveHintBytes(response);
    if (hint > 0) {
      activeBuffer.reserve(hint);
    }
    bodyConsumed = true;
    await readResponseWithProgress(
      response,
      label,
      progress,
      (chunk) => {
        for (let off = 0; off < chunk.byteLength; off += CHUNK_SCRATCH_BYTES) {
          const end = Math.min(off + CHUNK_SCRATCH_BYTES, chunk.byteLength);
          const slice = chunk.subarray(off, end);
          wasmModule.HEAPU8.set(slice, scratchPtr);
          if (!activeBuffer.appendChunkPtr(scratchPtr, slice.byteLength)) {
            throw new Error(
              `Out of WebAssembly memory while loading ${label}.`,
            );
          }
        }
      },
      fromCache,
      signal,
    );
    keepBuffer = true;
    return activeBuffer;
  } finally {
    wasmModule.FreeBuffer(scratchPtr);
    if (!keepBuffer && buffer !== null) {
      buffer.delete();
    }
    if (!bodyConsumed) {
      await response.body?.cancel().catch(() => {});
    }
  }
}

function checkWasmStatus(status: WasmStatus, context: string): void {
  try {
    if (!status.ok) {
      throw new Error(`${context}: ${status.message}`);
    }
  } finally {
    status.delete();
  }
}

interface ProgressPresenter {
  show(message: string, fraction: number | null): void;
  setReady(spec: ModelSpec): void;
}

async function readResponseWithProgress(
  response: Response,
  label: string,
  progress: ProgressPresenter,
  onChunk: (chunk: Uint8Array) => void,
  fromCache = false,
  signal?: AbortSignal,
): Promise<void> {
  if (signal?.aborted) {
    await response.body?.cancel().catch(() => {});
    throw createAbortError();
  }
  const contentEncoding = (response.headers.get('Content-Encoding') ?? '')
    .trim()
    .toLowerCase();
  const isEncodedStream =
    contentEncoding.length > 0 && contentEncoding !== 'identity';
  const contentLengthHeader = response.headers.get('Content-Length');
  const totalBytes =
    !isEncodedStream &&
    contentLengthHeader !== null &&
    contentLengthHeader.trim() !== ''
      ? Number(contentLengthHeader)
      : 0;
  const hasValidTotal = Number.isInteger(totalBytes) && totalBytes > 0;
  const verb = fromCache ? 'Loading cached' : 'Downloading';

  if (!response.body) {
    progress.show(`${verb} ${label}…`, null);
    const buf = new Uint8Array(await response.arrayBuffer());
    if (signal?.aborted) {
      throw createAbortError();
    }
    onChunk(buf);
    return;
  }

  const reader = response.body.getReader();
  const onAbort = (): void => {
    void reader.cancel().catch(() => {});
  };
  signal?.addEventListener('abort', onAbort, {once: true});
  let receivedBytes = 0;
  progress.show(
    hasValidTotal
      ? `${verb} ${label}… ${formatMegabytes(0)} / ${formatMegabytes(
          totalBytes,
        )} (0%)`
      : `${verb} ${label}…`,
    hasValidTotal ? 0 : null,
  );

  try {
    while (true) {
      if (signal?.aborted) {
        throw createAbortError();
      }
      const {done, value} = await reader.read();
      if (signal?.aborted) {
        throw createAbortError();
      }
      if (done) {
        break;
      }
      if (value && value.byteLength > 0) {
        receivedBytes += value.byteLength;
        onChunk(value);
        if (hasValidTotal && receivedBytes <= totalBytes) {
          const fraction = Math.min(1, receivedBytes / totalBytes);
          const pct = Math.round(fraction * 100);
          progress.show(
            `${verb} ${label}… ${formatMegabytes(receivedBytes)} / ${formatMegabytes(
              totalBytes,
            )} (${pct}%)`,
            fraction,
          );
        } else {
          progress.show(
            `${verb} ${label}… ${formatMegabytes(receivedBytes)}`,
            null,
          );
        }
      }
    }
  } catch (err: unknown) {
    await reader.cancel().catch(() => {});
    if (signal?.aborted) {
      throw createAbortError();
    }
    throw err;
  } finally {
    signal?.removeEventListener('abort', onAbort);
  }
}

function createNormalizationTableElements(
  doc: Document,
): [HTMLTableElement, HTMLTableRowElement, HTMLTableRowElement] {
  const table = doc.createElement('table');
  table.classList.add('mecari-norm-table');

  const rowOriginal = doc.createElement('tr');
  const thOrig = doc.createElement('th');
  thOrig.scope = 'row';
  thOrig.classList.add('mecari-norm-table__row-header');
  thOrig.textContent = 'Original';
  rowOriginal.appendChild(thOrig);

  const rowNormalized = doc.createElement('tr');
  const thNorm = doc.createElement('th');
  thNorm.scope = 'row';
  thNorm.classList.add('mecari-norm-table__row-header');
  thNorm.textContent = 'Normalized';
  rowNormalized.appendChild(thNorm);

  table.appendChild(rowOriginal);
  table.appendChild(rowNormalized);
  return [table, rowOriginal, rowNormalized];
}

interface NormalizationEditSpan {
  readonly hasChange: boolean;
  readonly sourceIndex: number;
  readonly oldLength: number;
  readonly destinationIndex: number;
  readonly newLength: number;
}

interface CachedInternalsData {
  readonly modelId: string;
  readonly isMcorpus: boolean;
  readonly sourceText: string;
  readonly normalizedText: string;
  readonly hasNormalizationChanges: boolean;
  readonly editSpans: readonly NormalizationEditSpan[];
  readonly changeCount: number;
  readonly hasPitchAccent: boolean;
  readonly sentenceText: string;
  readonly mcorpusWithAccent: string;
  readonly mcorpusWithoutAccent: string;
  readonly latticeJson: string;
  readonly accentLatticeJson: string;
}

/**
 * Extracts lightweight JS edit spans from an Embind `icu::Edits` handle so the
 * WASM `Edits` object can be deleted immediately while deferring DOM table
 * construction until the user expands Analysis Internals.
 */
function extractNormalizationEditSpans(
  edits: WasmIcuEdits,
  onError: (msg: string) => void,
): {spans: NormalizationEditSpan[]; changeCount: number} {
  const iterator = edits.getFineIterator();
  const spans: NormalizationEditSpan[] = [];
  let changeCount = 0;
  try {
    while (true) {
      const step = iterator.next();
      try {
        if (!step.ok) {
          const status = step.status;
          try {
            onError(`Failed to iterate normalization edits: ${status.message}`);
          } finally {
            status.delete();
          }
          return {spans: [], changeCount: 0};
        }
        if (!step.value) {
          break;
        }
        const hasChange = Boolean(iterator.hasChange());
        if (hasChange) {
          changeCount++;
        }
        spans.push({
          hasChange,
          sourceIndex: iterator.sourceIndex(),
          oldLength: iterator.oldLength(),
          destinationIndex: iterator.destinationIndex(),
          newLength: iterator.newLength(),
        });
      } finally {
        step.delete();
      }
    }
  } finally {
    iterator.delete();
  }
  return {spans, changeCount};
}

/**
 * Renders a self-explanatory 2-row normalization alignment table (`Original`
 * top row, `Normalized` bottom row, `rowSpan = 2` for unchanged spans).
 */
function renderNormalizationAlignmentFromSpans(
  inputUtf8: Uint8Array,
  editSpans: readonly NormalizationEditSpan[],
  outputUtf8: Uint8Array,
  container: HTMLElement,
): void {
  const doc = container.ownerDocument;
  const wrapper = doc.createElement('div');
  wrapper.classList.add('mecari-norm-stack');

  let [table, rowOriginal, rowNormalized] =
    createNormalizationTableElements(doc);

  const addUnchanged = (utf8: Uint8Array): void => {
    const newlineIndex = utf8.findIndex((c) => c === 10 /* \n */);
    if (newlineIndex !== -1) {
      if (newlineIndex !== 0) {
        const td = doc.createElement('td');
        td.rowSpan = 2;
        td.classList.add('mecari-norm-table__unchanged');
        td.textContent = textDecoder.decode(utf8.subarray(0, newlineIndex));
        rowOriginal.appendChild(td);
      }
      wrapper.appendChild(table);
      [table, rowOriginal, rowNormalized] =
        createNormalizationTableElements(doc);
      if (newlineIndex + 1 !== utf8.length) {
        addUnchanged(utf8.subarray(newlineIndex + 1));
      }
    } else {
      const td = doc.createElement('td');
      td.rowSpan = 2;
      td.classList.add('mecari-norm-table__unchanged');
      td.textContent = textDecoder.decode(utf8);
      rowOriginal.appendChild(td);
    }
  };

  for (const span of editSpans) {
    if (span.hasChange) {
      const origTd = doc.createElement('td');
      origTd.classList.add('mecari-norm-table__changed-orig');
      origTd.textContent = textDecoder.decode(
        inputUtf8.subarray(span.sourceIndex, span.sourceIndex + span.oldLength),
      );
      const normTd = doc.createElement('td');
      normTd.classList.add('mecari-norm-table__changed-norm');
      normTd.textContent = textDecoder.decode(
        outputUtf8.subarray(
          span.destinationIndex,
          span.destinationIndex + span.newLength,
        ),
      );
      rowOriginal.appendChild(origTd);
      rowNormalized.appendChild(normTd);
    } else {
      addUnchanged(
        inputUtf8.subarray(span.sourceIndex, span.sourceIndex + span.oldLength),
      );
    }
  }
  wrapper.appendChild(table);
  container.replaceChildren(wrapper);
}

function getSelectedModelId(form: HTMLFormElement): string {
  // Query the checked radio directly because disabled radios (such as an
  // uncached model pill offline) are omitted from `new FormData(form)`.
  const checked = form.querySelector<HTMLInputElement>(
    'input[type="radio"][name="model"]:checked',
  );
  const raw = checked?.value ?? null;
  if (raw !== null && MODELS.some((m) => m.id === raw)) {
    return raw;
  }
  return DEFAULT_MODEL_ID;
}

function setSelectedModelId(form: HTMLFormElement, modelId: string): void {
  const radios = form.querySelectorAll<HTMLInputElement>(
    'input[type="radio"][name="model"]',
  );
  for (const radio of Array.from(radios)) {
    radio.checked = radio.value === modelId;
  }
}

function readRubyRenderConfig(
  form: HTMLFormElement,
  showSemiotics: boolean,
  fineGrained: boolean,
  showPitchAccents: boolean,
  modelHasPitchAccent: boolean,
): RubyRenderConfig {
  const formData = new FormData(form);
  const rawPronMode = formData.get('ruby_prons');
  const vowelEqChoonpu = formData.get('ruby_vowel_eq_choonpu') === '1';
  const haEqWa = formData.get('ruby_ha_eq_wa') === '1';
  const heEqE = formData.get('ruby_he_eq_e') === '1';
  const woEqO = formData.get('ruby_wo_eq_o') === '1';

  let pronCompareMode: PronCompareMode = 'strict';
  if (rawPronMode === 'fuzzy') {
    pronCompareMode = 'fuzzy';
  } else if (rawPronMode === 'all') {
    pronCompareMode = 'all';
  } else if (vowelEqChoonpu || haEqWa || heEqE || woEqO) {
    pronCompareMode = 'custom';
  }

  const rawPauseMode = formData.get('ruby_pauses');
  let pauseRenderMode: PauseRenderMode = 'none';
  if (rawPauseMode === 'symbol' || rawPauseMode === 'verbatim') {
    pauseRenderMode = rawPauseMode;
  }

  return {
    pronCompareMode,
    vowelEqChoonpu,
    haEqWa,
    heEqE,
    woEqO,
    pauseRenderMode,
    annotateSemiotics: showSemiotics,
    displayPitchAccents: modelHasPitchAccent && showPitchAccents,
    fineGrained,
  };
}

function populateFormFromUrl(
  form: HTMLFormElement,
  mcorpusCheckbox: HTMLInputElement,
  showSemioticsCheckbox: HTMLInputElement,
  fineAlignCheckbox: HTMLInputElement,
  showPitchCheckbox: HTMLInputElement,
  onOpenEquivalences: () => void,
): {showInternals: boolean} {
  const params = new URLSearchParams(window.location.search);
  for (const element of Array.from(form.elements)) {
    if (
      !(
        element instanceof HTMLInputElement ||
        element instanceof HTMLSelectElement ||
        element instanceof HTMLTextAreaElement
      )
    ) {
      continue;
    }
    if (!element.name || !params.has(element.name)) {
      continue;
    }
    const val = params.get(element.name) ?? '';
    if (element instanceof HTMLInputElement && element.type === 'checkbox') {
      element.checked = val === element.value || val === '1' || val === 'true';
    } else if (
      element instanceof HTMLInputElement &&
      element.type === 'radio'
    ) {
      element.checked = element.value === val;
    } else if (element instanceof HTMLSelectElement) {
      if (Array.from(element.options).some((opt) => opt.value === val)) {
        element.value = val;
      }
    } else {
      element.value = val;
    }
  }

  mcorpusCheckbox.checked = params.get('format') === 'mcorpus';

  const hideSemioticsParam = params.get('ruby_hide_semiotics');
  const legacySemioticsParam = params.get('ruby_semiotics');
  showSemioticsCheckbox.checked =
    hideSemioticsParam !== '1' &&
    hideSemioticsParam !== 'true' &&
    legacySemioticsParam !== 'unannotated' &&
    legacySemioticsParam !== '0' &&
    legacySemioticsParam !== 'false';

  const coarseParam = params.get('ruby_coarse');
  const fineAlignParam = params.get('ruby_fine_align');
  fineAlignCheckbox.checked =
    coarseParam !== '1' &&
    coarseParam !== 'true' &&
    fineAlignParam !== '0' &&
    fineAlignParam !== 'false';

  const hidePitchParam = params.get('ruby_hide_pitch_accents');
  showPitchCheckbox.checked =
    hidePitchParam !== '1' && hidePitchParam !== 'true';

  if (
    params.has('ruby_vowel_eq_choonpu') ||
    params.has('ruby_ha_eq_wa') ||
    params.has('ruby_he_eq_e') ||
    params.has('ruby_wo_eq_o')
  ) {
    onOpenEquivalences();
  }

  const internalsParam = params.get('internals');
  const showInternals = internalsParam === '1' || internalsParam === 'true';
  return {showInternals};
}

function syncUrlFromForm(
  form: HTMLFormElement,
  showSemioticsCheckbox: HTMLInputElement,
  fineAlignCheckbox: HTMLInputElement,
  showPitchCheckbox: HTMLInputElement,
  showInternals: boolean,
): void {
  const existingParams = new URLSearchParams(window.location.search);
  const nextParams = new URLSearchParams();

  // Preserve models_base_url override across form edits.
  const modelsBaseUrl = existingParams.get('models_base_url');
  if (modelsBaseUrl) {
    nextParams.set('models_base_url', modelsBaseUrl);
  }

  const formData = new FormData(form);
  const isStrictPronMode =
    (formData.get('ruby_prons') ?? 'strict') === 'strict';
  const inputElement = form.elements.namedItem('input');
  const defaultInput =
    inputElement instanceof HTMLTextAreaElement
      ? inputElement.defaultValue
      : null;
  let emittedModelParam = false;
  for (const [name, value] of formData.entries()) {
    if (typeof value !== 'string') {
      continue;
    }
    // Keep the URL clean until the user edits the default sample text.
    if (name === 'input' && value === defaultInput) {
      continue;
    }
    if (name === 'model') {
      emittedModelParam = true;
      if (value === DEFAULT_MODEL_ID) {
        continue;
      }
    }
    if (name === 'ruby_prons' && value === 'strict') {
      continue;
    }
    if (name === 'ruby_pauses' && value === 'none') {
      continue;
    }
    if (
      !isStrictPronMode &&
      (name === 'ruby_vowel_eq_choonpu' ||
        name === 'ruby_ha_eq_wa' ||
        name === 'ruby_he_eq_e' ||
        name === 'ruby_wo_eq_o')
    ) {
      continue;
    }
    nextParams.set(name, value);
  }
  if (!emittedModelParam) {
    const selectedModelId = getSelectedModelId(form);
    if (selectedModelId !== DEFAULT_MODEL_ID) {
      nextParams.set('model', selectedModelId);
    }
  }

  if (!showSemioticsCheckbox.checked) {
    nextParams.set('ruby_hide_semiotics', '1');
  }

  if (!fineAlignCheckbox.checked) {
    nextParams.set('ruby_coarse', '1');
  }

  if (!showPitchCheckbox.checked) {
    nextParams.set('ruby_hide_pitch_accents', '1');
  }

  if (showInternals) {
    nextParams.set('internals', '1');
  }

  const query = nextParams.toString();
  const nextUrl = query
    ? `${window.location.pathname}?${query}${window.location.hash}`
    : `${window.location.pathname}${window.location.hash}`;
  history.replaceState(null, '', nextUrl);
}

function createWasmRubyAlignmentProvider(
  wasmModule: MecariWasmModule,
  engine: WasmMecariEngine,
  getAnalysisContext: () => {
    rawInput: string;
    normalizationEdits: WasmIcuEdits | null;
  },
): RubyAlignmentProvider {
  const engineClass = wasmModule.MecariWebDemoEngine;
  const modeEnum = wasmModule.PronCompareMode;
  return {
    get hasPronAligner(): boolean {
      return Boolean(engine.hasPronAligner());
    },
    alignPronunciation(
      surface: string,
      pronunciation: string,
      config: RubyRenderConfig,
      token?: RubyToken,
    ): readonly AlignedPronSpan[] {
      let modeVal = modeEnum.STRICT;
      if (config.pronCompareMode === 'fuzzy') {
        modeVal = modeEnum.FUZZY;
      } else if (config.pronCompareMode === 'custom') {
        modeVal = modeEnum.CUSTOM;
      }
      const wasmOptions: WasmPronCompareOptions = {
        mode: modeVal,
        vowelEqChoonpu: config.vowelEqChoonpu,
        haEqWa: config.haEqWa,
        heEqE: config.heEqE,
        woEqO: config.woEqO,
        fineGrained: config.fineGrained ?? true,
        mergeTrivialSpans: config.pronCompareMode === 'all',
        isSemiotic: Boolean(token?.isSemiotic),
      };
      const {rawInput, normalizationEdits} = getAnalysisContext();
      const statusOrSpans =
        normalizationEdits !== null &&
        token !== undefined &&
        token.normalizedSurface !== undefined &&
        token.origByteBegin !== undefined &&
        token.origByteEnd !== undefined &&
        token.normByteBegin !== undefined
          ? engine.alignTokenPronunciation(
              rawInput,
              normalizationEdits,
              token.origByteBegin,
              token.origByteEnd,
              token.normalizedSurface,
              token.normByteBegin,
              pronunciation,
              wasmOptions,
            )
          : engine.alignPronunciation(surface, pronunciation, wasmOptions);
      try {
        if (!statusOrSpans.ok) {
          return [];
        }
        const vec = statusOrSpans.value;
        try {
          const count = vec.size();
          const out: AlignedPronSpan[] = [];
          for (let i = 0; i < count; i++) {
            const item = vec.get(i);
            out.push({
              text: item.text,
              pronunciation: item.pronunciation,
              isTrivial: Boolean(item.isTrivial),
              isForeignScript: Boolean(item.isForeignScript),
            });
          }
          return out;
        } finally {
          vec.delete();
        }
      } finally {
        statusOrSpans.delete();
      }
    },
    splitIntoMorasForRuby(pron: string): readonly string[] {
      const vec = engineClass.splitIntoMorasForRuby(pron);
      try {
        const count = vec.size();
        const out: string[] = [];
        for (let i = 0; i < count; i++) {
          out.push(vec.get(i));
        }
        return out;
      } finally {
        vec.delete();
      }
    },
    countMoras(pron: string): number {
      return engineClass.countMoras(pron);
    },
    isSpecialPronunciation(pron: string): boolean {
      return Boolean(engineClass.isSpecialPronunciation(pron));
    },
    toKatakana(pron: string): string {
      return engineClass.toKatakana(pron);
    },
  };
}

function extractJsTokens(vecTokens: WasmVector<WasmToken>): RubyToken[] {
  const count = vecTokens.size();
  const tokens: RubyToken[] = [];
  for (let i = 0; i < count; i++) {
    const rawToken = vecTokens.get(i);
    try {
      const rawParts = rawToken.pronParts;
      try {
        const partsCount = rawParts.size();
        const pronParts: RubyPronPart[] = [];
        for (let j = 0; j < partsCount; j++) {
          const part = rawParts.get(j);
          pronParts.push({
            pronunciation: part.pronunciation,
            hasAccent: Boolean(part.hasAccent),
            phraseStart: Boolean(part.phraseStart),
            accentType: part.accentType,
            isForeignScript: Boolean(part.isForeignScript),
          });
        }
        tokens.push({
          leadingWhitespace: rawToken.leadingWhitespace,
          surface: rawToken.surface,
          normalizedSurface: rawToken.normalizedSurface,
          origByteBegin: rawToken.origByteBegin,
          origByteEnd: rawToken.origByteEnd,
          normByteBegin: rawToken.normByteBegin,
          normByteEnd: rawToken.normByteEnd,
          isSemiotic: Boolean(rawToken.isSemiotic),
          pronParts,
        });
      } finally {
        rawParts.delete();
      }
    } finally {
      rawToken.delete();
    }
  }
  return tokens;
}

async function copyRubyToClipboard(rubyEl: MecariRuby): Promise<void> {
  const plain = rubyEl.toPlainText();
  const html = rubyEl.toClipboardHtml();
  if (
    navigator.clipboard &&
    typeof navigator.clipboard.write === 'function' &&
    typeof ClipboardItem !== 'undefined'
  ) {
    const item = new ClipboardItem({
      'text/html': new Blob([html], {type: 'text/html'}),
      'text/plain': new Blob([plain], {type: 'text/plain'}),
    });
    await navigator.clipboard.write([item]);
    return;
  }
  if (
    navigator.clipboard &&
    typeof navigator.clipboard.writeText === 'function'
  ) {
    await navigator.clipboard.writeText(plain);
    return;
  }
  throw new Error('Clipboard API is unavailable in this browser context.');
}

async function copyTextToClipboard(text: string): Promise<void> {
  if (
    navigator.clipboard &&
    typeof navigator.clipboard.writeText === 'function'
  ) {
    await navigator.clipboard.writeText(text);
    return;
  }
  throw new Error('Clipboard API is unavailable in this browser context.');
}

document.addEventListener('DOMContentLoaded', async () => {
  const form = document.getElementById('input-form') as HTMLFormElement;
  const inputTextArea = document.getElementById(
    'input-form-text',
  ) as HTMLTextAreaElement;
  const mcorpusCheckbox = document.getElementById(
    'mcorpus-input-checkbox',
  ) as HTMLInputElement;
  const mcorpusHelperBar = document.getElementById(
    'mcorpus-helper-bar',
  ) as HTMLElement;
  const clearInputBtn = document.getElementById(
    'clear-input-btn',
  ) as HTMLButtonElement;
  const rubyToolbar = document.getElementById('ruby-toolbar') as HTMLElement;
  const pronModeSelect = document.getElementById(
    'ruby-prons-select',
  ) as HTMLSelectElement;
  const semioticsTooltipAnchor = document.getElementById(
    'ruby-semiotics-tooltip-anchor',
  ) as HTMLElement;
  const showSemioticsCheckbox = document.getElementById(
    'ruby-show-semiotics-checkbox',
  ) as HTMLInputElement;
  const fineAlignTooltipAnchor = document.getElementById(
    'ruby-fine-align-tooltip-anchor',
  ) as HTMLElement;
  const fineAlignCheckbox = document.getElementById(
    'ruby-fine-align-checkbox',
  ) as HTMLInputElement;
  const rubyPitchControl = document.getElementById(
    'ruby-pitch-control',
  ) as HTMLElement;
  const showPitchCheckbox = document.getElementById(
    'ruby-show-pitch-checkbox',
  ) as HTMLInputElement;
  const equivToggleBtn = document.getElementById(
    'ruby-equiv-toggle-btn',
  ) as HTMLButtonElement;
  const copyRubyBtn = document.getElementById(
    'copy-ruby-btn',
  ) as HTMLButtonElement;
  const customPronOptionsDiv = document.getElementById(
    'ruby-custom-pron-options',
  ) as HTMLElement;

  const progressBar = document.getElementById(
    'loading-progress-bar',
  ) as HTMLProgressElement;
  const loadingStatusDot = document.getElementById(
    'loading-status-dot',
  ) as HTMLElement;
  const loadingStatusText = document.getElementById(
    'loading-status-text',
  ) as HTMLElement;
  const modelsVersionBadge = document.getElementById(
    'models-version-badge',
  ) as HTMLElement;
  const activeModelBadge = document.getElementById(
    'active-model-badge',
  ) as HTMLElement;

  const updateModelsVersionBadge = (version: string | null): void => {
    if (version !== null && version.length > 0) {
      modelsVersionBadge.textContent = version;
      modelsVersionBadge.title = `Models version: ${version}`;
      modelsVersionBadge.classList.remove('mecari-hidden');
    } else {
      modelsVersionBadge.textContent = '';
      modelsVersionBadge.title = '';
      modelsVersionBadge.classList.add('mecari-hidden');
    }
  };

  const errorBanner = document.getElementById('error-banner') as HTMLElement;
  const rubySection = document.getElementById('ruby-section') as HTMLElement;
  const rubyOutput = document.getElementById('ruby-output') as MecariRuby;
  const internalsBar = document.getElementById('internals-bar') as HTMLElement;
  const internalsToggleBtn = document.getElementById(
    'internals-toggle-btn',
  ) as HTMLButtonElement;
  const internalsSummaryEl = document.getElementById(
    'internals-summary',
  ) as HTMLElement;
  const internalsCtaLabel = document.getElementById(
    'internals-cta-label',
  ) as HTMLElement;
  const internalsPanel = document.getElementById(
    'internals-panel',
  ) as HTMLElement;
  const normalizationSection = document.getElementById(
    'normalization-section',
  ) as HTMLElement;
  const normalizationOutput = document.getElementById(
    'normalization-output',
  ) as HTMLElement;
  const mcorpusOutputSection = document.getElementById(
    'mcorpus-output-section',
  ) as HTMLElement;
  const mcorpusWithAccentRow = document.getElementById(
    'mcorpus-with-accent-row',
  ) as HTMLElement;
  const mcorpusWithAccentOutput = document.getElementById(
    'mcorpus-with-accent-output',
  ) as HTMLElement;
  const copyMcorpusAccentBtn = document.getElementById(
    'copy-mcorpus-accent-btn',
  ) as HTMLButtonElement;
  const mcorpusWithoutAccentRow = document.getElementById(
    'mcorpus-without-accent-row',
  ) as HTMLElement;
  const mcorpusWithoutAccentLabel = document.getElementById(
    'mcorpus-without-accent-label',
  ) as HTMLElement;
  const mcorpusWithoutAccentOutput = document.getElementById(
    'mcorpus-without-accent-output',
  ) as HTMLElement;
  const copyMcorpusNoAccentBtn = document.getElementById(
    'copy-mcorpus-no-accent-btn',
  ) as HTMLButtonElement;
  const sentenceTextRow = document.getElementById(
    'sentence-text-row',
  ) as HTMLElement;
  const sentenceTextOutput = document.getElementById(
    'sentence-text-output',
  ) as HTMLElement;
  const copySentenceTextBtn = document.getElementById(
    'copy-sentence-text-btn',
  ) as HTMLButtonElement;
  const latticeSection = document.getElementById(
    'lattice-section',
  ) as HTMLElement;
  const mecariLatticeEl = document.getElementById(
    'mecari-lattice',
  ) as HTMLElement;
  const accentLatticeSection = document.getElementById(
    'accent-lattice-section',
  ) as HTMLElement;
  const accentLatticeEl = document.getElementById(
    'accent-lattice',
  ) as HTMLElement;
  const modelHelpBtn = document.getElementById(
    'model-help-btn',
  ) as HTMLButtonElement;
  const modelHelpDialog = document.getElementById(
    'model-help-dialog',
  ) as HTMLDialogElement;
  const modelHelpCloseBtn = document.getElementById(
    'model-help-close-btn',
  ) as HTMLButtonElement;

  let equivalencesExpanded = false;
  let showInternals = false;
  let latestInternalsData: CachedInternalsData | null = null;
  let internalsDomDirty = false;

  const progress: ProgressPresenter = {
    show(message: string, fraction: number | null): void {
      loadingStatusDot.classList.add('is-loading');
      progressBar.classList.add('is-active');
      loadingStatusText.textContent = message;
      if (fraction === null) {
        progressBar.removeAttribute('value');
      } else {
        progressBar.max = 100;
        progressBar.value = Math.max(0, Math.min(100, fraction * 100));
      }
    },
    setReady(spec: ModelSpec): void {
      loadingStatusDot.classList.remove('is-loading');
      progressBar.classList.remove('is-active');
      loadingStatusText.textContent = spec.description;
      activeModelBadge.textContent = spec.filename;
    },
  };

  const showError = (message: string): void => {
    errorBanner.textContent = message;
    errorBanner.classList.remove('mecari-hidden');
  };

  const clearError = (): void => {
    errorBanner.textContent = '';
    errorBanner.classList.add('mecari-hidden');
  };

  const plainTextPlaceholder = inputTextArea.placeholder;
  const mcorpusPlaceholder =
    inputTextArea.dataset['mcorpusPlaceholder'] ?? plainTextPlaceholder;

  const updateToolbarControlsState = (): void => {
    const isMcorpusMode = mcorpusCheckbox.checked;
    mcorpusHelperBar.classList.toggle('mecari-hidden', !isMcorpusMode);
    inputTextArea.placeholder = isMcorpusMode
      ? mcorpusPlaceholder
      : plainTextPlaceholder;

    const selectedModelId = getSelectedModelId(form);
    const selectedModel =
      MODELS.find((m) => m.id === selectedModelId) ?? MODELS[0];
    const pitchExampleChips = mcorpusHelperBar.querySelectorAll<HTMLElement>(
      '[data-requires-pitch]',
    );
    for (const chip of Array.from(pitchExampleChips)) {
      chip.classList.toggle('mecari-hidden', !selectedModel.hasPitchAccent);
    }

    const isStrictMode = pronModeSelect.value === 'strict';
    equivToggleBtn.classList.toggle('mecari-invisible', !isStrictMode);
    equivToggleBtn.tabIndex = isStrictMode ? 0 : -1;
    if (isStrictMode) {
      equivToggleBtn.removeAttribute('aria-hidden');
    } else {
      equivToggleBtn.setAttribute('aria-hidden', 'true');
    }
    customPronOptionsDiv.classList.toggle(
      'mecari-hidden',
      !(isStrictMode && equivalencesExpanded),
    );
    equivToggleBtn.setAttribute(
      'aria-expanded',
      String(isStrictMode && equivalencesExpanded),
    );

    const formData = new FormData(form);
    const hasAnyEquiv =
      formData.get('ruby_vowel_eq_choonpu') === '1' ||
      formData.get('ruby_ha_eq_wa') === '1' ||
      formData.get('ruby_he_eq_e') === '1' ||
      formData.get('ruby_wo_eq_o') === '1';
    equivToggleBtn.classList.toggle('has-active-equiv', hasAnyEquiv);

    const hasInput = inputTextArea.value.length > 0;
    clearInputBtn.classList.toggle('mecari-invisible', !hasInput);
    clearInputBtn.tabIndex = hasInput ? 0 : -1;
    if (hasInput) {
      clearInputBtn.removeAttribute('aria-hidden');
    } else {
      clearInputBtn.setAttribute('aria-hidden', 'true');
    }
  };

  const setPitchControlVisibility = (visible: boolean): void => {
    rubyPitchControl.classList.toggle('mecari-invisible', !visible);
    showPitchCheckbox.tabIndex = visible ? 0 : -1;
    if (visible) {
      rubyPitchControl.removeAttribute('aria-hidden');
    } else {
      if (document.activeElement === showPitchCheckbox) {
        showPitchCheckbox.blur();
      }
      rubyPitchControl.setAttribute('aria-hidden', 'true');
    }
  };

  const formatInternalsSummary = (data: CachedInternalsData): string => {
    const parts: string[] = [];
    if (data.hasNormalizationChanges && data.changeCount > 0) {
      parts.push(
        data.changeCount === 1
          ? '1 normalization edit'
          : `${data.changeCount} normalization edits`,
      );
    }
    if (data.mcorpusWithoutAccent.length > 0 || data.sentenceText.length > 0) {
      parts.push('Annotated output');
    }
    if (data.hasPitchAccent && data.accentLatticeJson.length > 0) {
      parts.push('Pronunciation and pitch-accent lattices');
    } else if (data.latticeJson.length > 0) {
      parts.push('Lattice');
    }
    return parts.join(' · ');
  };

  const applyInternalsVisibility = (): void => {
    internalsToggleBtn.setAttribute('aria-expanded', String(showInternals));
    internalsCtaLabel.textContent = showInternals
      ? 'Hide internals'
      : 'Show internals';

    if (latestInternalsData === null) {
      internalsBar.classList.add('mecari-hidden');
      internalsPanel.classList.add('mecari-hidden');
      return;
    }

    internalsSummaryEl.textContent =
      formatInternalsSummary(latestInternalsData);
    internalsBar.classList.remove('mecari-hidden');

    if (!showInternals) {
      internalsPanel.classList.add('mecari-hidden');
      if (internalsDomDirty) {
        // Keep hidden custom elements free of stale SVG layout while collapsed.
        normalizationOutput.replaceChildren();
        normalizationSection.classList.add('mecari-hidden');
        mcorpusWithAccentOutput.textContent = '';
        mcorpusWithAccentRow.classList.add('mecari-hidden');
        mcorpusWithoutAccentOutput.textContent = '';
        mcorpusWithoutAccentRow.classList.add('mecari-hidden');
        sentenceTextOutput.textContent = '';
        sentenceTextRow.classList.add('mecari-hidden');
        mcorpusOutputSection.classList.add('mecari-hidden');
        mecariLatticeEl.removeAttribute('data-lattice');
        latticeSection.classList.add('mecari-hidden');
        accentLatticeEl.removeAttribute('data-lattice');
        accentLatticeSection.classList.add('mecari-hidden');
      }
      return;
    }

    internalsPanel.classList.remove('mecari-hidden');
    if (!internalsDomDirty) {
      return;
    }

    const data = latestInternalsData;
    if (data.hasNormalizationChanges && data.editSpans.length > 0) {
      const inputUtf8 = textEncoder.encode(data.sourceText);
      const outputUtf8 = textEncoder.encode(data.normalizedText);
      renderNormalizationAlignmentFromSpans(
        inputUtf8,
        data.editSpans,
        outputUtf8,
        normalizationOutput,
      );
      normalizationSection.classList.remove('mecari-hidden');
    } else {
      normalizationOutput.replaceChildren();
      normalizationSection.classList.add('mecari-hidden');
    }

    const hasMcorpusWithAccent =
      data.hasPitchAccent && data.mcorpusWithAccent.length > 0;
    const hasMcorpusWithoutAccent = data.mcorpusWithoutAccent.length > 0;
    const hasSentenceText = data.isMcorpus && data.sentenceText.length > 0;

    mcorpusWithAccentOutput.textContent = hasMcorpusWithAccent
      ? data.mcorpusWithAccent
      : '';
    mcorpusWithAccentRow.classList.toggle(
      'mecari-hidden',
      !hasMcorpusWithAccent,
    );
    mcorpusWithoutAccentLabel.textContent = data.hasPitchAccent
      ? 'mcorpus (without pitch accent)'
      : 'mcorpus';
    mcorpusWithoutAccentOutput.textContent = data.mcorpusWithoutAccent;
    mcorpusWithoutAccentRow.classList.toggle(
      'mecari-hidden',
      !hasMcorpusWithoutAccent,
    );
    sentenceTextOutput.textContent = hasSentenceText ? data.sentenceText : '';
    sentenceTextRow.classList.toggle('mecari-hidden', !hasSentenceText);
    mcorpusOutputSection.classList.toggle(
      'mecari-hidden',
      !(hasMcorpusWithAccent || hasMcorpusWithoutAccent || hasSentenceText),
    );

    if (data.latticeJson.length > 0) {
      mecariLatticeEl.setAttribute('data-lattice', data.latticeJson);
      latticeSection.classList.remove('mecari-hidden');
    } else {
      mecariLatticeEl.removeAttribute('data-lattice');
      latticeSection.classList.add('mecari-hidden');
    }

    if (data.hasPitchAccent && data.accentLatticeJson.length > 0) {
      accentLatticeEl.setAttribute('data-lattice', data.accentLatticeJson);
      accentLatticeSection.classList.remove('mecari-hidden');
    } else {
      accentLatticeEl.removeAttribute('data-lattice');
      accentLatticeSection.classList.add('mecari-hidden');
    }

    internalsDomDirty = false;
  };

  let hasExplicitModelSelection = new URLSearchParams(
    window.location.search,
  ).has('model');
  const initialUrlState = populateFormFromUrl(
    form,
    mcorpusCheckbox,
    showSemioticsCheckbox,
    fineAlignCheckbox,
    showPitchCheckbox,
    () => {
      equivalencesExpanded = true;
    },
  );
  showInternals = initialUrlState.showInternals;
  const initialModelId = getSelectedModelId(form);
  setSelectedModelId(form, initialModelId);
  const initialModelSpec =
    MODELS.find((m) => m.id === initialModelId) ?? MODELS[0];
  activeModelBadge.textContent = initialModelSpec.filename;
  let lastHandledInputValue = inputTextArea.value;
  updateToolbarControlsState();
  inputTextArea.focus({preventScroll: true});
  const initialCursorPos = inputTextArea.value.length;
  inputTextArea.setSelectionRange(initialCursorPos, initialCursorPos);

  setupTooltipAnchor(semioticsTooltipAnchor);
  setupTooltipAnchor(fineAlignTooltipAnchor);

  modelHelpBtn.addEventListener('click', () => {
    if (!modelHelpDialog.open) {
      modelHelpDialog.showModal();
    }
  });
  modelHelpCloseBtn.addEventListener('click', () => {
    modelHelpDialog.close();
  });
  modelHelpDialog.addEventListener('click', (event: MouseEvent) => {
    if (event.target !== modelHelpDialog) {
      return;
    }
    if (event.clientX === 0 && event.clientY === 0) {
      return;
    }
    const rect = modelHelpDialog.getBoundingClientRect();
    const isOutside =
      event.clientX < rect.left ||
      event.clientX > rect.right ||
      event.clientY < rect.top ||
      event.clientY > rect.bottom;
    if (isOutside) {
      modelHelpDialog.close();
    }
  });

  let wasmModule: MecariWasmModule | null = null;
  let engine: WasmMecariEngine | null = null;
  let alignmentProvider: RubyAlignmentProvider | null = null;
  let activeAnalysisRawInput = '';
  let activeNormalizationEdits: WasmIcuEdits | null = null;
  let pronAlignerLoadPromise: Promise<void> | null = null;
  interface InFlightModelLoad {
    readonly modelId: string;
    readonly controller: AbortController;
    readonly promise: Promise<void>;
  }
  let activeModelLoad: InFlightModelLoad | null = null;
  let requestSequence = 0;

  const abortSupersededModelLoad = (keepModelId: string | null): void => {
    if (activeModelLoad !== null && activeModelLoad.modelId !== keepModelId) {
      const superseded = activeModelLoad;
      activeModelLoad = null;
      superseded.controller.abort();
    }
  };

  const createModelProgress = (
    targetModelId: string,
    signal: AbortSignal,
  ): ProgressPresenter => ({
    show(message: string, fraction: number | null): void {
      if (!signal.aborted && getSelectedModelId(form) === targetModelId) {
        progress.show(message, fraction);
      }
    },
    setReady(targetSpec: ModelSpec): void {
      if (!signal.aborted && getSelectedModelId(form) === targetModelId) {
        progress.setReady(targetSpec);
      }
    },
  });

  const ensurePronAlignerLoaded = (
    wasm: MecariWasmModule,
    eng: WasmMecariEngine,
  ): Promise<void> => {
    if (eng.hasPronAligner()) {
      return Promise.resolve();
    }
    if (pronAlignerLoadPromise !== null) {
      return pronAlignerLoadPromise;
    }
    const alignerProgress: ProgressPresenter = {
      show(message: string, fraction: number | null): void {
        if (!eng.hasPronAligner()) {
          progress.show(message, fraction);
        }
      },
      setReady(targetSpec: ModelSpec): void {
        progress.setReady(targetSpec);
      },
    };
    pronAlignerLoadPromise = (async () => {
      let buffer: WasmAlignedByteBuffer | null = null;
      let cacheDone: Promise<void> = Promise.resolve();
      let opened = false;
      try {
        const asset = await openAssetResponse(PRON_ALIGNER_FILENAME);
        opened = true;
        cacheDone = asset.cacheDone;
        buffer = await readResponseToAlignedBuffer(
          wasm,
          asset.response,
          PRON_ALIGNER_FILENAME,
          alignerProgress,
          asset.fromCache,
        );
        await cacheDone;
        checkWasmStatus(
          eng.loadPronAlignerFromBuffer(buffer),
          `Loading ${PRON_ALIGNER_FILENAME}`,
        );
      } catch (err: unknown) {
        if (opened && !isAbortError(err)) {
          await cacheDone.catch(() => {});
          await deleteCachedAsset(PRON_ALIGNER_FILENAME);
        }
        throw err;
      } finally {
        if (buffer !== null) {
          buffer.delete();
        }
        pronAlignerLoadPromise = null;
      }
    })();
    return pronAlignerLoadPromise;
  };

  const ensureModelLoaded = (
    wasm: MecariWasmModule,
    eng: WasmMecariEngine,
    spec: ModelSpec,
  ): Promise<void> => {
    if (eng.hasModel(spec.id)) {
      abortSupersededModelLoad(null);
      return Promise.resolve();
    }
    if (activeModelLoad !== null && activeModelLoad.modelId === spec.id) {
      return activeModelLoad.promise;
    }
    abortSupersededModelLoad(spec.id);
    const controller = new AbortController();
    const signal = controller.signal;
    const scopedProgress = createModelProgress(spec.id, signal);
    scopedProgress.show(`Loading ${spec.label}…`, null);
    const loadPromise = (async () => {
      let buffer: WasmAlignedByteBuffer | null = null;
      let cacheDone: Promise<void> = Promise.resolve();
      let opened = false;
      try {
        const asset = await openAssetResponse(spec.filename, signal);
        opened = true;
        cacheDone = asset.cacheDone;
        if (signal.aborted) {
          await asset.response.body?.cancel().catch(() => {});
          throw createAbortError();
        }
        buffer = await readResponseToAlignedBuffer(
          wasm,
          asset.response,
          spec.filename,
          scopedProgress,
          asset.fromCache,
          signal,
        );
        if (signal.aborted) {
          throw createAbortError();
        }
        await cacheDone;
        if (signal.aborted) {
          throw createAbortError();
        }
        scopedProgress.show(`Initializing ${spec.label}…`, 1);
        await new Promise<void>((resolve) => {
          let settled = false;
          let rafId = 0;
          const finish = (): void => {
            if (!settled) {
              settled = true;
              resolve();
            }
          };
          const timer = window.setTimeout(() => {
            window.cancelAnimationFrame(rafId);
            finish();
          }, 50);
          rafId = window.requestAnimationFrame(() => {
            window.clearTimeout(timer);
            finish();
          });
        });
        if (signal.aborted) {
          throw createAbortError();
        }
        checkWasmStatus(
          eng.loadModelFromBuffer(spec.id, buffer),
          `Initializing ${spec.filename}`,
        );
      } catch (err: unknown) {
        if (opened && !signal.aborted && !isAbortError(err)) {
          await cacheDone.catch(() => {});
          await deleteCachedAsset(spec.filename);
        }
        throw err;
      } finally {
        if (activeModelLoad?.controller === controller) {
          activeModelLoad = null;
        }
        if (buffer !== null) {
          buffer.delete();
        }
      }
    })();
    activeModelLoad = {modelId: spec.id, controller, promise: loadPromise};
    return loadPromise;
  };

  const clearOutputs = (): void => {
    latestInternalsData = null;
    internalsDomDirty = false;
    rubyOutput.clear();
    rubySection.classList.add('mecari-hidden');
    internalsBar.classList.add('mecari-hidden');
    internalsPanel.classList.add('mecari-hidden');
    normalizationOutput.replaceChildren();
    normalizationSection.classList.add('mecari-hidden');
    mcorpusWithAccentOutput.textContent = '';
    mcorpusWithAccentRow.classList.add('mecari-hidden');
    mcorpusWithoutAccentOutput.textContent = '';
    mcorpusWithoutAccentRow.classList.add('mecari-hidden');
    sentenceTextOutput.textContent = '';
    sentenceTextRow.classList.add('mecari-hidden');
    mcorpusOutputSection.classList.add('mecari-hidden');
    mecariLatticeEl.removeAttribute('data-lattice');
    latticeSection.classList.add('mecari-hidden');
    accentLatticeEl.removeAttribute('data-lattice');
    accentLatticeSection.classList.add('mecari-hidden');
  };

  type AssetProbeStatus = 'available' | 'missing' | 'unknown' | 'offline';

  interface ModelProbeResult {
    readonly availableModelIds: Set<string>;
    readonly missingModelIds: Set<string>;
    readonly offlineUnavailableModelIds: Set<string>;
    readonly offlineMode: boolean;
  }

  let pillsDisabledForOffline = false;

  const probeAvailableModels = async (): Promise<ModelProbeResult> => {
    const availableModelIds = new Set<string>();
    const missingModelIds = new Set<string>();
    const offlineUnavailableModelIds = new Set<string>();
    const cache = await openModelCache();
    let anyNetworkReachable = false;
    let anyHardNetworkFailure = false;
    let anyTimeoutOrServerError = false;

    const checkAsset = async (
      filename: string,
      isLoadedInEngine: boolean,
    ): Promise<AssetProbeStatus> => {
      if (isLoadedInEngine) {
        return 'available';
      }
      const url = resolveModelAssetUrl(filename);
      let isCached = false;
      if (cache !== null) {
        try {
          isCached = Boolean(await cache.match(url));
        } catch {
          // Ignore CacheStorage lookup errors while probing models.
        }
      }
      if (isOfflineForUrl(url)) {
        return isCached ? 'available' : 'offline';
      }
      try {
        const resp = await probeHeadResponse(url, true);
        if (resp.ok || resp.status === 405 || resp.status === 501) {
          anyNetworkReachable = true;
          return 'available';
        }
        if (
          resp.status >= 400 &&
          resp.status < 500 &&
          resp.status !== 408 &&
          resp.status !== 429
        ) {
          anyNetworkReachable = true;
          return 'missing';
        }
        anyTimeoutOrServerError = true;
        return isCached ? 'available' : 'unknown';
      } catch (err: unknown) {
        if (isAbortError(err)) {
          anyTimeoutOrServerError = true;
          return isCached ? 'available' : 'unknown';
        }
        anyHardNetworkFailure = true;
        return isCached ? 'available' : 'offline';
      }
    };

    const [pronAlignerStatus, modelChecks] = await Promise.all([
      checkAsset(
        PRON_ALIGNER_FILENAME,
        Boolean(engine && engine.hasPronAligner()),
      ),
      Promise.all(
        MODELS.map(async (candidate) => ({
          id: candidate.id,
          status: await checkAsset(
            candidate.filename,
            Boolean(engine && engine.hasModel(candidate.id)),
          ),
        })),
      ),
    ]);

    const explicitOffline = isOfflineForUrl(
      resolveModelAssetUrl(PRON_ALIGNER_FILENAME),
    );
    const offlineMode =
      explicitOffline ||
      (anyHardNetworkFailure &&
        !anyNetworkReachable &&
        !anyTimeoutOrServerError);

    if (offlineMode) {
      if (pronAlignerStatus === 'offline') {
        for (const {id} of modelChecks) {
          offlineUnavailableModelIds.add(id);
        }
      } else if (pronAlignerStatus === 'available') {
        for (const {id, status} of modelChecks) {
          if (status === 'available') {
            availableModelIds.add(id);
          } else {
            offlineUnavailableModelIds.add(id);
          }
        }
      }
    } else if (pronAlignerStatus !== 'missing') {
      for (const {id, status} of modelChecks) {
        if (status === 'available') {
          availableModelIds.add(id);
        } else if (status === 'missing') {
          missingModelIds.add(id);
        }
      }
    }
    return {
      availableModelIds,
      missingModelIds,
      offlineUnavailableModelIds,
      offlineMode,
    };
  };

  const applyAvailableModelPills = (probeResult: ModelProbeResult): void => {
    const {missingModelIds, offlineUnavailableModelIds, offlineMode} =
      probeResult;
    const radios = form.querySelectorAll<HTMLInputElement>(
      'input[type="radio"][name="model"]',
    );
    const hasAnyNonMissing = MODELS.some((m) => !missingModelIds.has(m.id));
    if (!offlineMode && !hasAnyNonMissing) {
      pillsDisabledForOffline = false;
      for (const radio of Array.from(radios)) {
        radio.disabled = false;
        const pillLabel = radio.closest('label');
        if (pillLabel) {
          pillLabel.title = '';
        }
      }
      return;
    }
    const currentModelId = getSelectedModelId(form);
    pillsDisabledForOffline = false;
    for (const radio of Array.from(radios)) {
      const isLoaded = Boolean(
        engine && engine.hasPronAligner() && engine.hasModel(radio.value),
      );
      const isOfflineUnavailable =
        !isLoaded && offlineUnavailableModelIds.has(radio.value);
      const isMissing = !isLoaded && missingModelIds.has(radio.value);
      const shouldDisable =
        isOfflineUnavailable || (isMissing && radio.value !== currentModelId);
      radio.disabled = shouldDisable;
      if (isOfflineUnavailable) {
        pillsDisabledForOffline = true;
      }
      const pillLabel = radio.closest('label');
      if (pillLabel) {
        if (isOfflineUnavailable) {
          pillLabel.title = 'Not cached for offline use';
        } else if (shouldDisable) {
          pillLabel.title = 'Unavailable in local ./models/ directory';
        } else {
          pillLabel.title = '';
        }
      }
    }
  };

  const runAnalysis = async (): Promise<void> => {
    updateToolbarControlsState();
    syncUrlFromForm(
      form,
      showSemioticsCheckbox,
      fineAlignCheckbox,
      showPitchCheckbox,
      showInternals,
    );

    const selectedModelId = getSelectedModelId(form);
    const selectedModel =
      MODELS.find((m) => m.id === selectedModelId) ?? MODELS[0];
    activeModelBadge.textContent = selectedModel.filename;
    const rawInput = inputTextArea.value;
    lastHandledInputValue = rawInput;

    if (wasmModule === null || engine === null || alignmentProvider === null) {
      return;
    }
    const seq = ++requestSequence;
    clearError();
    if (
      latestInternalsData !== null &&
      latestInternalsData.modelId !== selectedModel.id
    ) {
      clearOutputs();
    }
    const needsModel = !engine.hasModel(selectedModel.id);
    abortSupersededModelLoad(needsModel ? selectedModel.id : null);

    if (rawInput.trim().length === 0) {
      const hasActiveLoad =
        pronAlignerLoadPromise !== null ||
        activeModelLoad?.modelId === selectedModel.id;
      if (!hasActiveLoad) {
        progress.setReady(selectedModel);
      }
      clearOutputs();
      return;
    }

    if (!engine.hasPronAligner()) {
      if (pronAlignerLoadPromise === null) {
        progress.show(`Loading ${PRON_ALIGNER_FILENAME}…`, null);
      }
    } else if (needsModel && activeModelLoad?.modelId !== selectedModel.id) {
      progress.show(`Loading ${selectedModel.label}…`, null);
    }

    try {
      await ensurePronAlignerLoaded(wasmModule, engine);
      if (seq !== requestSequence) {
        return;
      }
      await ensureModelLoaded(wasmModule, engine, selectedModel);
      if (seq !== requestSequence) {
        return;
      }
      progress.setReady(selectedModel);

      const isMcorpus = mcorpusCheckbox.checked;
      const statusOrRes = engine.analyze(selectedModel.id, rawInput, isMcorpus);
      try {
        if (!statusOrRes.ok) {
          const status = statusOrRes.status;
          try {
            showError(`Analysis failed: ${status.message}`);
          } finally {
            status.delete();
          }
          clearOutputs();
          return;
        }

        const analysisResult = statusOrRes.value;
        try {
          const sourceText = analysisResult.sourceText;
          const normalizedText = analysisResult.normalizedText;
          const hasNormalizationChanges = Boolean(
            analysisResult.hasNormalizationChanges,
          );
          const hasPitchAccent = Boolean(analysisResult.hasPitchAccent);
          const trailingWhitespace = analysisResult.trailingWhitespace;
          const sentenceText = analysisResult.sentenceText;
          const mcorpusWithAccent = analysisResult.mcorpusWithAccent;
          const mcorpusWithoutAccent = analysisResult.mcorpusWithoutAccent;
          const latticeJson = analysisResult.latticeJson;
          const accentLatticeJson = analysisResult.accentLatticeJson;

          setPitchControlVisibility(hasPitchAccent);

          const vecTokens = analysisResult.tokens;
          let tokens: RubyToken[] = [];
          try {
            tokens = extractJsTokens(vecTokens);
          } finally {
            vecTokens.delete();
          }

          if (tokens.length === 0) {
            clearOutputs();
            return;
          }

          const edits = hasNormalizationChanges
            ? analysisResult.normalizationEdits
            : null;
          let editSpans: NormalizationEditSpan[] = [];
          let changeCount = 0;
          activeAnalysisRawInput = sourceText;
          activeNormalizationEdits = edits;
          try {
            // Section 1: Annotated <mecari-ruby> output displaying sourceText.
            const rubyConfig = readRubyRenderConfig(
              form,
              showSemioticsCheckbox.checked,
              fineAlignCheckbox.checked,
              showPitchCheckbox.checked,
              hasPitchAccent,
            );
            rubyOutput.render(
              tokens,
              rubyConfig,
              alignmentProvider,
              trailingWhitespace,
            );
            rubySection.classList.remove('mecari-hidden');

            if (hasNormalizationChanges && edits !== null) {
              const extracted = extractNormalizationEditSpans(edits, showError);
              editSpans = extracted.spans;
              changeCount = extracted.changeCount;
            }
          } finally {
            activeNormalizationEdits = null;
            if (edits !== null) {
              edits.delete();
            }
          }

          // Cache internals & render lazily only when internals are expanded.
          latestInternalsData = {
            modelId: selectedModel.id,
            isMcorpus,
            sourceText,
            normalizedText,
            hasNormalizationChanges,
            editSpans,
            changeCount,
            hasPitchAccent,
            sentenceText,
            mcorpusWithAccent,
            mcorpusWithoutAccent,
            latticeJson,
            accentLatticeJson,
          };
          internalsDomDirty = true;
          applyInternalsVisibility();
        } finally {
          analysisResult.delete();
        }
      } finally {
        statusOrRes.delete();
      }
    } catch (err: unknown) {
      if (seq === requestSequence && !isAbortError(err)) {
        clearOutputs();
        progress.setReady(selectedModel);
        showError(err instanceof Error ? err.message : String(err));
      }
    } finally {
      if (seq !== requestSequence && inputTextArea.value.trim().length === 0) {
        const activeId = getSelectedModelId(form);
        const hasActiveLoad =
          pronAlignerLoadPromise !== null ||
          activeModelLoad?.modelId === activeId;
        if (!hasActiveLoad) {
          const activeSpec = MODELS.find((m) => m.id === activeId) ?? MODELS[0];
          progress.setReady(activeSpec);
        }
      }
    }
  };

  clearInputBtn.addEventListener('click', () => {
    inputTextArea.value = '';
    void runAnalysis();
    inputTextArea.focus();
  });

  mcorpusHelperBar.addEventListener('click', (event: MouseEvent) => {
    const target = event.target;
    if (!(target instanceof Element)) {
      return;
    }
    const chip = target.closest<HTMLButtonElement>('[data-mcorpus-example]');
    const example = chip?.dataset['mcorpusExample'];
    if (example === undefined) {
      return;
    }
    mcorpusCheckbox.checked = true;
    inputTextArea.value = example;
    void runAnalysis();
    inputTextArea.focus();
  });

  inputTextArea.addEventListener('input', () => {
    void runAnalysis();
  });

  form.addEventListener('change', (event: Event) => {
    if (
      event.target === inputTextArea &&
      inputTextArea.value === lastHandledInputValue
    ) {
      return;
    }
    if (
      event.target instanceof HTMLInputElement &&
      event.target.name === 'model'
    ) {
      hasExplicitModelSelection = true;
    }
    void runAnalysis();
  });

  form.addEventListener('submit', (event: Event) => {
    event.preventDefault();
    void runAnalysis();
  });

  window.addEventListener('popstate', () => {
    equivalencesExpanded = false;
    const poppedState = populateFormFromUrl(
      form,
      mcorpusCheckbox,
      showSemioticsCheckbox,
      fineAlignCheckbox,
      showPitchCheckbox,
      () => {
        equivalencesExpanded = true;
      },
    );
    showInternals = poppedState.showInternals;
    hasExplicitModelSelection = new URLSearchParams(window.location.search).has(
      'model',
    );
    const selectedModelId = getSelectedModelId(form);
    setSelectedModelId(form, selectedModelId);
    void runAnalysis();
  });

  try {
    progress.show('Loading Mecari WebAssembly runtime…', null);
    const offlineAtStartup = isOfflineForUrl(
      resolveModelAssetUrl(PRON_ALIGNER_FILENAME),
    );
    const [loadedWasm, startupOfflineProbe] = await Promise.all([
      loadMecariWasm(),
      offlineAtStartup ? probeAvailableModels() : Promise.resolve(null),
    ]);
    wasmModule = loadedWasm;
    engine = new wasmModule.MecariWebDemoEngine();
    alignmentProvider = createWasmRubyAlignmentProvider(
      wasmModule,
      engine,
      () => ({
        rawInput: activeAnalysisRawInput,
        normalizationEdits: activeNormalizationEdits,
      }),
    );

    const selectFallbackModelIfUnavailable = (
      probeResult: ModelProbeResult,
    ): boolean => {
      const currentModelId = getSelectedModelId(form);
      const currentUnavailable =
        probeResult.missingModelIds.has(currentModelId) ||
        probeResult.offlineUnavailableModelIds.has(currentModelId);
      if (
        !hasExplicitModelSelection &&
        currentUnavailable &&
        probeResult.availableModelIds.size > 0
      ) {
        const firstAvailable = MODELS.find((m) =>
          probeResult.availableModelIds.has(m.id),
        );
        if (firstAvailable !== undefined) {
          setSelectedModelId(form, firstAvailable.id);
          activeModelBadge.textContent = firstAvailable.filename;
          return true;
        }
      }
      return false;
    };

    if (startupOfflineProbe !== null) {
      selectFallbackModelIfUnavailable(startupOfflineProbe);
      applyAvailableModelPills(startupOfflineProbe);
    }

    let probeSequence = 0;
    const refreshAvailableModelPills = (retryIfUnloaded: boolean): void => {
      const probeSeq = ++probeSequence;
      recentHeadResponses.clear();
      modelNetworkFallbackUntilMs = 0;
      void probeAvailableModels().then((result) => {
        if (probeSeq !== probeSequence) {
          return;
        }
        applyAvailableModelPills(result);
        if (
          retryIfUnloaded &&
          !result.offlineMode &&
          engine !== null &&
          inputTextArea.value.trim().length > 0
        ) {
          const selectedId = getSelectedModelId(form);
          const selectedAvailable =
            !result.missingModelIds.has(selectedId) &&
            !result.offlineUnavailableModelIds.has(selectedId);
          if (
            selectedAvailable &&
            (!engine.hasPronAligner() || !engine.hasModel(selectedId))
          ) {
            void runAnalysis();
          }
        }
      });
    };
    onLiveAssetNetworkSuccess = (): void => {
      if (pillsDisabledForOffline) {
        refreshAvailableModelPills(false);
      }
    };
    window.addEventListener('online', () => {
      refreshAvailableModelPills(true);
      const selectedId = getSelectedModelId(form);
      if (
        modelsVersionBadge.textContent === '' ||
        !engine?.hasModel(selectedId)
      ) {
        void fetchModelsVersionLabel().then((version) => {
          if (version !== null) {
            updateModelsVersionBadge(version);
          }
        });
      }
    });
    window.addEventListener('offline', () => {
      refreshAvailableModelPills(false);
    });

    const attachCopyButton = (
      button: HTMLButtonElement,
      copyAction: () => Promise<void>,
      errorContext: string,
    ): void => {
      let timer: number | null = null;
      button.addEventListener('click', () => {
        void (async () => {
          try {
            await copyAction();
            if (timer !== null) {
              window.clearTimeout(timer);
            }
            button.textContent = 'Copied!';
            button.classList.add('is-copied');
            timer = window.setTimeout(() => {
              button.textContent = 'Copy';
              button.classList.remove('is-copied');
              timer = null;
            }, 1500);
          } catch (err: unknown) {
            showError(
              `Failed to copy ${errorContext}: ${
                err instanceof Error ? err.message : String(err)
              }`,
            );
          }
        })();
      });
    };

    attachCopyButton(
      copyRubyBtn,
      () => copyRubyToClipboard(rubyOutput),
      'output',
    );
    attachCopyButton(
      copyMcorpusAccentBtn,
      () => copyTextToClipboard(mcorpusWithAccentOutput.textContent ?? ''),
      'mcorpus output',
    );
    attachCopyButton(
      copyMcorpusNoAccentBtn,
      () => copyTextToClipboard(mcorpusWithoutAccentOutput.textContent ?? ''),
      'mcorpus output',
    );
    attachCopyButton(
      copySentenceTextBtn,
      () => copyTextToClipboard(sentenceTextOutput.textContent ?? ''),
      'sentence text',
    );

    equivToggleBtn.addEventListener('click', () => {
      equivalencesExpanded = !equivalencesExpanded;
      updateToolbarControlsState();
    });

    internalsToggleBtn.addEventListener('click', () => {
      showInternals = !showInternals;
      applyInternalsVisibility();
      syncUrlFromForm(
        form,
        showSemioticsCheckbox,
        fineAlignCheckbox,
        showPitchCheckbox,
        showInternals,
      );
    });

    rubyToolbar.addEventListener('change', () => {
      void runAnalysis();
    });

    await runAnalysis();

    // Defer non-critical background fetches (service worker precache, version
    // badge, and probing other models) until after the initial model loads so
    // they do not contend with startup on high-latency hosts.
    if (startupOfflineProbe === null) {
      const selectedModelId = getSelectedModelId(form);
      const hasInFlightLoad =
        pronAlignerLoadPromise !== null || activeModelLoad !== null;
      const initialLoadFailed =
        !hasInFlightLoad &&
        inputTextArea.value.trim().length > 0 &&
        (!engine.hasPronAligner() || !engine.hasModel(selectedModelId));
      if (initialLoadFailed && !hasExplicitModelSelection) {
        const probeSeq = ++probeSequence;
        const fallbackProbe = await probeAvailableModels();
        if (probeSeq === probeSequence) {
          const switched = selectFallbackModelIfUnavailable(fallbackProbe);
          applyAvailableModelPills(fallbackProbe);
          if (switched) {
            await runAnalysis();
          }
        }
      } else {
        const probeSeq = ++probeSequence;
        void probeAvailableModels().then((result) => {
          if (probeSeq !== probeSequence) {
            return;
          }
          applyAvailableModelPills(result);
        });
      }
    }
    void fetchModelsVersionLabel().then((version) => {
      if (version !== null) {
        updateModelsVersionBadge(version);
      }
    });
    registerServiceWorker();
  } catch (err: unknown) {
    alignmentProvider = null;
    loadingStatusText.textContent = '';
    loadingStatusDot.classList.remove('is-loading');
    progressBar.classList.remove('is-active');
    showError(
      `Failed to initialize Mecari WebAssembly demo: ${
        err instanceof Error ? err.message : String(err)
      }`,
    );
  }
});
