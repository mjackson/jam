const cfg = new Proxy(
  { service: "js-heavy" },
  {
    get(target, key) {
      return Reflect.get(target, key);
    },
  },
);

function toHex(buf: ArrayBuffer): string {
  const bytes = new Uint8Array(buf);
  let out = "";
  for (let i = 0; i < bytes.length; i += 1) {
    out += bytes[i].toString(16).padStart(2, "0");
  }
  return out;
}

async function readAll(stream: ReadableStream<Uint8Array>): Promise<Uint8Array> {
  const reader = stream.getReader();
  const chunks: Uint8Array[] = [];
  let total = 0;
  while (true) {
    const step = await reader.read();
    if (step.done) break;
    chunks.push(step.value);
    total += step.value.byteLength;
  }
  const merged = new Uint8Array(total);
  let offset = 0;
  for (let i = 0; i < chunks.length; i += 1) {
    merged.set(chunks[i], offset);
    offset += chunks[i].byteLength;
  }
  return merged;
}

function bytesStream(data: Uint8Array): ReadableStream<Uint8Array> {
  return new ReadableStream<Uint8Array>({
    start(controller) {
      controller.enqueue(data);
      controller.close();
    },
  });
}

export default {
  async fetch(req: Request): Promise<Response> {
    const u = new URL(req.url, "http://localhost");
    const msg = u.searchParams.get("msg") ?? "jam-bench";
    const raw = new TextEncoder().encode(msg);
    const digest = await crypto.subtle.digest("SHA-256", raw);
    const compressed = await readAll(
      bytesStream(raw).pipeThrough(new CompressionStream("gzip")),
    );
    if (compressed.byteLength === 0) {
      throw new Error("compressed payload was empty");
    }
    const inflated = await readAll(
      bytesStream(compressed).pipeThrough(new DecompressionStream("gzip")),
    );
    const roundtrip = new TextDecoder().decode(inflated);
    const body = JSON.stringify({
      service: cfg.service,
      len: raw.byteLength,
      sha256: toHex(digest),
      roundtrip,
    });
    return new Response(body, {
      status: 200,
      headers: { "content-type": "application/json; charset=utf-8" },
    });
  },
};
