# Executor profile

How the executor behaves under `pi/executor-prompt.md`. Read before writing briefs and before reviewing. Entries were observed on the model in brackets; on any other model treat them as hypotheses.

## Strengths

- **Bounded tasks.** Given a contract, a file to imitate and ready-made checks, it reads first, stays in scope and runs the criteria. An API of ~10 endpoints takes 3–17 minutes. [qwen4-35b-a3b]
- **Asks when blocked by something outside its control** (wrong test, out-of-scope bug, criterion that conflicts with the contract), with a correct analysis and no workaround. [qwen4-35b-a3b]
- **Flags contract defects instead of fixing them.** Review: read the notes at the bottom of the REPORT too. [qwen4-35b-a3b]

## Failure modes

| Behaviour | Prevent in the brief | Catch in review |
|---|---|---|
| Fills gaps with plausible invented values (e.g. tax rates) while tests stay green. Asks most of the time, not always. | Every value, name and format it needs is written down. | Read "Assumptions made"; look in the diff for constants and tables not taken from the contract. |
| Ignores instructions that have no check, and the code comment claims otherwise. | Every instruction that matters has a check. | Comments are not proof: verify unchecked instructions in the code. |
| Obeys absolute orders literally ("immediately", "only", "nothing else"), even leaving known-wrong code. | Write the sequence of actions, not bans. Same for REPLY and CORRECTION. | — |
| Green build that fails at runtime (SQL aliases, untyped nulls, missing root component, integer overflow). | At least one criterion on real behaviour: running service, curl, page. | Own smoke and E2E tests plus hand-tried edge cases; in queries check aliases, units, time zones, join double counts. |
| Leaves bugs in code paths its test data never reach (e.g. the tail of an unrolled loop, on sizes that are a multiple of the block), with every check green. | Test data that goes through every path: sizes off the block, empty, one element. | Build a made-up input that goes through each path the diff adds. |

All failure modes observed on qwen4-35b-a3b.
