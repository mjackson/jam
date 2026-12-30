type Body = { msg: string };

export default {
  async fetch(req: Request): Promise<Response> {
    const parsed: Body = JSON.parse(req.body);
    const inBytes = new TextEncoder().encode(req.body).byteLength;

    const rPost = new Request("https://example.com/items", {
      method: "post",
      body: '{"ok":true}',
      headers: { "X-Trace": "abc" },
    });
    const rPatch = new Request("https://example.com/items/1", {
      method: "patch",
      body: "delta",
    });
    const rBuf = new Request("https://example.com/bin", {
      method: "post",
      body: "abcd",
    });
    const beforeUsed = rPost.bodyUsed;
    const rJson: { ok: boolean } = await rPost.json();
    const afterUsed = rPost.bodyUsed;
    let doubleReadErr = "";
    try {
      await rPost.text();
    } catch (e) {
      doubleReadErr = e.name;
    }
    const rPatchText = await rPatch.text();
    const rBufBytes = await rBuf.arrayBuffer();

    let forbiddenErr = "";
    try {
      const _f = new Request("https://example.com/", { method: "trace" });
      forbiddenErr = _f.method;
    } catch (e) {
      forbiddenErr = e.name;
    }

    let getBodyErr = "";
    try {
      const _g = new Request("https://example.com/", { method: "GET", body: "x" });
      getBodyErr = _g.method;
    } catch (e) {
      getBodyErr = e.name;
    }

    return Response.json({
      inMsg: parsed.msg,
      inBytes,
      postMethod: rPost.method,
      postHdr: rPost.headers.get("x-trace") ?? "",
      postOk: rJson.ok,
      beforeUsed,
      afterUsed,
      doubleReadErr,
      patchMethod: rPatch.method,
      patchText: rPatchText,
      bufLen: rBufBytes.byteLength,
      forbiddenErr,
      getBodyErr,
    });
  },
};
