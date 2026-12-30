export default {
  async fetch(_req: Request): Promise<Response> {
    const a = new Int32Array(4);
    a[0] = 42;
    a[1] = 2147483648; // wraps to -2147483648 via ToInt32
    a[2] = 4294967297; // wraps to 1 via ToInt32
    a[3] = -7;
    const b = new Int32Array(a);
    const f = new Float64Array([1.25, -3.5, 0]);
    f[2] = f[0] + f[1];
    let acc = 0;
    for (let i = 0; i < b.length; i++) {
      acc += b[i];
    }
    return Response.json({
      alen: a.length,
      abyteLen: a.byteLength,
      flen: f.length,
      fbyteLen: f.byteLength,
      a0: a[0],
      a1: a[1],
      a2: a[2],
      a3: a[3],
      f2: f[2],
      acc,
    });
  },
};
