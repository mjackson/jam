function inspectUrl(raw: string): string {
  const u = new URL(raw);
  const a = u.searchParams.get("a") ?? "";
  const b = u.searchParams.get("b") ?? "";
  return u.pathname + "|" + a + "|" + b;
}

function inspectHeaders(seed: string): string {
  const h = new Headers({ "x-seed": seed });
  h.append("x-seed", "two");
  h.set("x-flag", "on");
  const hasFlag = h.has("X-FLAG");
  h.delete("x-flag");
  return (h.get("x-seed") ?? "") + "|" + String(hasFlag) + "|" + String(h.has("x-flag"));
}

function inspectResponse(body: string, status: number): string {
  const r = new Response(body, {
    status,
    headers: { "x-local": "yes", "content-type": "text/plain" },
  });
  return String(r.status) + "|" + String(r.ok) + "|" + (r.headers.get("x-local") ?? "");
}

function inspectCollections(n: number): number {
  const m = new Map<string, number>();
  const s = new Set<number>();
  for (let i = 0; i < n; i++) {
    const k = "k" + String(i % 5);
    m.set(k, (m.get(k) ?? 0) + i);
    s.add(i % 4);
  }
  let sum = 0;
  m.forEach((v) => {
    sum += v;
  });
  return sum + m.size * 100 + s.size * 10;
}

function runNonAsyncWebCollections(): string {
  const statuses = [200, 201, 404, 500];
  const urlOuts: string[] = [];
  const hdrOuts: string[] = [];
  const resOuts: string[] = [];
  let colSum = 0;
  for (let i = 0; i < statuses.length; i++) {
    urlOuts.push(inspectUrl("https://example.com/item/" + String(i) + "?a=" + String(i) + "&b=ok"));
    hdrOuts.push(inspectHeaders("s" + String(i)));
    resOuts.push(inspectResponse("ok", statuses[i]));
    colSum += inspectCollections(10 + i);
  }
  return JSON.stringify({ urlOuts, hdrOuts, resOuts, colSum });
}

export default {
  async fetch(_req: Request): Promise<Response> {
    return new Response(runNonAsyncWebCollections(), {
      headers: { "content-type": "application/json" },
    });
  },
};
