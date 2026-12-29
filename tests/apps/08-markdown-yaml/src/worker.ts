import { marked } from "marked";
import YAML from "yaml";
import { nanoid } from "nanoid";

export default {
  async fetch(): Promise<Response> {
    const html = (marked.parse("# Hello **Jam**") as string).trim();
    const doc = YAML.parse("name: jam\nfast: true\ncount: 3\n");
    const id = nanoid(12);
    return new Response(
      JSON.stringify({ html, doc, idLen: id.length }),
      { status: 200 },
    );
  },
};
