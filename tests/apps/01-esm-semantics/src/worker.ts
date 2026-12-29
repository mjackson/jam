import { greet } from "@jam-test/shared-utils";
import { scaleAdd } from "@jam-test/shared-utils/math";
import { counter, bump, stateNs } from "./barrel.js";
import { odd } from "./cycle-a.js";
import { even } from "./cycle-b.js";
import { alpha, gamma, Mode, Calc, Box } from "./features.js";
import meta from "./meta.json";

const bootVal = await Promise.resolve(Calc.dbl(21));

function shadowedRequire(require: (s: string) => string): string {
  return require("shadow-ok");
}

function makeObj() {
  return { counter, alpha, gamma };
}

export default {
  async fetch(req: Request): Promise<Response> {
    const u = new URL(req.url, "http://127.0.0.1");
    if (u.pathname === "/check") {
      const before = counter;
      const after = bump();
      const observed = counter;
      const snap = makeObj();
      const box = new Box(meta.name, bootVal + meta.version + Mode.Safe);
      const res = {
        greet: greet("jam"),
        math: scaleAdd(2, 3, 4),
        live: [before, after, observed],
        nsDef: stateNs.default,
        cycle: [odd(5), even(6), odd(4)],
        snap,
        box: box.show(),
        shadow: shadowedRequire((s) => `fn:${s}`),
        hasMetaUrl: typeof import.meta.url === "string" && import.meta.url.length > 0,
      };
      return new Response(JSON.stringify(res), {
        status: 200,
        headers: { "content-type": "application/json" },
      });
    }
    return new Response("not-found", { status: 404 });
  },
};
