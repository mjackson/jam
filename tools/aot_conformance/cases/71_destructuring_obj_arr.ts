interface Item {
  id: number;
  name: string;
}

export default {
  async fetch(_req: Request): Promise<Response> {
    const obj = { a: 10, b: "jam", c: true };
    const { a, b: alias } = obj;
    const [x, , y, ...rest] = [1, 2, 3, 4, 5];
    const [u0, ...urest] = new Uint8Array([9, 8, 7, 6]);
    const items: Item[] = [
      { id: 1, name: "alpha" },
      { id: 2, name: "beta" },
      { id: 3, name: "gamma" },
    ];
    let idSum = 0;
    const names: string[] = [];
    for (const { id, name } of items) {
      idSum += id;
      names.push(name);
    }
    const pairSum = a + x + y + u0;
    return Response.json({
      a,
      alias,
      x,
      y,
      rest,
      u0,
      urest,
      idSum,
      names,
      pairSum,
    });
  },
};
