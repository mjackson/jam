class WorkerItem {
  constructor(public name: string, public score: number) {}
  async boosted(bonus: number): Promise<number> {
    return this.score + bonus;
  }
}

export default {
  async fetch(req: Request): Promise<Response> {
    const items: WorkerItem[] = [
      new WorkerItem("alpha", 10),
      new WorkerItem("beta", 25),
      new WorkerItem("gamma", 5),
    ];
    let total = 0;
    for (const it of items) {
      const b = await it.boosted(3);
      if (b >= 13) {
        total += b;
      }
    }
    const labels = items
      .filter((it: WorkerItem) => it.score >= 10)
      .map((it: WorkerItem) => it.name)
      .join("+");
    return Response.json({ total, labels });
  }
};
