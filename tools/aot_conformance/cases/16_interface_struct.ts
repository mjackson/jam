interface Point {
  x: number;
  y: number;
  name: string;
}
function shift(p: Point, dx: number): Point {
  p.x += dx;
  p.y++;
  return p;
}
export default {
  async fetch(req: Request): Promise<Response> {
    const p: Point = { x: 3, y: 4, name: "orig" };
    const q = shift(p, 7);
    return new Response(JSON.stringify(q));
  }
};
