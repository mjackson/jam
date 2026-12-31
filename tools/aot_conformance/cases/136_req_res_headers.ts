export default {
  async fetch(req: Request): Promise<Response> {
    const miss = req.headers.get("x-missing");
    const hasMiss = req.headers.has("x-missing");
    const aliased = req.headers;
    const aliasedMiss = aliased.get("x-other");
    return new Response(
      JSON.stringify({ miss, hasMiss, aliasedMiss, url: req.url }),
      {
        status: 201,
        headers: {
          "content-type": "application/json",
          "cache-control": "no-store",
          "x-custom": "jam-aot",
        },
      },
    );
  },
};
