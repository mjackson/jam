function failHelper(flag: boolean): number {
  if (flag) {
    throw new TypeError("helper bad");
  }
  return 42;
}

export default {
  async fetch(req: Request): Promise<Response> {
    let e1 = "";
    try {
      throw new Error("boom");
    } catch (e) {
      e1 = e.name + ":" + e.message;
    }
    let e2 = "";
    try {
      const _v = failHelper(true);
    } catch (e) {
      e2 = e.name + ":" + e.message;
    }
    let e3 = "";
    try {
      const _u = new URL("not-a-valid-url");
    } catch (e) {
      e3 = e.name;
    }
    let e4 = "";
    try {
      const _b = atob("!!!");
    } catch (e) {
      e4 = e.name;
    }
    let e5 = "";
    try {
      const _arr = new Uint8Array(-1);
    } catch (e) {
      e5 = e.name;
    }
    let e6 = false;
    try {
      throw new RangeError("nope");
    } catch {
      e6 = true;
    }
    return Response.json({ e1, e2, e3, e4, e5, e6 });
  }
};
