interface Meta {
  ok: boolean;
  count: number;
}
interface Payload {
  title: string;
  meta: Meta;
}
async function buildPayload(t: string): Promise<Payload> {
  const meta: Meta = { ok: true, count: 3 };
  return { title: t, meta: meta };
}
export default {
  async fetch(req: Request): Promise<Response> {
    const p = await buildPayload("jam");
    return new Response(JSON.stringify(p));
  }
};
