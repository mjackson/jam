async function leafFail(flag: boolean): Promise<number> {
  await new Promise((resolve) => setTimeout(resolve, 1));
  if (flag) {
    throw new TypeError("boom");
  }
  return 7;
}

async function mid(flag: boolean): Promise<number> {
  const v = await leafFail(flag);
  return v + 1;
}

export default {
  async fetch(_req: Request): Promise<Response> {
    let trace = "";
    let okVal = 0;
    let errName = "";
    let errMsg = "";
    try {
      okVal = await mid(false);
      await mid(true);
      trace += "unreachable";
    } catch (e) {
      errName = e.name;
      errMsg = e.message;
      trace += "catch:";
    } finally {
      trace += "finally";
    }
    let rejMsg = "";
    try {
      await Promise.reject(new RangeError("bad"));
    } catch (e) {
      rejMsg = e.name + ":" + e.message;
    }
    return Response.json({ okVal, errName, errMsg, trace, rejMsg });
  },
};
