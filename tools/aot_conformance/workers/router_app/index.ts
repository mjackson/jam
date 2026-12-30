import { routeRequest } from "./routes";

export default {
  async fetch(req: Request): Promise<Response> {
    return routeRequest(req.method, req.url);
  },
};
