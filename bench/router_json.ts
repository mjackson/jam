interface RouteReply {
  version: string;
  role: string;
  tier: string;
  count: number;
  segs: string[];
  total: number;
}

function roleTier(role: string): string {
  switch (role) {
    case "admin":
      return "privileged";
    case "ops":
    case "sre":
      return "elevated";
    default:
      return "standard";
  }
}

export default {
  async fetch(req: Request): Promise<Response> {
    const u = new URL(req.url, "http://localhost");
    const role = u.searchParams.get("role") ?? "guest";
    const rawSegs = u.pathname.split("/");
    const segs: string[] = [];
    const lens: number[] = [];
    for (const s of rawSegs) {
      if (s.length > 0) {
        segs.push(s.toLowerCase());
        lens.push(s.length);
      }
    }
    let total = 0;
    for (const n of lens) {
      total += n;
    }
    const reply: RouteReply = {
      version: "v1",
      role,
      tier: roleTier(role),
      count: segs.length,
      segs,
      total,
    };
    return new Response(JSON.stringify(reply), {
      status: 200,
      headers: { "content-type": "application/json; charset=utf-8" },
    });
  },
};
