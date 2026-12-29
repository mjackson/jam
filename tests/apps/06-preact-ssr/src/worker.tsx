/** @jsx h */
/** @jsxFrag Fragment */
import { h, Fragment } from "preact";
import render from "preact-render-to-string";

function Card({ title, count }: { title: string; count: number }) {
  return (
    <section class="card">
      <h1>{title}</h1>
      <>
        <span>{count}</span>
      </>
    </section>
  );
}

export default {
  async fetch(req: Request): Promise<Response> {
    const u = new URL(req.url, "http://127.0.0.1");
    const title = u.searchParams.get("title") ?? "Jam";
    const count = Number(u.searchParams.get("count") ?? "3");
    const html = render(<Card title={title} count={count} />);
    return new Response(html, { status: 200 });
  },
};
