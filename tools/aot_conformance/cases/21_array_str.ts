export default {
  async fetch(req: Request): Promise<Response> {
    const tags: string[] = ["alpha", "beta"];
    tags.push("gamma");
    tags[0] = "A";
    return new Response(JSON.stringify(tags));
  }
};
