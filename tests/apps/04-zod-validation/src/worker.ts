import { z } from "zod";

const UserSchema = z.object({
  name: z.string().min(2),
  age: z.number().int().positive(),
  role: z.enum(["admin", "user"]).default("user"),
});

export default {
  async fetch(req: Request): Promise<Response> {
    const u = new URL(req.url, "http://127.0.0.1");
    const name = u.searchParams.get("name") ?? "";
    const age = Number(u.searchParams.get("age") ?? "0");
    const role = u.searchParams.get("role") ?? undefined;
    const parsed = UserSchema.safeParse({ name, age, role });
    if (!parsed.success) {
      return new Response(
        JSON.stringify({ ok: false, issues: parsed.error.issues.length }),
        { status: 400 },
      );
    }
    return new Response(
      JSON.stringify({ ok: true, user: parsed.data }),
      { status: 200 },
    );
  },
};
