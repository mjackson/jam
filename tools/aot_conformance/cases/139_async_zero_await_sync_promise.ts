const log: string[] = [];

async function syncVal(x: number): Promise<number> {
  log.push("syncVal:" + String(x));
  return x * 2;
}

async function syncThrow(msg: string): Promise<number> {
  log.push("syncThrow:start");
  throw new Error(msg);
}

async function customThenable(): Promise<string> {
  const thenable = {
    then(resolve: (v: string) => void): void {
      log.push("thenable:run");
      resolve("thenable-ok");
    },
  };
  return thenable as unknown as Promise<string>;
}

async function runOrder(): Promise<string> {
  log.length = 0;

  const p1 = syncVal(21);
  log.push("after-syncVal");

  const p2 = syncThrow("boom");
  log.push("after-syncThrow");

  const p3 = customThenable();
  log.push("after-thenable");

  const results: string[] = [];
  Promise.resolve().then(() => {
    log.push("microtask:sibling");
  });

  const v1 = await p1;
  results.push("v1=" + String(v1));

  let errMsg = "";
  try {
    await p2;
  } catch (e) {
    errMsg = e instanceof Error ? e.message : String(e);
  }
  results.push("err=" + errMsg);

  const v3 = await p3;
  results.push("v3=" + v3);

  let caughtThen = "";
  await syncThrow("catch-me").catch((e: Error) => {
    caughtThen = e.message;
  });
  results.push("caught=" + caughtThen);

  return JSON.stringify({ results, log });
}

export default {
  async fetch(_req: Request): Promise<Response> {
    return new Response(await runOrder(), {
      headers: { "content-type": "application/json" },
    });
  },
};
