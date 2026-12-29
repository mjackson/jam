import { SignJWT, jwtVerify } from "jose";

const secret = new TextEncoder().encode("jam-super-secret-signing-key-32b");

export default {
  async fetch(req: Request): Promise<Response> {
    const u = new URL(req.url, "http://127.0.0.1");
    const sub = u.searchParams.get("sub") ?? "guest";
    const token = await new SignJWT({ sub, role: "worker" })
      .setProtectedHeader({ alg: "HS256" })
      .sign(secret);
    const verified = await jwtVerify(token, secret, { algorithms: ["HS256"] });
    return new Response(
      JSON.stringify({
        ok: true,
        alg: verified.protectedHeader.alg,
        sub: verified.payload.sub,
        role: verified.payload.role,
      }),
      { status: 200 },
    );
  },
};
