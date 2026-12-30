function side(flag: boolean): boolean {
  return flag;
}
export default {
  async fetch(req: Request): Promise<Response> {
    const a = true && false;
    const b = false || true;
    const c = (5 > 3) ? "yes" : "no";
    const d = (2 > 9) ? 1 : 2;
    const e = (a && side(true)) ? "T" : "F";
    return new Response(a + "," + b + "," + c + "," + d + "," + e);
  }
};
