function toHex(buf: Uint8Array): string {
  const digits = "0123456789abcdef";
  let out = "";
  for (let i = 0; i < buf.byteLength; i++) {
    const b = buf[i];
    out += digits.charAt((b >> 4) & 15) + digits.charAt(b & 15);
  }
  return out;
}

export default {
  async fetch(_req: Request): Promise<Response> {
    const enc = new TextEncoder();
    const data = enc.encode("abc");
    const d256 = new Uint8Array(await crypto.subtle.digest("SHA-256", data));
    const d384 = new Uint8Array(await crypto.subtle.digest({ name: "SHA-384" }, data));
    const d512 = new Uint8Array(await crypto.subtle.digest("sha-512", data));
    let badErr = "";
    try {
      const _x = await crypto.subtle.digest("MD5", data);
      badErr = "no-throw";
    } catch (e) {
      badErr = e.name;
    }
    return Response.json({
      s256: toHex(d256),
      s384: toHex(d384),
      s512: toHex(d512),
      badErr,
    });
  },
};
