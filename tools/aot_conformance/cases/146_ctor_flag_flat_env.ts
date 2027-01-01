function Point(this: any, x: number, y: number) {
  this.x = x;
  this.y = y;
}
Point.prototype.sum = function () {
  return this.x + this.y;
};

function makeItemCtor(tag: string) {
  return function Item(this: any, v: number) {
    this.tag = tag;
    this.v = v;
  };
}

function PlainPoint(x: number, y: number) {
  this.x = x;
  this.y = y;
}

const arrow = (x: number) => x + 1;
const arrowBlock = (x: number) => {
  return x * 2;
};

async function asyncFn() {
  return 1;
}

function* genFn() {
  yield 1;
}

function tryNew(fn: any): string {
  try {
    new fn(1);
    return "ok";
  } catch (e: any) {
    return e.name;
  }
}

export default {
  async fetch(_req: Request): Promise<Response> {
    const p1 = new (Point as any)(3, 4);
    const p2 = new (PlainPoint as any)(5, 6);
    const ItemCtor = makeItemCtor("k");
    const it = new (ItemCtor as any)(9);
    const obj = {
      m() {
        return 1;
      },
    };
    const flatUser = (f: (x: number) => number) => f(10);
    const flatRes = flatUser((x) => x + 5);

    return Response.json({
      p1: [p1.x, p1.y, p1.sum(), p1 instanceof Point, p1.constructor === Point],
      p2: [p2.x, p2.y, p2 instanceof PlainPoint],
      it: [it.tag, it.v, it instanceof ItemCtor],
      pointLen: Point.length,
      flatRes,
      arrowErr: tryNew(arrow),
      arrowBlockErr: tryNew(arrowBlock),
      methodErr: tryNew(obj.m),
      asyncErr: tryNew(asyncFn),
      genErr: tryNew(genFn),
    });
  },
};
