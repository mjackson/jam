# Design-Principles Decision Cases

Recorded precedents from real Jam engineering decisions and PR-review overrides, used to calibrate and evaluate agents applying [design-principles](../SKILL.md).

Only real decisions made in Jam belong here — no synthetic or hypothetical strawman cases.

## Cases

<!-- Add real Jam decisions and PR-review overrides here using the template below. -->

## Case Template

```markdown
### Case N — <short title>

- **Scenario:** <the concrete tradeoff or PR question>
- **Decision:** <Reject | Defer | Adapt | Proceed with conditions> — <what was chosen>
- **Governing Principle(s) & Tie-Breaker:** <P# / priority tier reasoning>
- **Empirical Check / Source PR:** <command/evidence used and PR or commit reference>
```

## Running an Offline Eval Pass

Once real cases are recorded above:

1. **Present cases cold:** Give a fresh eval agent one or more scenarios with [design-principles](../SKILL.md) loaded (without showing this file).
2. **Grade the response:** Check that the agent reaches the recorded decision, cites the governing principle(s) and tie-breaker hierarchy, and identifies the right empirical check.
3. **Harvest from PR reviews:** Periodically (never mid-goal-loop), review merged/closed PR comments and **Principle Notes** bullets where a human corrected an agent decision, and append those real scenarios here in a dedicated small PR.
