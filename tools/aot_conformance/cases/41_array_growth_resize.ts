export default {
  async fetch(req: Request): Promise<Response> {
    const nums: number[] = [];
    const strs: string[] = [];
    for (let i = 0; i < 50; i++) {
      nums.push(i * 2);
      strs.push("s" + i);
    }
    let sum = 0;
    for (const n of nums) { sum += n; }
    return new Response(JSON.stringify({ nlen: nums.length, slen: strs.length, sum, last: strs[49] }));
  }
};
