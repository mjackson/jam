function Point(x: number, y: number) {
  this.x = x;
  this.y = y;
}
Point.prototype.sum = function (): number {
  return this.x + this.y;
};
Point.prototype.scale = function (k: number): number {
  this.x = this.x * k;
  this.y = this.y * k;
  return this.x + this.y;
};

function Rect(w: number, h: number) {
  this.w = w;
  this.h = h;
}
Rect.prototype.area = function (): number {
  return this.w * this.h;
};

export default {
  async fetch(_req: Request): Promise<Response> {
    const p1 = new Point(3, 4);
    const p2 = new Point(10, 20);
    const s1 = p1.sum();
    const s2 = p2.scale(2);
    const r = new Rect(6, 7);
    return Response.json({
      s1,
      s2,
      p1: [p1.x, p1.y],
      p2: [p2.x, p2.y],
      area: r.area(),
      isPoint: p1 instanceof Point,
      isRect: r instanceof Rect,
      ctorMatch: p1.constructor === Point,
    });
  },
};
