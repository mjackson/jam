export default {
  async fetch(req: Request): Promise<Response> {
    const h = new Headers({ "x-role": "guest", "authorization": "Basic " + btoa("ada:secret") });
    const role = h.get("X-Role") ?? "anon";
    const auth = h.get("authorization") ?? "";
    if (!auth.startsWith("Basic ")) {
      const redir = Response.redirect("https://example.com/login", 302);
      return Response.json({ redirectTo: redir.headers.get("location") ?? "", status: redir.status }, { status: redir.status });
    }
    const decoded = atob(auth.slice(6));
    return Response.json({ role, user: decoded.split(":")[0], method: req.method });
  },
};
