function getA(o: any): any {
  return o.a;
}

function setA(o: any, v: any): void {
  o.a = v;
}

function trySetA(o: any, v: any): string {
  try {
    setA(o, v);
    return "ok:" + String(o.a);
  } catch (e: any) {
    return e.name + ":" + String(o.a);
  }
}

export default {
  async fetch(_req: Request): Promise<Response> {
    // Reordered literal keys
    const r1: any = { a: 1, b: 2 };
    const r2: any = { b: 20, a: 10 };
    const reordered = [getA(r1), getA(r2)];

    // Delete property
    const delObj: any = { a: 5, b: 6 };
    const beforeDel = getA(delObj);
    delete delObj.a;
    const afterDel = getA(delObj);
    const hasAfterDel = "a" in delObj;

    // Getter/setter via Object.defineProperty
    let backing = 100;
    let gets = 0;
    let sets = 0;
    const accObj: any = { b: 1 };
    Object.defineProperty(accObj, "a", {
      get() {
        gets += 1;
        return backing;
      },
      set(v: number) {
        sets += 1;
        backing = v * 2;
      },
      enumerable: true,
      configurable: true,
    });
    const g1 = getA(accObj);
    setA(accObj, 7);
    const g2 = getA(accObj);

    // Prototype shadowing
    const proto: any = { a: 42 };
    const child: any = Object.create(proto);
    const protoVal = getA(child);
    setA(child, 99);
    const shadowedVal = getA(child);
    const protoStill = proto.a;
    delete child.a;
    const revealedVal = getA(child);

    // Frozen & non-writable properties
    const frozen: any = Object.freeze({ a: 77, b: 88 });
    const frozenRes = trySetA(frozen, 1);
    const nw: any = {};
    Object.defineProperty(nw, "a", { value: 33, writable: false, enumerable: true });
    const nwRes = trySetA(nw, 2);

    return Response.json({
      reordered,
      del: [beforeDel, afterDel === undefined ? "undef" : afterDel, hasAfterDel],
      acc: [g1, g2, gets, sets],
      proto: [protoVal, shadowedVal, protoStill, revealedVal],
      frozenRes,
      nwRes,
    });
  },
};
