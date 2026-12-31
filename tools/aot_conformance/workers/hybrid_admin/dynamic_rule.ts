export function describeTag(tag: string): string {
  const re = new RegExp("^\\s+|\\s+$", "g");
  const norm = tag.replace(re, "").toLowerCase();
  if (norm.length === 0) return "anon";
  return "tag:" + norm;
}
