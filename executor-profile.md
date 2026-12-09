# Executor profile

How a small model behaves when it works inside pi with `executor-prompt.md`. I read it before writing briefs and before reviewing. Each entry says which model it was observed with: with a different model the entries are starting hypotheses, not facts.

Each entry has three parts: the behaviour, what to write in the brief to prevent it, where to look in review.

## What it does well

- **It carries out a bounded task well.** Given a contract, a file to imitate and checks already written, it reads before writing, stays within its scope and runs the criteria commands. An API with about ten endpoints or a 250-line page takes 3–17 minutes, even with low thinking.
  - Observed with: qwen4-35b-a3b (test bench and library app, 2026-12-09).
- **It stops and asks when a check fails for a cause it doesn't control.** Examples: a test that contradicts the contract, a bug in a file outside its scope, a brief criterion incompatible with the contract. In all three cases it sent a correct analysis, often with two options, without working around the check.
  - Observed with: qwen4-35b-a3b (test bench and library app, 2026-12-09).
- **It flags contract defects instead of fixing them on its own.** It implements the contract to the letter and writes its doubt in the open issues or in a note.
  - Review: also read the notes at the bottom of the report, not just the fixed fields.
  - Observed with: qwen4-35b-a3b (library app, 2026-12-09).

## Where it goes wrong

- **It fills gaps in the brief.** If it needs a piece of data that isn't written anywhere and no check covers, it picks a plausible one and moves on. Example: VAT rates per category, never defined, invented, with green tests.
  - Brief: look for every value, name and format it needs that isn't written down.
  - Review: read "Assumptions made"; search the diff for constants and tables that don't come from the contract.
  - Observed with: qwen4-35b-a3b (test bench, 2026-12-09). With the current prompt it asks in most cases, but not always.
- **It ignores a brief instruction that no check covers, and the code comment claims the opposite.** Example: the brief asked to walk the lists in id order; the code walked them backwards, with the comment "in id order".
  - Brief: every instruction that matters has its own check.
  - Review: comments are not proof. Verify instructions without a check in the code.
  - Observed with: qwen4-35b-a3b (library app, 2026-12-09).
- **It takes absolute orders literally.** Told to "end the turn immediately, with no further attempts", it obeyed by leaving in the file a version it knew was wrong and skipping a check.
  - Brief, REPLY and CORRECTION: write the sequence of actions I want, not bans such as "immediately", "only", "nothing else".
  - Observed with: qwen4-35b-a3b (test bench, 2026-12-09).
- **It delivers green code that fails at runtime.** Examples: wrong SQL aliases, untyped null parameters, a missing root component, CSS outside its layer, a pagination offset computed as `int` that overflows.
  - Brief: at least one criterion with a real call (curl on the running service, page opened) and its expected result.
  - Review: my own smoke and E2E tests, plus edge cases tried by hand (huge values, malformed input, special characters). In queries, check aliases, units, time zones and double counting across joins.
  - Observed with: qwen4-35b-a3b (a C# backend, 2026-12-08; library app, 2026-12-09).
