function slugify(title: string): string {
  const cleaned = title
    .trimStart()
    .trimEnd()
    .toLowerCase()
    .replaceAll(/[^a-z0-9]+/g, "-");
  return cleaned.replace(/^-+/, "").replace(/-+$/, "");
}

function formatCode(prefix: string, num: string): string {
  return `${prefix.toUpperCase()}-${num.padStart(4, "0")}`;
}

export default {
  async fetch(_req: Request): Promise<Response> {
    const s1 = slugify("  Hello, World! 2026  ");
    const s2 = slugify("  Jam   AOT: Fast & Safe! ");
    const code = formatCode("jam", "7");
    const hasVer = s1.includes("2026", 5);
    const tailIdx = s2.lastIndexOf("-");
    const lastPart = s2.substring(tailIdx + 1);
    const okSlug = /^[a-z0-9-]+$/.test(s1);
    const okCode = /^JAM-\d{4}$/.test(code);

    return Response.json({ s1, s2, code, hasVer, tailIdx, lastPart, okSlug, okCode });
  },
};
