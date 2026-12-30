type CreateItem = {
  name: string;
  count: number;
  note?: string;
};

export default {
  async fetch(req: Request): Promise<Response> {
    let item: CreateItem = { name: "", count: 0 };
    try {
      item = JSON.parse(req.body);
    } catch (e) {
      return Response.json({ error: e.name }, { status: 400 });
    }
    const headers = new Headers({ "x-item-name": item.name });
    return Response.json({ item, headerName: headers.get("x-item-name") ?? "" }, { status: 201 });
  },
};
