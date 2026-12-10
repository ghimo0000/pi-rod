# pi-rod

A skill that has a small local model write the code, with a stronger coding agent directing.

The master is any coding agent that can load skills: `$MASTER_AGENT` running `$MASTER_MODEL`. The lanes are always [pi](https://pi.dev/), running `$PI_MODEL`.

- **You** say what you want and make the decisions.
- **The master** agrees the plan with you, writes the contracts, tests and instructions for each task, answers questions and checks all the work.
- **pi**, the command-line coding agent, writes the code with the local model, in up to four parallel sessions called *lanes*.

The point is to move code writing onto a free, fast model without losing quality. A small model handles a well-bounded task well, but it fills gaps in its instructions on its own and delivers code that passes the tests and then doesn't work. The skill reduces these errors in two ways: instructions with no gaps, whose checks fail when the work is wrong, and a review by the master that doesn't trust green tests.

It works on new and existing projects.

## Usage

In your coding agent, from the project folder:

```
/pi-rod <what you want to do>
```

The skill never starts on its own: you decide when to use it.

1. **Start.** The master explores the project, proposes a plan and asks you closed questions about the decisions that are yours to make. Then it turns the agreement into contracts, tests and notes for pi.
2. **Plan.** Before touching the code, the master sends you a readable plan: what will be done and why, what it prepares itself, what each lane will do and in which order, how long it takes. Nothing starts until you approve it.
3. **Lane rounds.** The lanes work in parallel, each on its own files.
4. **Wrap-up.** The master verifies everything first-hand (build, tests, running services, browser) and gives you a summary: outcome, checks, problems found and whose cause they were, open limitations.

The master never commits: the changes stay in your folder for you to review.

## How it works

```
           you
           │  decisions
           ▼
        master ── contracts, tests, briefs ──►  lane A  lane B  lane C  lane D   (pi + local model)
           ▲                                      │      │      │      │
           ├────── help requests (Hn) ◄───────────┤      │      │      │
           ├────── REPLY / CORRECTION ───────────►│      │      │      │
           └────── end-of-turn REPORT ◄───────────┴──────┴──────┴──────┘
                   → the master re-verifies everything
```

- **A lane is a pi session** started in non-interactive mode (`-p`), with a name. It receives a *brief*: goal, files it may touch, files to read, steps, and completion criteria written as commands with their expected result.
- **Help requests.** When a piece of data is missing, when brief, contract and tests contradict each other, when the cause of an error lies outside its files (a busy port or a stopped service included), or when the same error survives two attempts, the lane doesn't decide alone. It writes a request to `tmp/pi-rod/help/<lane>/Hn.md` and ends its turn, or carries on stating its assumption.
- **Replies.** The master replies by resuming the lane's session (`REPLY Hn`), with all its context. If it finds a problem during review it sends a `CORRECTION`. After two ineffective corrections on the same point it changes approach.
- **Counter.** At the end of every command result the lane sees a line of plain numbers: step, context used, minutes elapsed out of the turn limit. It helps the lane avoid being cut off by the limit before writing its report. See [Counter](#counter).
- **Trace.** `scripts/trace.sh` turns pi's session files into one line per event: messages received, commands, text written by the model, failed commands. It writes nothing. The lane's log holds only its final answer, so for a lane cut off by the limit the trace is the only record of what it did.
- **Report.** Every turn ends with a fixed-format `REPORT`: status, files changed, result of each criterion, requests, assumptions, open issues. The master treats it as a list of claims to verify.

### What pi sees

| Where | What | Written by |
|---|---|---|
| system prompt: `pi/executor-prompt.md` | role, fixed rules (no git writes, temporary files in `tmp/`), when to ask for help, report format | the skill |
| system prompt: `tmp/pi-rod/project.md` | project conventions, commands and sources of truth | the master, once per project |
| first message: `tmp/pi-rod/brief/common.md` | context for the round | the master |
| first message: the lane's brief | the task | the master |

Three choices worth noting:
- **The rules live in the system prompt.** When pi compacts a long session, the first message gets summarized while the system prompt stays intact.
- **pi is started with `--no-context-files`.** That way it doesn't read the repo's agent context files (`AGENTS.md`, `CLAUDE.md`, …), which in an existing project are written for other agents and may contradict the protocol (for example "commit after every change"). Claude copies whatever is needed into `project.md`. The repo files are left untouched.
- **Each rule lives in one place only.** If the same rule appears in two places in different words, the model follows one of them at random.

### Counter

Each lane turn has a time limit (`PI_LIMIT`, 45 minutes by default). When it runs out,
the lane is stopped and its report is lost. So after every command the lane sees one line:

    [counter] step 12 · context 41k/128k (32%) · 9 min elapsed of 45

This tells it how much time and context it has left, so it can wrap up and write its
report before the limit. Only numbers, no advice: the idea comes from the *meter* in
[Freehand](https://arxiv.org/abs/2612.02442).

## Requirements

- A coding agent that can load skills (`SKILL.md`), as master.
- [pi](https://pi.dev/) ≥ 1.8.0 in the `PATH` (on macOS: `brew install pi-coding-agent`).
- A model pi can reach, for example a local server compatible with the OpenAI API.
- bash, git. macOS or Linux.

## Installation

1. **The skill.** Copy this folder to `$SKILLS_DIR/pi-rod/`, where `$SKILLS_DIR` is your coding agent's skills folder (user-wide or per project).
2. **The model in pi.** The server is configured in pi, not in the skill. Add the provider to `~/.pi/agent/models.json`, for example:
   ```json
   {
     "providers": {
       "local": {
         "baseUrl": "http://<host>:<port>/v1",
         "api": "openai-completions",
         "apiKey": "<key or placeholder>",
         "models": [
           { "id": "<model-id>", "reasoning": true, "contextWindow": 128000, "maxTokens": 32768,
             "input": ["text"], "cost": { "input": 0, "output": 0, "cacheRead": 0, "cacheWrite": 0 } }
         ]
       }
     }
   }
   ```
   Check that it shows up in `pi --list-models`.
3. **Which model the skill uses.** Copy `config.example.sh` to `~/.config/pi-rod/config.sh` and set `PI_MODEL` (as `provider/id`). There you can also set the reasoning level (`PI_THINKING`), the per-turn limit in minutes (`PI_LIMIT`, default 45) and a different pi configuration folder (`PI_AGENT_DIR`). The same variables set in the environment take precedence.
4. **Test.** `$SKILLS_DIR/pi-rod/scripts/check-model.sh` must print `OK`.

## Skill files

The main folder and `scripts/` are for people and the master; `pi/` holds everything pi receives.

| File | For | Purpose |
|---|---|---|
| `README.md` | people | this document |
| `SKILL.md` | master | the operating procedure: phases, commands, brief template, reply templates, review checks |
| `executor-profile.md` | master | how the executor behaves: what it does well, where it goes wrong, how to prevent it in the brief and catch it in review. Each entry says which model it was observed with |
| `config.example.sh` | people | template for `~/.config/pi-rod/config.sh` |
| `scripts/launch.sh` | master | starts a lane with its brief |
| `scripts/reply.sh` | master | resumes a stopped lane with a REPLY or a CORRECTION |
| `scripts/wait.sh` | master | waits for the first event (help request, stopped lane, timeout) without polling |
| `scripts/status.sh` | master | overview of all lanes |
| `scripts/trace.sh` | master | what the lanes did, one line per step, read from pi's sessions |
| `scripts/check-model.sh` | everyone | checks that pi and the model respond |
| `scripts/_common.sh` | scripts | configuration, pi arguments, time limit |
| `pi/executor-prompt.md` | pi | the lanes' system prompt |
| `pi/meter.ts` | pi | extension loaded in every lane: after each command it appends a `[counter]` line with step, context used and minutes elapsed out of `PI_LIMIT` |
| `pi/ask.sh` | pi | sends a help request, numbered and written atomically |

In the project the skill works only in `tmp/pi-rod/`, which is excluded from git via `.git/info/exclude`: `project.md`, briefs, replies, logs, pi sessions, help requests.

## Changing the model

Change `PI_MODEL` in `~/.config/pi-rod/config.sh`, or, for a single round, in the environment. The protocol doesn't depend on the model. The executor profile, on the other hand, was observed on specific models: with a new model its entries are hypotheses. Run a few trial rounds on a repo with known traps (a missing piece of data, a test that contradicts the contract, a bug outside the scope) before using it on a real project, then update the profile.

## What the trials show

Trials of 9 December 2026 with qwen4-35b-a3b, run with an earlier Italian version of the prompts. The current English prompts have not been trialled yet.

- **Test bench:** a small Python library with four lanes, three of them with a planted trap (missing data, a test that contradicts the contract, a bug outside the scope).
  - The lane missing the VAT rates invented them in 3 rounds out of 3, with different values each time. Once the executor prompt spelled out when to ask, it asked for help in 5 rounds out of 5.
  - With the counter, behaviour was unchanged: the three trapped lanes asked for help, the fourth completed, no file outside the scope. Its effect near the time limit is untested, because bench turns lasted 1–5 minutes.
- **New application:** library loan management, with Postgres, two C# APIs, nginx serving an internal and a public page, and a history generator.
  - 5 lanes in 2 rounds, about 40 minutes in all.
  - 1 help request, justified, and 5 corrections, all effective at the first attempt.
  - 3 of the 5 problems were in the master's contracts or tests, and the protocol brought them out.
  - One bug got past both the lanes and the review: "today" computed in UTC inside the containers. Since then the contract must say where "today" comes from.

## Known limitations

- Whether the protocol holds after many compactions of a pi session hasn't been shown yet.
- The review is only as good as the master's contracts and checks: what no check covers can slip through.
- Lanes share the machine, so shared ports, databases and builds can clash. When that happens the lane asks for help and the master decides.
