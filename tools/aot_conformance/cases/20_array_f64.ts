export default {
  async fetch(req: Request): Promise<Response> {
    const arr: number[] = [10, 20, 30];
    arr.push(40);
    arr[1] = 25;
    let sum = 0;
    for (const v of arr) {
      sum += v;
    }
    return new Response(JSON.stringify({ len: arr.length, sum: sum, items: arr }));
  }
};
