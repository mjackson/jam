function toHex(buf: Uint8Array): string {
  const digits = "0123456789abcdef";
  let out = "";
  for (let i = 0; i < buf.byteLength; i++) {
    const b = buf[i];
    out += digits.charAt((b >> 4) & 15) + digits.charAt(b & 15);
  }
  return out;
}

export async function sha256Hex(input: string): Promise<string> {
  const encoded = new TextEncoder().encode(input);
  const bytes = new Uint8Array(await crypto.subtle.digest("SHA-256", encoded));
  return toHex(bytes);
}

export async function verifyBearer(
  authHeader: string,
  prefix: string,
  expectedHash: string,
): Promise<boolean> {
  if (!authHeader.startsWith(prefix)) {
    return false;
  }
  const token = authHeader.slice(prefix.length);
  const actual = await sha256Hex(token);
  return actual === expectedHash;
}
