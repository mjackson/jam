export default {
  async fetch(req: Request): Promise<Response> {
    const u = new URL(req.url, "http://localhost");
    if (u.pathname === "/bin") {
      return new Response(new Uint8Array([65, 66, 67]), {
        status: 200,
        headers: { "content-type": "application/octet-stream" },
      });
    }
    const z = new Uint8Array(4);
    z[1] = 255;
    z[2] = 256;
    z[3] = -1;
    // Invalid indices (NaN, fractional) must be no-ops, never corrupting slot 0 or 1.
    const nanIdx = 0 / 0;
    z[nanIdx] = 99;
    z[1.5] = 88;
    const src = new Uint8Array([10, 255, 256, -1]);
    const copy = new Uint8Array(src);
    copy[0] = 9007199254740994; // 2^53 + 2 -> wraps to 2 mod 256
    let sum = 0;
    for (const b of z) {
      sum += b;
    }
    let copySum = 0;
    for (const b of copy) {
      copySum += b;
    }
    return new Response(
      JSON.stringify({
        zLen: z.length,
        zBytes: z.byteLength,
        z0: z[0],
        z1: z[1],
        z2: z[2],
        z3: z[3],
        src0: src[0],
        copy0: copy[0],
        sum,
        copySum,
      }),
    );
  }
};
