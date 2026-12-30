export default {
  async fetch(req: Request): Promise<Response> {
    const obj = { q: "a\"b\\c\n\t", z: 0 };
    return new Response(JSON.stringify(obj));
  }
};
