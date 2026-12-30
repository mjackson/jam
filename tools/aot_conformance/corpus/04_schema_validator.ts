type UserInput = {
  email: string;
  age: number;
  tag?: string;
};

function isValidEmail(email: string): boolean {
  const re = /^[a-z0-9._-]+@[a-z0-9.-]+\.[a-z]{2,}$/i;
  return re.test(email);
}

export default {
  async fetch(req: Request): Promise<Response> {
    const raw = req.body;
    const u: UserInput = JSON.parse(raw);
    const okEmail = isValidEmail(u.email);
    const okAge = u.age >= 18 && u.age <= 120;
    const checks: boolean[] = [okEmail, okAge];
    const valid = checks.every((c: boolean) => c);
    return Response.json({ valid, okEmail, okAge, tag: u.tag ?? "none" });
  },
};
