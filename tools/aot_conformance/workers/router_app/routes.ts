import { extractQueryParam, jsonOk } from "./http";

export function routeRequest(method: string, rawUrl: string): Response {
  const u = new URL(rawUrl, "http://localhost");
  if (method === "GET" && u.pathname === "/health") {
    return jsonOk(JSON.stringify({ ok: true, origin: u.origin }), 200);
  }
  if (method === "GET" && u.pathname === "/greet") {
    const who = extractQueryParam(u.search, "name", "world");
    return jsonOk(JSON.stringify({ ok: true, message: "hello " + who }), 200);
  }
  return jsonOk(JSON.stringify({ ok: false, path: u.pathname }), 404);
}
