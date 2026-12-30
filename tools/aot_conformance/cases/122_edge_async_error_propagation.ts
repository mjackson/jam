async function leafFail(): Promise<number> {
  await new Promise((resolve) => setTimeout(resolve, 1));
  throw new Error("boom");
}

async function midWrap(): Promise<number> {
  try {
    return await leafFail();
  } catch (e) {
    throw new Error("wrap:" + e.message);
  }
}

export default {
  async fetch(_req: Request): Promise<Response> {
    let msg = "";
    let finRan = false;
    try {
      const _v = await midWrap();
      msg = String(_v);
    } catch (e) {
      msg = e.message;
    } finally {
      finRan = true;
    }

    let allErr = "";
    try {
      await Promise.all([Promise.resolve(1), Promise.reject(new Error("all-fail"))]);
    } catch (e) {
      allErr = e.message;
    }

    return Response.json({ msg, finRan, allErr });
  },
};
