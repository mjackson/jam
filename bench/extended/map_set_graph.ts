export interface MicroResult {
  micro: string;
  iters: number;
  checksum: number;
  elapsedMs: number;
}

const DEFAULT_ITERS = 3;
const NODE_COUNT = 2500;

interface GraphNode {
  id: number;
  key: string;
  weight: number;
  group: number;
  edges: number[];
}

interface GraphFixture {
  nodes: GraphNode[];
  byKey: Map<string, GraphNode>;
  weights: Record<string, number>;
  inDegree: Int32Array;
}

function buildSurvivingGraph(count: number): GraphFixture {
  const nodes: GraphNode[] = new Array(count);
  const byKey = new Map<string, GraphNode>();
  const weights: Record<string, number> = {};
  const inDegree = new Int32Array(count);

  let rng = 0x12345678;
  for (let i = 0; i < count; i += 1) {
    rng = (Math.imul(rng, 1664525) + 1013904223) >>> 0;
    const key = `n${i}`;
    const weight = ((rng >>> 8) & 63) + 1;
    const edges: number[] = [];
    if (i + 1 < count) {
      const span = count - 1 - i;
      const e1 = i + 1 + ((rng >>> 16) % Math.min(span, 17));
      edges.push(e1);
      inDegree[e1] += 1;
      if (span > 3) {
        const e2 = i + 1 + (((rng >>> 4) + 7) % Math.min(span, 43));
        if (e2 !== e1) {
          edges.push(e2);
          inDegree[e2] += 1;
        }
      }
      if ((i & 3) === 0 && span > 11) {
        const e3 = i + 1 + (((rng >>> 11) + 23) % Math.min(span, 127));
        if (e3 !== edges[0] && (edges.length < 2 || e3 !== edges[1])) {
          edges.push(e3);
          inDegree[e3] += 1;
        }
      }
    }
    const node: GraphNode = {
      id: i,
      key,
      weight,
      group: i & 15,
      edges,
    };
    nodes[i] = node;
    byKey.set(key, node);
    weights[key] = weight;
  }

  return { nodes, byKey, weights, inDegree };
}

function bfsReachability(fixture: GraphFixture, startId: number): number {
  const visited = new Set<number>();
  const queue: number[] = [startId];
  visited.add(startId);
  let head = 0;
  let score = 0;
  while (head < queue.length) {
    const id = queue[head];
    head += 1;
    const node = fixture.nodes[id];
    const lookupWeight = fixture.weights[node.key] ?? 0;
    const mapped = fixture.byKey.get(node.key);
    const w = mapped !== undefined ? mapped.weight + lookupWeight : lookupWeight;
    score = (score + Math.imul(w, (id & 31) + 1)) | 0;
    const edges = node.edges;
    for (let i = 0; i < edges.length; i += 1) {
      const next = edges[i];
      if (!visited.has(next)) {
        visited.add(next);
        queue.push(next);
      }
    }
  }
  return (Math.imul(visited.size, 31) ^ score) >>> 0;
}

function topoAndMemo(fixture: GraphFixture, offset: number): number {
  const count = fixture.nodes.length;
  const deg = new Int32Array(fixture.inDegree);
  const ready: number[] = [];
  for (let i = 0; i < count; i += 1) {
    if (deg[i] === 0) {
      ready.push(i);
    }
  }

  const order: number[] = [];
  let head = 0;
  while (head < ready.length) {
    const u = ready[head];
    head += 1;
    order.push(u);
    const edges = fixture.nodes[u].edges;
    for (let i = 0; i < edges.length; i += 1) {
      const v = edges[i];
      deg[v] -= 1;
      if (deg[v] === 0) {
        ready.push(v);
      }
    }
  }

  // Memoized longest-path weight accumulation in reverse topological order.
  const memo = new Map<number, number>();
  for (let i = order.length - 1; i >= 0; i -= 1) {
    const u = order[i];
    const node = fixture.nodes[u];
    let best = 0;
    const edges = node.edges;
    for (let j = 0; j < edges.length; j += 1) {
      const cand = memo.get(edges[j]) ?? 0;
      if (cand > best) {
        best = cand;
      }
    }
    const bonus = fixture.weights[node.key] + ((u + offset) & 7);
    memo.set(u, (node.weight + bonus + best) | 0);
  }

  let acc = order.length | 0;
  for (let i = offset & 7; i < count; i += 19) {
    const v = memo.get(i) ?? 0;
    acc = Math.imul(acc ^ v, 16777619) | 0;
  }
  return acc >>> 0;
}

function runMapSetGraph(iters: number): number {
  // Keep a surviving 2,500-node object graph + Map + Record live across all iterations.
  const fixture = buildSurvivingGraph(NODE_COUNT);
  let checksum = 2166136261;
  for (let i = 0; i < iters; i += 1) {
    const start = (i * 173) % 500;
    const bfsHash = bfsReachability(fixture, start);
    const topoHash = topoAndMemo(fixture, i);
    checksum = Math.imul(checksum ^ bfsHash, 16777619) >>> 0;
    checksum = Math.imul(checksum ^ topoHash, 16777619) >>> 0;
  }
  return checksum >>> 0;
}

function parseIters(urlStr: string): number {
  const u = new URL(urlStr, "http://127.0.0.1");
  const raw = u.searchParams.get("iters");
  if (raw === null) return DEFAULT_ITERS;
  const n = Number(raw);
  if (!Number.isFinite(n) || n < 1) return DEFAULT_ITERS;
  return Math.min(Math.floor(n), 10_000);
}

export function runMicro(iters: number): MicroResult {
  const t0 = performance.now();
  const checksum = runMapSetGraph(iters);
  const elapsedMs = performance.now() - t0;
  return { micro: "map_set_graph", iters, checksum, elapsedMs };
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
