function normalizeTag(s: string): string {
  return s.trim().toLowerCase();
}

function isAllowed(ok: boolean): boolean {
  return ok;
}

export default {
  async fetch(req: Request): Promise<Response> {
    const u = new URL(req.url, "http://localhost");
    const raw = u.searchParams.get("tag") ?? "Default";
    const cfg = JSON.parse('{"enabled":true,"prefix":"jam"}');
    const tag = normalizeTag(raw);
    const allowed = isAllowed(cfg.enabled);
    return new Response(
      JSON.stringify({ ...cfg, tag, allowed }),
      { status: 200, headers: { "content-type": "application/json; charset=utf-8" } },
    );
  },
};
