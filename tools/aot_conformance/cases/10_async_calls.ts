async function doubleAsync(x: number): Promise<number> {
  return x * 2;
}
async function labelAsync(s: string): Promise<string> {
  return "[" + s + "]";
}
export default {
  async fetch(req: Request): Promise<Response> {
    const n = await doubleAsync(21);
    const l = await labelAsync("ok");
    return new Response(l + n);
  }
};
