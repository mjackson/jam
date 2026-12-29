import { Hono } from "hono/tiny";
import { cors } from "hono/cors";

const app = new Hono();
app.use("*", cors());
app.get("/hello/:name", (c) => c.json({ greeting: `hi ${c.req.param("name")}` }));

export default app;
