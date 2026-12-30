interface Item {
  id: number;
  label: string;
}

export default {
  async fetch(req: Request): Promise<Response> {
    const a: Item[] = [{ id: 1, label: "a" }, { id: 2, label: "b" }];
    const b: Item[] = [{ id: 3, label: "c" }];
    const c = a.concat(b, [{ id: 4, label: "d" }]);
    const sl = c.slice(1, 3);
    const spread: Item[] = [...sl, { id: 5, label: "e" }];
    spread.reverse();
    const idx = c.findIndex((it: Item) => it.id === 3);
    return Response.json({ c, sl, spread, idx, firstKeys: Object.keys(c[0]) });
  }
};
