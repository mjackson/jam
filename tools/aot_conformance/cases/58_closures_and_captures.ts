export default {
  async fetch(req: Request): Promise<Response> {
    let base = 10;
    const add = (x: number): number => {
      base += 1;
      return x + base;
    };
    const r1 = add(5);
    const r2 = add(5);
    let shadowOut = 0;
    {
      const base = 999;
      shadowOut = add(base);
    }
    const makeMsg = function (name: string): string {
      return name.trim().toUpperCase() + ":" + base;
    };
    return Response.json({ r1, r2, shadowOut, base, msg: makeMsg(" jam ") });
  }
};
