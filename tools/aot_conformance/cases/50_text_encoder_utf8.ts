export default {
  async fetch(req: Request): Promise<Response> {
    const enc = new TextEncoder();
    const empty = enc.encode("");
    const utf8 = new TextEncoder().encode("hello \u{1F680} caf\u00E9");
    let sum = 0;
    for (const b of utf8) {
      sum += b;
    }
    return new Response(
      JSON.stringify({
        encoding: enc.encoding,
        emptyLen: empty.byteLength,
        len: utf8.length,
        byteLen: utf8.byteLength,
        b0: utf8[0],
        sum,
      }),
    );
  }
};
