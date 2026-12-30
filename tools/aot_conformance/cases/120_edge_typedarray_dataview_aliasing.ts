export default {
  async fetch(_req: Request): Promise<Response> {
    const i32 = new Int32Array(2);
    i32[0] = 2147483647;
    i32[1] = 2147483648; // wraps to -2147483648

    const f64 = new Float64Array(3);
    f64[0] = NaN;
    f64[1] = 1 / 0;
    f64[2] = -3.5;

    const u8 = new Uint8Array(8);
    const dv = new DataView(u8.buffer);
    dv.setInt32(0, 0x01020304, false); // big-endian
    const be = dv.getInt32(0, false);
    const le = dv.getInt32(0, true);
    const b0 = u8[0];
    const b3 = u8[3];
    u8[0] = 0x7f;
    const aliasedBe = dv.getInt32(0, false);
    dv.setFloat64(0, 1.5, true);
    const fRound = dv.getFloat64(0, true);

    let oobErr = "";
    try {
      const _x = dv.getInt32(5, false);
      oobErr = String(_x);
    } catch (e) {
      oobErr = e.name;
    }

    return Response.json({
      i0: i32[0],
      i1: i32[1],
      f0Nan: f64[0] !== f64[0],
      f1Inf: String(f64[1]),
      f2: f64[2],
      be,
      le,
      b0,
      b3,
      aliasedBe,
      fRound,
      oobErr,
    });
  },
};
