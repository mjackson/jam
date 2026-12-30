type ID = string;
type Tag = string | null;
type Profile = {
  id: ID;
  nick?: string;
  score?: number;
  tag: Tag;
};

function fmt(p: Profile): string {
  return JSON.stringify(p);
}

export default {
  async fetch(_req: Request): Promise<Response> {
    const p1: Profile = { id: "u1", tag: null };
    const p2: Profile = { id: "u2", nick: "ada", score: 42, tag: "vip" };
    const p3: Profile = { id: "u3", nick: undefined, score: 0, tag: null };
    return Response.json({
      p1: fmt(p1),
      p2: fmt(p2),
      p3: fmt(p3),
      hasNick1: p1.nick === undefined,
      hasNick2: p2.nick === "ada",
      tag1Null: p1.tag === null,
    });
  },
};
