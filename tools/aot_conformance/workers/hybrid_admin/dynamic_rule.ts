export function describeTag(tag: string): string {
  const norm = tag.trim().toLowerCase();
  if (norm.length === 0) return "anon";
  return "tag:" + norm;
}
