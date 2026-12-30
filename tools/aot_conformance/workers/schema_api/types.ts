export type UserPayload = {
  email: string;
  age: number;
  role?: string;
};

export type ValidationResult = {
  valid: boolean;
  emailOk: boolean;
  ageOk: boolean;
  role: string;
};
