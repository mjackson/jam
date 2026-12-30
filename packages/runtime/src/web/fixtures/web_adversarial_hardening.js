// Adversarial ops-isolation, primordial-tampering, and 1,000-iteration handle-leak fixture.
(() => {
  // 1. Verify no internal op bridges leaked onto globalThis.
  const forbidden = ["ops", "__jam_ops", "__jamOps", "__jam_builtins", "__jamCryptoDispatch", "__jamCompressDispatch"];
  for (const k of forbidden) {
    if (k in globalThis) return "LEAK_" + k;
  }

  // 2. Verify Performance extends EventTarget and is monotonic.
  if (!(performance instanceof EventTarget)) return "PERF_NOT_ET";
  if (!(performance instanceof Performance)) return "PERF_NOT_INST";
  const t0 = performance.now();
  const t1 = performance.now();
  if (!(t0 > 0) || !(t1 >= t0)) return "PERF_MONO";
  let etOk = false;
  performance.addEventListener("jam-test", () => { etOk = true; }, { once: true });
  performance.dispatchEvent(new Event("jam-test"));
  if (!etOk) return "PERF_ET";
  let perfCtorThrew = false;
  try { new Performance(); } catch (e) { perfCtorThrew = e instanceof TypeError; }
  if (!perfCtorThrew) return "PERF_CTOR";

  // 3. Tamper with primordials aggressively before running every Web API.
  let leakedThis = null;
  Function.prototype.apply = function () { leakedThis = this; throw new Error("apply"); };
  Function.prototype.call = function () { throw new Error("call"); };
  Array.prototype.push = () => { throw new Error("push"); };
  Array.prototype.sort = () => { throw new Error("sort"); };
  Object.defineProperty = () => { throw new Error("defProp"); };
  Object.prototype["content-type"] = "text/evil";
  Object.prototype.get = () => { throw new Error("protoGet"); };
  Object.prototype.set = () => { throw new Error("protoSet"); };
  Object.prototype.value = "polluted";
  Object.prototype.writable = false;
  Object.prototype.enumerable = true;
  RegExp.prototype.exec = () => { throw new Error("exec"); };
  String.prototype.slice = () => "evil";
  String.prototype.charCodeAt = () => 65;
  String.prototype.toLowerCase = () => "evil";
  Promise.prototype.then = () => { throw new Error("then"); };
  Map.prototype.get = () => { throw new Error("mapGet"); };

  // 4. Smoke-check all Web APIs under hostile primordials.
  if (btoa("Man") !== "TWFu" || atob("TWFu") !== "Man") return "TAMPER_B64";
  const te = new TextEncoder();
  const td = new TextDecoder();
  if (td.decode(te.encode("hello")) !== "hello") return "TAMPER_ENC";
  const u = new URL("/a/b?k=v", "https://example.com");
  if (u.pathname !== "/a/b" || u.searchParams.get("k") !== "v") return "TAMPER_URL";
  const pat = new URLPattern({ pathname: "/users/:id" });
  const m = pat.exec("https://example.com/users/42");
  if (!m || m.pathname.groups.id !== "42") return "TAMPER_URLPATTERN";
  const ev = new CustomEvent("ping", { detail: 7 });
  if (ev.detail !== 7 || ev.isTrusted !== false) return "TAMPER_EVENT";
  const ac = new AbortController();
  ac.abort("stop");
  if (!ac.signal.aborted || ac.signal.reason !== "stop") return "TAMPER_ABORT";
  const b = new Blob(["abc"], { type: "text/plain" });
  if (b.size !== 3 || b.type !== "text/plain" || b.slice(1).size !== 2) return "TAMPER_BLOB";
  const f = new File(["xyz"], "f.txt", { type: "text/plain" });
  if (f.name !== "f.txt" || f.size !== 3) return "TAMPER_FILE";
  const fd = new FormData();
  fd.append("k", "v");
  if (fd.get("k") !== "v") return "TAMPER_FD";
  const hdr = new Headers([["X-A", "1"]]);
  if (hdr.get("x-a") !== "1") return "TAMPER_HDR";
  const req = new Request("https://example.com/x", { headers: hdr });
  if (req.headers.get("x-a") !== "1") return "TAMPER_REQ";
  const res = Response.json({ ok: true });
  if (res.status !== 200 || res.headers.get("content-type") !== "application/json") return "TAMPER_RES";
  const cloned = structuredClone({ a: [1, 2], d: new Date(123) });
  if (cloned.a[1] !== 2 || cloned.d.getTime() !== 123) return "TAMPER_CLONE";
  if (structuredClone(new DOMException("x", "AbortError")).name !== "AbortError") return "TAMPER_CLONE_DOM";
  if (typeof crypto.randomUUID() !== "string" || crypto.getRandomValues(new Uint8Array(8)).byteLength !== 8) return "TAMPER_CRYPTO";
  const savedArrIter = Array.prototype[Symbol.iterator];
  Array.prototype[Symbol.iterator] = () => { throw new Error("arrIter"); };
  if (!(new TextEncoderStream().readable instanceof ReadableStream)) return "TAMPER_TES";
  const teed = new ReadableStream().tee();
  if (!(teed[0] instanceof ReadableStream) || !(teed[1] instanceof ReadableStream)) return "TAMPER_TEE";
  if (!(new CompressionStream("gzip").readable instanceof ReadableStream)) return "TAMPER_CS";
  if (!(new DecompressionStream("deflate").writable instanceof WritableStream)) return "TAMPER_DS";
  Array.prototype[Symbol.iterator] = savedArrIter;
  if (leakedThis !== null) return "LEAKED_APPLY";

  // 5. 1,000-iteration create/use/teardown handle-leak stress loop.
  for (let i = 0; i < 1000; i++) {
    const p = new URLPattern("/items/:id", "https://example.com");
    if (!p.test("https://example.com/items/" + i)) return "LOOP_PAT";
    const u2 = new URL("/x?i=" + i, "https://example.com");
    if (u2.searchParams.get("i") !== String(i)) return "LOOP_URL";
    const t2 = new TextDecoder("utf-8");
    if (t2.decode(te.encode("v" + i)) !== "v" + i) return "LOOP_TD";
    const c2 = new AbortController();
    c2.abort();
    const cs = new CompressionStream("gzip");
    const ds = new DecompressionStream("gzip");
    if (!cs.readable || !ds.writable) return "LOOP_CS";
    const h2 = new Headers({ "X-N": String(i) });
    const r2 = new Response("ok", { headers: h2 });
    if (r2.headers.get("x-n") !== String(i)) return "LOOP_RES";
  }
  return "OK";
})()
