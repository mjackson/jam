type Handler = (arg: string) => string;

interface Route {
  path: string;
  handler: Handler;
}

function makePrefixHandler(prefix: string): Handler {
  return (arg) => prefix + ":" + arg;
}

function runPipeline(steps: Handler[], input: string): string {
  let cur = input;
  for (let i = 0; i < steps.length; i++) {
    cur = steps[i](cur);
  }
  return cur;
}

export default {
  async fetch(req: Request): Promise<Response> {
    const url = new URL(req.url, "http://localhost");
    const tag = "v1";
    const mw: Handler[] = [
      (s) => s.trim(),
      (s) => s.toLowerCase(),
      (s) => "[" + tag + "]" + s,
    ];
    const routes: Route[] = [
      { path: "/users", handler: makePrefixHandler("user") },
      { path: "/items", handler: makePrefixHandler("item") },
    ];
    const q = url.searchParams.get("q") ?? "guest";
    const normalized = runPipeline(mw, q);
    let out = "not-found";
    for (let i = 0; i < routes.length; i++) {
      const r = routes[i];
      if (r.path === url.pathname) {
        out = r.handler(normalized);
        break;
      }
    }
    return Response.json({ out });
  }
};
