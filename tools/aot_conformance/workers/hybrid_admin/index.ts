import { computeScore } from "./scoring";
import { describeTag } from "./dynamic_rule";

export default {
  async fetch(req: Request): Promise<Response> {
    const data = JSON.parse(req.body || "{}");
    const score = computeScore(data.n);
    const label = describeTag(data.tag);
    return Response.json({ score, label });
  },
};
