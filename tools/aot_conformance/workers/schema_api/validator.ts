import type { UserPayload, ValidationResult } from "./types";

export function checkEmail(email: string): boolean {
  const re = /^[a-z0-9._-]+@[a-z0-9.-]+\.[a-z]{2,}$/i;
  return re.test(email);
}

export function validateUser(u: UserPayload): ValidationResult {
  const emailOk = checkEmail(u.email);
  const ageOk = u.age >= 18 && u.age <= 120;
  return {
    valid: emailOk && ageOk,
    emailOk,
    ageOk,
    role: u.role ?? "member",
  };
}
