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
