async function delayTick(): Promise<void> {
  await new Promise((resolve) => setTimeout(resolve, 0));
}

export default {
  async fetch(req: Request): Promise<Response> {
    let acc = 0;
    for (let i = 1; i <= 3; i++) {
      await new Promise((r) => setTimeout(() => r(), 0));
      await delayTick();
      acc += i * 10;
    }
    return Response.json({ acc });
  }
};
