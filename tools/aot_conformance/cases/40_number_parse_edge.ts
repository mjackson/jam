export default {
  async fetch(req: Request): Promise<Response> {
    const vals = [
      Number(""),
      Number("   "),
      Number("Infinity"),
      Number("-Infinity"),
      Number("0x10"),
      Number("0b101"),
      Number("0o10"),
      Number("abc"),
      Number(" -42.5 ")
    ];
    return new Response(JSON.stringify(vals));
  }
};
