type Rec = {
  b: number;
  a: string;
  c: boolean;
};

export default {
  async fetch(_req: Request): Promise<Response> {
    const r: Rec = { b: 1, a: "x", c: true };
    const keys: string[] = [];
    for (const k in r) {
      keys.push(k);
    }
    const stopped: string[] = [];
    for (const k in r) {
      if (k === "a") break;
      stopped.push(k);
    }
    return Response.json({ keys, stopped });
  },
};
