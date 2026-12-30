export default {
  async fetch(_req: Request): Promise<Response> {
    const cfg = JSON.parse('{"mult":3,"tag":"ok"}');
    const dyn = JSON.parse('{"a":2,"b":5,"s":"hi","arr":[10,null,true],"n":null,"obj":{"k":"v"}}');
    const sum = dyn.a + dyn.b;
    const strAdd = dyn.s + dyn.a;
    const arrAdd = dyn.arr + dyn.a;
    const objAdd = dyn.obj + dyn.a;
    const nested = dyn.obj.k;
    const elem0 = dyn.arr[0];
    const isNull = dyn.n === null;
    const isUndef = dyn.n === undefined;
    const looseUndef = dyn.n == undefined;
    const types = [typeof dyn.a, typeof dyn.s, typeof dyn.n, typeof dyn.arr, typeof dyn.obj].join(",");

    let badJson = "";
    try {
      const _x = JSON.parse("{bad}");
      badJson = String(_x);
    } catch (e) {
      badJson = e.name;
    }

    let badLeadZero = "";
    try {
      const _l = JSON.parse("01");
      badLeadZero = String(_l);
    } catch (e) {
      badLeadZero = e.name;
    }

    let badTrailComma = "";
    try {
      const _t = JSON.parse("[1,]");
      badTrailComma = String(_t);
    } catch (e) {
      badTrailComma = e.name;
    }

    return Response.json({
      cfg: cfg.tag + ":" + String(cfg.mult * 4),
      sum: String(sum),
      strAdd: String(strAdd),
      arrAdd: String(arrAdd),
      objAdd: String(objAdd),
      nested: String(nested),
      elem0: String(elem0),
      isNull,
      isUndef,
      looseUndef,
      types,
      badJson,
      badLeadZero,
      badTrailComma,
    });
  },
};
