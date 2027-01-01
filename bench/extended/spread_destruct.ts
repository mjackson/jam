export interface MicroResult {
  micro: string;
  iters: number;
  checksum: number;
  elapsedMs: number;
}

const DEFAULT_ITERS = 1000;

interface MetaState {
  tag: string;
  flags: number;
  epoch: number;
}

interface ReducerState {
  revision: number;
  score: number;
  items: number[];
  meta: MetaState;
}

interface StatePatch {
  delta?: number;
  push?: number;
  tag?: string;
  flagBit?: number;
}

function reduceState(
  state: ReducerState,
  factor = 3,
  ...patches: StatePatch[]
): ReducerState {
  let current = state;
  for (let i = 0; i < patches.length; i += 1) {
    const {
      delta = 1,
      push,
      tag = current.meta.tag,
      flagBit = 0,
    } = patches[i];
    const {
      revision,
      score,
      items,
      meta: { flags, epoch },
    } = current;

    let nextItems = items;
    if (push !== undefined) {
      if (items.length >= 8) {
        const [, ...tail] = items;
        nextItems = [...tail, push];
      } else {
        nextItems = [...items, push];
      }
    }

    const nextMeta: MetaState = {
      ...current.meta,
      tag,
      flags: (flags ^ flagBit) & 0xff,
      epoch: epoch + 1,
    };

    current = {
      ...current,
      revision: revision + 1,
      score: (score + Math.imul(delta, factor)) | 0,
      items: nextItems,
      meta: nextMeta,
    };
  }
  return current;
}

class LedgerStore {
  #state: ReducerState;
  #digest: number;

  constructor(initial: ReducerState) {
    this.#state = { ...initial, items: [...initial.items], meta: { ...initial.meta } };
    this.#digest = 2166136261;
  }

  get revision(): number {
    return this.#state.revision;
  }

  get summary(): number {
    const {
      revision,
      score,
      items: [first = 0, second = 0, ...rest],
      meta: { flags, epoch, tag },
    } = this.#state;
    let acc = (revision ^ score ^ first ^ Math.imul(second, 5) ^ flags ^ epoch) | 0;
    for (let i = 0; i < rest.length; i += 1) {
      acc = (acc + Math.imul(rest[i], i + 3)) | 0;
    }
    acc = (acc + tag.charCodeAt(0) + tag.length) | 0;
    return acc >>> 0;
  }

  get digest(): number {
    return this.#digest >>> 0;
  }

  dispatch(factor = 3, ...patches: StatePatch[]): void {
    this.#state = reduceState(this.#state, factor, ...patches);
    const snap = this.summary;
    this.#digest = Math.imul(this.#digest ^ snap ^ this.revision, 16777619) >>> 0;
  }
}

const TAGS = ["alpha", "beta", "gamma", "delta"];

function runSpreadDestruct(iters: number): number {
  const store = new LedgerStore({
    revision: 0,
    score: 17,
    items: [1, 2, 3],
    meta: { tag: "init", flags: 0x05, epoch: 0 },
  });

  for (let i = 0; i < iters; i += 1) {
    const p1: StatePatch = {
      delta: (i & 15) + 1,
      push: ((i * 7) & 63) + 1,
      flagBit: 1 << (i & 7),
    };
    const p2: StatePatch = {
      delta: ((i * 3) & 7) - 2,
      tag: TAGS[i & 3],
    };
    const p3: StatePatch =
      (i & 1) === 0 ? { push: (i * 11) & 127 } : { flagBit: 0x55 };
    store.dispatch((i & 3) + 2, p1, p2, p3);
  }

  return (store.digest ^ store.summary ^ store.revision) >>> 0;
}

function parseIters(urlStr: string): number {
  const u = new URL(urlStr, "http://127.0.0.1");
  const raw = u.searchParams.get("iters");
  if (raw === null) return DEFAULT_ITERS;
  const n = Number(raw);
  if (!Number.isFinite(n) || n < 1) return DEFAULT_ITERS;
  return Math.min(Math.floor(n), 100_000);
}

export function runMicro(iters: number): MicroResult {
  const t0 = performance.now();
  const checksum = runSpreadDestruct(iters);
  const elapsedMs = performance.now() - t0;
  return { micro: "spread_destruct", iters, checksum, elapsedMs };
}

export default {
  async fetch(req: Request): Promise<Response> {
    const res = runMicro(parseIters(req.url));
    return new Response(JSON.stringify(res), {
      status: 200,
      headers: { "content-type": "application/json; charset=utf-8" },
    });
  },
};
