export default {
  async fetch(_req: Request): Promise<Response> {
    "use strict";
    let ok = 0;
    const checks: Array<() => unknown> = [
      () => globalThis.eval("1"),
      () => (() => {}).constructor("return 1"),
      () => (async () => {}).constructor("return 1"),
      () => (function* () {}).constructor("return 1"),
      () => (async function* () {}).constructor("return 1"),
    ];
    for (let i = 0; i < checks.length; i++) {
      try {
        checks[i]();
      } catch (e) {
        if (e instanceof EvalError) ok++;
      }
    }
    let freezeOk = 0;
    const protos = [Object.prototype, Array.prototype, Error.prototype, Math, JSON];
    for (let i = 0; i < protos.length; i++) {
      try {
        (protos[i] as Record<string, unknown>).__jam_probe = 1;
      } catch (e) {
        if (e instanceof TypeError) freezeOk++;
      }
    }
    const err = new Error("x");
    err.name = "CustomError";
    const arr: Record<string, unknown> = Object.assign([], { push: () => 52 });
    const shadowOk = err.name === "CustomError" && (arr.push as () => number)() === 52;
    return new Response(`${ok}:${freezeOk}:${shadowOk ? 1 : 0}`);
  }
};
