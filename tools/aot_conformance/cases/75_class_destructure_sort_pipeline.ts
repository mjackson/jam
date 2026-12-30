class RecordItem {
  constructor(public id: number, public score: number, public label: string) {}
}

export default {
  async fetch(_req: Request): Promise<Response> {
    const records: Array<RecordItem> = [
      new RecordItem(1, 10, "first"),
      new RecordItem(2, 20, "second"),
      new RecordItem(3, 10, "third"),
      new RecordItem(4, 30, "fourth"),
    ];
    records.sort((a, b) => b.score - a.score);
    const masks: boolean[] = [];
    const labels: string[] = [];
    let total = 0;
    for (const { id, score, label } of records) {
      masks.push(score >= 20);
      labels.push(label.concat("#", String(id)));
      total += score;
    }
    const summary = { total: 0, passed: 0, topLabel: "" };
    const passed = masks.filter((m) => m).length;
    Object.assign(summary, { total, passed }, { topLabel: labels[0] });
    return Response.json({
      summary,
      masks,
      labels,
      banner: "=".repeat(4),
    });
  },
};
