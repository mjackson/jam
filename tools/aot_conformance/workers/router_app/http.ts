export function jsonOk(body: string, status: number): Response {
  return new Response(body, {
    status,
    headers: { "content-type": "application/json" },
  });
}

export function extractQueryParam(search: string, key: string, fallback: string): string {
  const sp = new URLSearchParams(search);
  return sp.get(key) ?? fallback;
}
