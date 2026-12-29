import runCjs from "./entry.cjs";
import { compute } from "./c1.cjs";

export default {
  async fetch(req: Request): Promise<Response> {
    const u = new URL(req.url, "http://127.0.0.1");
    const on = u.searchParams.get("on") === "1";
    const body = JSON.stringify({
      cjs: runCjs(on),
      named: compute(),
    });
    return new Response(body, { status: 200 });
  },
};
