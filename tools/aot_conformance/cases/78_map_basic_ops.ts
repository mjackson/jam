export default {
  async fetch(_req: Request): Promise<Response> {
    let fbCalls = 0;
    const fb = (v: number): number => {
      fbCalls += 1;
      return v;
    };

    const m = new Map([
      ["a", 1],
      ["b", 2],
      ["a", 10],
    ]);
    m.set("c", 3).set("d", 4);
    const sz1 = m.size;
    const ga = m.get("a") ?? fb(-1);
    const gz = m.get("z") ?? fb(-9);
    const hasB = m.has("b");
    const hasZ = m.has("z");
    const undZ = m.get("z") === undefined;
    const defA = m.get("a") !== undefined;

    const delB = m.delete("b");
    const delB2 = m.delete("b");
    // Delete then re-insert moves "b" to the end of insertion order.
    m.set("b", 20);
    const order: string[] = [];
    for (const k of m.keys()) {
      order.push(k);
    }

    const mEmpty = new Map<string, number>();
    const jsonM = JSON.stringify(m);
    const keysM = Object.keys(m);
    m.clear();

    return Response.json({
      sz1,
      ga,
      gz,
      fbCalls,
      hasB,
      hasZ,
      undZ,
      defA,
      delB,
      delB2,
      order,
      emptySize: mEmpty.size,
      afterClear: m.size,
      jsonM,
      keysM,
    });
  },
};
