type DupObj = { a: number; b: string };

export default {
  async fetch(_req: Request): Promise<Response> {
    const dup: DupObj = JSON.parse('{"a":1,"b":"first","a":42,"\\u0062":"last"}');
    const nested = JSON.parse('{"x":[{"k":"\\u0000\\u001f\\n\\t"}]}');
    const nf = JSON.parse("1e309");
    const pair = JSON.parse('"\\uD83D\\uDE00"');
    return Response.json({
      a: dup.a,
      b: dup.b,
      ctrl: JSON.stringify(nested.x[0].k),
      nfStr: String(nf),
      nfJson: JSON.stringify(nf),
      pair: JSON.stringify(pair),
    });
  },
};
