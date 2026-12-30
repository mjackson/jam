export default {
  async fetch(_req: Request): Promise<Response> {
    const r = new Response('{"created":true}', {
      status: 201,
      statusText: "Created",
      headers: { "content-type": "application/json", "X-Id": "42" },
    });
    const bodyObj: { created: boolean } = await r.json();
    const r404 = new Response("missing", { status: 404, statusText: "Not Found" });
    const r404Text = await r404.text();
    const redir = Response.redirect("https://example.com/next?a=1", 301);

    let badStatus = "";
    try {
      const _b = new Response("x", { status: 199 });
      badStatus = String(_b.status);
    } catch (e) {
      badStatus = e.name;
    }

    let badRedir = "";
    try {
      const _rr = Response.redirect("https://example.com/", 200);
      badRedir = String(_rr.status);
    } catch (e) {
      badRedir = e.name;
    }

    return Response.json({
      status: r.status,
      ok: r.ok,
      statusText: r.statusText,
      ct: r.headers.get("content-type") ?? "",
      xid: r.headers.get("x-id") ?? "",
      created: bodyObj.created,
      r404Ok: r404.ok,
      r404Text,
      redirStatus: redir.status,
      redirLoc: redir.headers.get("location") ?? "",
      badStatus,
      badRedir,
    });
  },
};
