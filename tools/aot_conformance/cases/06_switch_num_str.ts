function mapNum(x: number): string {
  let out = "";
  switch (x) {
    case 1:
    case 2:
      out = "ab";
      break;
    default:
      out = "d";
      break;
    case 3:
      out = "c";
  }
  return out;
}
function mapStr(s: string): number {
  let n = 0;
  switch (s) {
    case "x": n += 1;
    case "y": n += 10; break;
    default: n = -1;
  }
  return n;
}
export default {
  async fetch(req: Request): Promise<Response> {
    return new Response(mapNum(2) + "," + mapNum(3) + "," + mapNum(9) + "," + mapStr("x") + "," + mapStr("y") + "," + mapStr("z"));
  }
};
