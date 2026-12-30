interface Item {
  id: number;
  name: string;
}

export default {
  async fetch(req: Request): Promise<Response> {
    const items: Item[] = [{ id: 1, name: "a" }];
    items.push({ id: 2, name: "b" });
    items.push({ id: 3, name: "c" });
    let idSum = 0;
    for (const it of items) {
      idSum += it.id;
    }
    const nums = [10, 20, 30];
    const words = ["jam", "aot", "fast"];
    return Response.json({
      len: items.length,
      second: items[1].name,
      idSum,
      items,
      nJoinDef: nums.join(),
      nJoinDash: nums.join("-"),
      wJoin: words.join("/"),
    });
  }
};
