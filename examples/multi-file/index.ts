import config from "./config.json";
import { withTax } from "./math";

export default {
  async fetch(req: Request): Promise<Response> {
    const url = new URL(req.url, "http://localhost");
    const amount = Number(url.searchParams.get("amount") ?? "0");
    const total = withTax(amount, config.taxRate);
    return new Response(
      JSON.stringify({ service: config.service, amount, total }),
      { status: 200, headers: { "content-type": "application/json; charset=utf-8" } },
    );
  },
};
