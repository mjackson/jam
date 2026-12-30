export default {
  async fetch(_req: Request): Promise<Response> {
    const buf = new Uint8Array(16);
    const dv = new DataView(buf.buffer);
    dv.setUint8(0, 250);
    dv.setInt8(1, -5);
    dv.setUint16(2, 0x1234, false);
    dv.setInt16(4, -1234, true);
    dv.setUint32(6, 0x89abcdef, false);
    dv.setInt32(10, -100000, true);
    const dv2 = new DataView(new Uint8Array(12).buffer);
    dv2.setFloat32(0, 1.5, true);
    dv2.setFloat64(4, 1234.56789, false);
    let oobNeg = "";
    try {
      dv.getUint8(-1);
    } catch (e) {
      oobNeg = e.name;
    }
    let oobInf = "";
    try {
      dv.getUint8(Infinity);
    } catch (e) {
      oobInf = e.name;
    }
    let oobEnd = "";
    try {
      dv2.getFloat64(8, false);
    } catch (e) {
      oobEnd = e.name;
    }
    return Response.json({
      blen: dv.byteLength,
      i32le: dv.getInt32(10, true),
      u8_0: dv.getUint8(0),
      i8_1: dv.getInt8(1),
      u16be: dv.getUint16(2, false),
      i16le: dv.getInt16(4, true),
      u32be: dv.getUint32(6, false),
      f32le: dv2.getFloat32(0, true),
      f64be: dv2.getFloat64(4, false),
      oobNeg,
      oobInf,
      oobEnd,
    });
  },
};
