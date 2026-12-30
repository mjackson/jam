interface Item {
  id: number;
  score: number;
}

export default {
  async fetch(_req: Request): Promise<Response> {
    const store = new Map<string, Item>();
    store.set("alpha", { id: 1, score: 30 });
    store.set("beta", { id: 2, score: 10 });
    store.set("gamma", { id: 3, score: 20 });

    const items: Item[] = [];
    let total = 0;
    for (const { id, score } of store.values()) {
      items.push({ id, score });
      total += score;
    }
    items.sort((a, b) => a.score - b.score);

    const picked = store.get("gamma") ?? { id: -1, score: -1 };
    const missing = store.get("none") ?? { id: 0, score: 0 };
    const top = items.find((it) => it.score >= 20) ?? { id: 0, score: 0 };
    const expanded = items.flatMap((it) => [it.id, it.score]);

    return Response.json({
      total,
      picked,
      missing,
      top,
      expanded,
      count: store.size,
    });
  },
};
