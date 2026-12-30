import type { UserPayload } from "./types";
import { validateUser } from "./validator";

export default {
  async fetch(req: Request): Promise<Response> {
    let payload: UserPayload = { email: "", age: 0 };
    try {
      payload = JSON.parse(req.body || "{}");
    } catch (e) {
      return Response.json({ error: e.name }, { status: 400 });
    }
    const res = validateUser(payload);
    return Response.json(res, { status: res.valid ? 200 : 422 });
  },
};
