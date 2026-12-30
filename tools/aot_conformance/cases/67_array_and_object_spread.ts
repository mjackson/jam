export default {
  async fetch(req: Request): Promise<Response> {
    const a = [1, 2];
    const b = [3, 4];
    const merged = [0, ...a, 9, ...b, 5];
    const words = ["hi", ...["there", "jam"], "!"];
    const base = { a: 1, b: "old", c: true };
    const updated = { ...base, b: "new", d: 42 };
    const keys = Object.keys(updated);
    const baseKeys = Object.keys(base);
    const idxKeys = Object.keys({ b: 1, "2": 2, a: 3, "0": 4 });
    return Response.json({ merged, words, updated, keys, baseKeys, idxKeys });
  }
};
