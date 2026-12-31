import { computeScore } from "./scoring";
import { describeTag } from "./dynamic_rule";

interface AdminPayload {
  n: number;
  tag: string;
}

export default {
  async fetch(req: Request): Promise<Response> {
    const data: AdminPayload = JSON.parse(req.body || "{}");
    const score = computeScore(data.n);
    const label = describeTag(data.tag);
    return Response.json({ score, label });
  },
};
