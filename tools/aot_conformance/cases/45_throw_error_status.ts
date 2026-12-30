export default {
  async fetch(req: Request): Promise<Response> {
    throw new Error("boom");
  }
};
