type Item = {
  id: number;
  name: string;
  active: boolean;
  tags: string[];
  note?: string;
};

type Payload = {
  user: string;
  emoji: string;
  items: Item[];
};

export default {
  async fetch(req: Request): Promise<Response> {
    const p: Payload = JSON.parse(req.body);
    const first = p.items[0];
    const second = p.items[1];
    return Response.json({
      user: p.user,
      emoji: p.emoji,
      emojiBytes: new TextEncoder().encode(p.emoji).byteLength,
      count: p.items.length,
      firstName: first.name,
      firstTags: first.tags.join("|"),
      firstNote: first.note ?? "missing",
      secondActive: second.active,
      secondNote: second.note ?? "none",
    });
  },
};
