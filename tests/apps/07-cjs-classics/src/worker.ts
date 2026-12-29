import chunk from "lodash/chunk.js";
import merge from "lodash/merge.js";
import qs from "qs";
import cookie from "cookie";
import ms from "ms";

export default {
  async fetch(req: Request): Promise<Response> {
    const u = new URL(req.url, "http://127.0.0.1");
    const parsedQs = qs.parse("a[b]=1&a[c]=2");
    const parsedCookie = cookie.parse("session=abc123; theme=dark");
    const out = {
      chunks: chunk([1, 2, 3, 4, 5], 2),
      merged: merge({ a: 1, nested: { x: 1 } }, { b: 2, nested: { y: 2 } }),
      qs: parsedQs,
      cookie: parsedCookie,
      ms: ms("2h"),
      path: u.pathname,
    };
    return new Response(JSON.stringify(out), { status: 200 });
  },
};
