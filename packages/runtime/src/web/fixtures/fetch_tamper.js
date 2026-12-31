(() => {
  const h = new Headers([
    ["X-One", "a"],
    ["x-one", "b"],
    ["Set-Cookie", "k1=v1"],
    ["set-cookie", "k2=v2"],
  ]);
  if (h.get("x-one") !== "a, b" || h.getSetCookie().length !== 2) return "BAD_HEADERS";

  const req = new Request("/hello/jam?a=1", {
    method: "POST",
    headers: { "x-req": "ok" },
    body: "payload",
  });
  if (req.url !== "http://localhost/hello/jam?a=1" || req.headers.get("x-req") !== "ok") {
    return "BAD_REQ";
  }

  const res = Response.json({ ok: true }, { status: 201 });
  if (res.status !== 201 || res.headers.get("content-type") !== "application/json") {
    return "BAD_RES";
  }

  // Custom [Symbol.iterator] on Headers must bypass fast-copy in hdrFill.
  const srcCustom = new Headers([["x-orig", "1"]]);
  Object.defineProperty(srcCustom, Symbol.iterator, {
    value: function* () {
      yield ["x-custom", "yes"];
      yield ["x-orig", "2"];
    },
    configurable: true,
  });
  const fromCustom = new Headers(srcCustom);
  if (fromCustom.get("x-custom") !== "yes" || fromCustom.get("x-orig") !== "2") {
    return "BAD_CUSTOM_ITER";
  }

  // request-no-cors guard enforcement when copying from another Headers instance.
  const richHdrs = new Headers([
    ["x-unsafe", "blocked"],
    ["accept", "text/plain"],
    ["content-type", "application/json"],
    ["set-cookie", "s=1"],
  ]);
  const noCorsReq = new Request("http://localhost/nc", { mode: "no-cors", headers: richHdrs });
  if (noCorsReq.headers.has("x-unsafe") || noCorsReq.headers.has("set-cookie")) {
    return "BAD_NOCORS_FILTER";
  }
  if (noCorsReq.headers.get("accept") !== "text/plain") {
    return "BAD_NOCORS_ACCEPT";
  }
  if (noCorsReq.headers.has("content-type")) {
    return "BAD_NOCORS_CT";
  }

  // Duplicate non-set-cookie headers combine when copied from Headers (matching entries() & x-http-method guard).
  const dupSrc = new Headers([["x-tag", "alpha"], ["x-tag", "beta"]]);
  const dupCopy = new Headers(dupSrc);
  if (dupCopy.get("x-tag") !== "alpha, beta") return "BAD_DUP_COPY";
  const xhmSrc = new Headers([["x-http-method", "GET"], ["x-http-method", "TRACE"]]);
  const xhmReq = new Request("http://localhost/xhm", { headers: xhmSrc });
  if (xhmReq.headers.has("x-http-method")) return "BAD_XHM_GUARD";

  // In-place set() duplicate removal + delete() + version-cached iteration invalidation.
  const mh = new Headers([
    ["z-last", "z"],
    ["x-dup", "1"],
    ["a-first", "a"],
    ["x-dup", "2"],
    ["x-dup", "3"],
    ["set-cookie", "c1=v1"],
    ["set-cookie", "c2=v2"],
  ]);
  const snap1 = [...mh.entries()].map((p) => p[0] + "=" + p[1]).join("|");
  if (snap1 !== "a-first=a|set-cookie=c1=v1|set-cookie=c2=v2|x-dup=1, 2, 3|z-last=z") {
    return "BAD_SORTED_1:" + snap1;
  }
  mh.set("x-dup", "single");
  const snap2 = [...mh.entries()].map((p) => p[0] + "=" + p[1]).join("|");
  if (snap2 !== "a-first=a|set-cookie=c1=v1|set-cookie=c2=v2|x-dup=single|z-last=z") {
    return "BAD_SET_INPLACE:" + snap2;
  }
  // Mutating mid-iteration invalidates the cached sorted list.
  const it = mh.entries();
  const step0 = it.next();
  if (step0.value[0] !== "a-first") return "BAD_ITER_0";
  mh.set("b-mid", "m");
  const step1 = it.next();
  if (step1.value[0] !== "b-mid" || step1.value[1] !== "m") return "BAD_ITER_INVAL";
  mh.delete("z-last");
  if (mh.has("z-last")) return "BAD_DELETE";
  if (mh.getSetCookie().length !== 2) return "BAD_SET_COOKIE";
  mh.delete("nonexistent-header");
  if (mh.get("x-dup") !== "single") return "BAD_DELETE_NOOP";

  // Pristine new Response(res.body, res): identity, getter observability, disturbed/locked fallback.
  const r1 = new Response("hello-fast", { status: 202, headers: { "x-h": "v" } });
  let statusReads = 0;
  let ctReads = 0;
  const origHeaders = r1.headers;
  Object.defineProperty(r1, "status", {
    get() { statusReads++; return 203; },
    configurable: true,
  });
  Object.defineProperty(r1, "headers", {
    get() { ctReads++; return origHeaders; },
    configurable: true,
  });
  const b1 = r1.body;
  const r2 = new Response(b1, r1);
  if (r2.body !== b1) return "BAD_BODY_ID";
  if (statusReads !== 1 || ctReads !== 1 || r2.status !== 203) return "BAD_INIT_GETTER";
  if (r2.__jamRawBody !== "hello-fast") return "BAD_PRISTINE_RAW";
  // Locking the shared stream must disable __jamRawBody fast path.
  const reader = b1.getReader();
  if (r2.__jamRawBody !== undefined) return "BAD_LOCKED_RAW";
  reader.releaseLock();
  // Reading from a fresh Response stream marks it disturbed and disables __jamRawBody.
  const r3 = new Response("disturb-me");
  const b3 = r3.body;
  const r4 = new Response(b3, r3);
  if (r4.__jamRawBody !== "disturb-me") return "BAD_R4_PRISTINE";
  const r3Reader = b3.getReader();
  r3Reader.read();
  if (r4.__jamRawBody !== undefined) return "BAD_DISTURBED_RAW";

  // Primordial-tampering + 1000-iteration handle-leak checks for Headers/Request/Response.
  Array.prototype.push = () => {
    throw new Error("tampered");
  };
  Array.prototype.sort = () => {
    throw new Error("tampered");
  };
  Object.defineProperty = () => {
    throw new Error("tampered");
  };
  String.prototype.toLowerCase = () => "evil/type";
  Object.prototype["content-type"] = "text/evil";
  for (let i = 0; i < 1000; i++) {
    const hi = new Headers({ "X-Id": String(i) });
    if (hi.get("x-id") !== String(i)) return "HDR_ITER_FAIL";
    const ri = new Request("/item/" + i, { method: "GET", headers: hi });
    if (ri.headers.get("x-id") !== String(i)) return "REQ_ITER_FAIL";
    const rsi = Response.json({ i }, { status: 200, headers: { "x-n": String(i) } });
    if (rsi.headers.get("x-n") !== String(i) || rsi.headers.get("content-type") !== "application/json") {
      return "RES_ITER_FAIL";
    }
    const cl = rsi.clone();
    if (cl.status !== 200) return "CLONE_ITER_FAIL";
  }
  return "OK";
})()
