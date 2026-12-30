function testReturnFinally(): string {
  let trace = "";
  try {
    trace += "try";
    return trace;
  } finally {
    trace += "|fin";
  }
}

function testOverrideFinally(): number {
  try {
    return 1;
  } finally {
    return 9;
  }
}

export default {
  async fetch(req: Request): Promise<Response> {
    const r1 = testReturnFinally();
    const r2 = testOverrideFinally();
    let loopTrace = "";
    for (let i = 0; i < 4; i++) {
      try {
        loopTrace += i;
        if (i === 1) continue;
        if (i === 2) break;
      } finally {
        loopTrace += "f";
      }
      loopTrace += ".";
    }
    let rethrowTrace = "";
    try {
      try {
        throw new Error("inner");
      } catch (e) {
        rethrowTrace += "c1:" + e.message;
        throw e;
      } finally {
        rethrowTrace += "|f1";
      }
    } catch (e2) {
      rethrowTrace += "|c2:" + e2.message;
    }
    return Response.json({ r1, r2, loopTrace, rethrowTrace });
  }
};
