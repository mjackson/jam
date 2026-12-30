export default {
  async fetch(req: Request): Promise<Response> {
    const nums = [10, 20, 30, 40, 50];
    const s1 = nums.slice(1, 4);
    const s2 = nums.slice(-2);
    const s3 = nums.slice(-100, 2.9);
    const s4 = nums.slice(NaN, Infinity);
    const nanArr = [1, NaN, 3];
    const hasNan = nanArr.includes(NaN);
    const idxNan = nanArr.indexOf(NaN);
    const idx30 = nums.indexOf(30);
    const idx30From = nums.indexOf(30, 3);
    const has40 = nums.includes(40, -2);
    const strs = ["alpha", "beta", "gamma"];
    const strIdx = strs.indexOf("beta");
    const strInc = strs.includes("gamma", -1);
    const rev = [1, 2, 3, 4].reverse();
    const filled = [0, 0, 0, 0, 0].fill(9, 1, 4);
    const fi = nums.findIndex((x: number) => x > 25);
    const fiMiss = nums.findIndex((x: number) => x > 999);
    const u8 = new Uint8Array([5, 10, 15, 20, 25]);
    const u8Slice = u8.slice(1, -1);
    const u8Has = u8.includes(15);
    const u8Idx = u8.indexOf(20);
    u8.reverse();
    u8.fill(7, 0, 2);
    const oa = [1, 2, 3];
    const orderSlice = oa.slice(0, oa.push(4));
    const ob = [1, 2, 3];
    ob.fill(9, 0, ob.push(4));
    const oc = [1, 2];
    const orderIdx = oc.indexOf(99, oc.push(99));
    return Response.json({
      s1, s2, s3, s4,
      hasNan, idxNan, idx30, idx30From, has40,
      strIdx, strInc, rev, filled, fi, fiMiss,
      u8Slice: [u8Slice[0], u8Slice[1], u8Slice[2]],
      u8Has, u8Idx,
      u8After: [u8[0], u8[1], u8[2], u8[3], u8[4]],
      orderSlice, ob, orderIdx,
    });
  }
};
