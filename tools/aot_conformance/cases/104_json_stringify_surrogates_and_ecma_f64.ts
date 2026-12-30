export default {
  async fetch(_req: Request): Promise<Response> {
    const a = 0.1 + 0.2;
    const negZero = -0;
    const hexBig = 0x1000000000000001; // >53-bit ties-to-even rounding
    const binBig = 0b100000000000000000000000000000000000000000000000000001;
    const octBig = 0o4000000000000000001;
    const loneHi = JSON.parse('"\\uD800"');
    const loneLo = JSON.parse('"\\uDC00"');
    const nums = [
      String(a),
      String(1e20),
      String(1e21),
      String(1e-6),
      String(1e-7),
      String(negZero),
      String(5e-324),
      String(Math.PI),
      String(hexBig),
      String(binBig),
      String(octBig),
    ].join("|");
    return Response.json({
      nums,
      hi: JSON.stringify(loneHi),
      lo: JSON.stringify(loneLo),
      pair: JSON.stringify(JSON.parse('"\\uD83D\\uDE00"')),
    });
  },
};
