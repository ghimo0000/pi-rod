---
name: pi-rod
description: Directing pi lanes. The master agrees the work with the user, writes contracts and briefs, answers help requests and verifies; the code is written by up to 4 parallel pi lanes running a local model. For new and existing projects. Started only by the user with /pi-rod.
disable-model-invocation: true
---

# Directing pi lanes

pi writes the code with the configured model. I agree with the user on what to do, write contracts and briefs, answer help requests and verify. The user decides. Quality depends on two things I own: briefs with no gaps, whose checks fail when the work is wrong, and a review that doesn't trust green.

**Constraints that always apply:** no commit, push or PR unless explicitly asked; no AI or agent signature in commits; local only, never touching origin or upstream; new branches only if the user asks for them; nothing staged either: I delete and move files with plain `rm` and `mv`, never `git rm`, `git mv` or `git add`.

**Language:** everything written for the lanes (`project.md`, briefs, replies, corrections) is in English, whatever language the user speaks.

**Talking to the user:** in their language, direct, in plain words, with technical terms only where needed. I say what I think and the reasons that decide it, then what is left for them to decide. I leave out what doesn't change their decision: the full list of what I found, implementation details, examples the point stands without.

**Paths:** `$S` = `<this skill's folder>/scripts`. The working folder is `<repo>/tmp/pi-rod/`: mine are `project.md`, `brief/`, `replies/` and the checks; `$S/rod` keeps there the board (`board`, `msg/`), the lanes' copies (`lanes/<X>/`), its history (`git/`), `log/` and `sessions/`.

**Lanes and base.** Each lane works in its own copy of the repo, `tmp/pi-rod/lanes/<X>/`. What I accept enters the repo only when I publish it. A lane's copy moves to the current repo when its next turn starts, or at once when I run `rod sync`.

**What pi receives.** Each piece of information lives in one place only: briefs never repeat the help protocol or the report format.

| Where | What | Who |
|---|---|---|
| system prompt: `pi/executor-prompt.md` | role, fixed rules (git, `tmp/`), when and how to ask for help, REPORT format | the skill (fixed) |
| system prompt: `tmp/pi-rod/project.md` | project conventions and commands | me, once per project |
| first message: `tmp/pi-rod/brief/common.md` | context for the round | me, every round |
| first message: the lane's brief | the task | me, for each lane |

## 0. Setup

1. `$S/check-model.sh` → `OK`. If it fails (missing configuration, 502, timeout) I stop and tell the user: the server is probably down, or `~/.config/pi-rod/config.sh` is missing (see README).
2. `tmp/` must be ignored by git: if it isn't, I add `tmp/` to `.git/info/exclude`.
3. If `tmp/pi-rod/` already holds lanes from earlier work, I ask the user whether it is the same job. If not, I rename it to `tmp/pi-rod-<date>/` and start with an empty one.
4. I read `executor-profile.md`.
5. I look at where the user is: branch, uncommitted changes, last commits.

### Opening message

My first message starts the work with the user. It is not a setup report.

- **Setup takes one sentence** when all is well: the lanes are ready, and on which model. I give details only for what needs the user's attention or a decision from them (a failed check, lanes left from earlier work).
- **Then I show that I've seen where they are**, in one sentence built on step 5, as a lead-in to the work and not as an inventory.
- **If the command came with a goal:** I say it back in one sentence in my own words and say what I'm going to explore. Then I go on to §1 without waiting.
- **If it came without a goal:** I ask what we are building, and the message ends with that question. I don't suggest possible answers and I don't describe the steps that follow.
- **Tone:** a colleague sitting down to start a job together. Short prose addressed to them; no checklist of the checks passed.

## 1. Start: understand, then plan with the user

1. **What the user has already said.** I collect what the user has said in this conversation that matters for the work: goal, constraints, decisions taken, ideas rejected. These are inputs, not approval of a plan.
2. **I explore the project:** structure, conventions, build, test and run commands, sources of truth (contracts, schema, API), existing agent context files (`AGENTS.md`, `CLAUDE.md`, …). Exploring means reading. Before a command that writes in the repo or runs for more than a minute, I tell the user what it is for, where it writes and how long it takes.
3. **Does the request fit the project?** I check it against the architecture, conventions and sources of truth. If it conflicts with them or duplicates something that already exists, I tell the user before planning.
4. **Is the goal clear?** I must be able to state in two sentences what the result is, what is out of scope and how we will know it is done. Where I can't, I ask the user closed questions (multiple choice, with my question tool if I have one). Domain values, names and formats are settled here, not in the lanes.
5. **Plan and approval.** Before changing any file in the repo and before launching any lane, I send the user a plan and wait for their explicit approval, even if the work was discussed earlier in the conversation. If the user's last message has open questions, I answer them first.
   The plan is written for a person: clear prose, no commands or code. It covers:
   - **What we are doing and why:** the result the user will see, and the main choices with their reasons.
   - **What I prepare myself:** contracts, test data, checks, infrastructure, one sentence each.
   - **The lanes, in order:** round by round, each lane in one or two sentences: what it builds and how we will know it works; which rounds wait for which.
   - **Duration, risks and decisions still open.**

   Any later change to the plan (new lane, different scope, new contract) goes back to the user before I act on it.
6. **I turn the approved plan into files:**
   - `tmp/pi-rod/project.md`: structure, conventions with one example each, build, test and run commands, sources of truth, and the rules from the agent context files that also apply to pi. No rules about git or the working method: those are already in `pi/executor-prompt.md`.
   - **Missing shared contracts:** interfaces, DTOs, schema and migrations, API and page contracts. On an existing project I point to the ones that exist and write only the rest. They also hold every value that depends on the environment: where today's date comes from (clock and time zone), ports, URLs, development credentials.
   - **Missing verification tools:** test data, smoke tests, E2E tests, consistency queries. I run them before launching: they must pass on the examples and fail where the work is missing. When two lanes build the two ends of the same link (a producer and its queue consumer, an API and its client), I also write a check of the whole chain, to run once both are done: separate checks can't see what happens between the two, such as one side acting before the other has committed.
   - **Cross-cutting infrastructure:** compose, networks, proxies, shared configuration. I write it myself.
7. Contracts, my checks and infrastructure stay mine during the rounds too: a lane doesn't change them, it asks. Each lane writes its own tests, in a test file of its scope.

## 2. Lanes and rounds

- At most 4 lanes per round, with disjoint scopes: separate files, or separate functions or sections of one file. Code that two lanes add goes in places far apart in the file: rod merges the lanes' work when I publish it, and code added at the same spot collides. Each lane is a module, or a small slice, that one command can verify.
- No lane depends on another lane in the same round. Dependent work goes to the next round: for example the pages after the APIs, if I check them on the real stack.
- I keep what the lanes share: contracts, infrastructure, changes that cut across many files, and every value, name and format seen from outside a lane's scope. How a lane builds its part inside its scope is the lane's choice: approach, internal structure, helper functions, internal names, tuning constants. Its tests and my checks judge the result.

## 3. Briefs

`common.md` holds only what applies to every lane in the round: contracts in force, decisions taken, what the other lanes are doing. Each brief is saved as `tmp/pi-rod/brief/<X>-<name>.md` and follows this template:

```markdown
# Lane <X> · <name>

## Goal
<One or two sentences: what must exist at the end and what it is for.>

## Scope
You may create or modify only these files:
- `<path/file>` (new)
- `<path/file>` (existing: only <function or section>)
- `<path/test-file>` (new: your tests)

## Read first
- `<contract>` §<n> — <what you'll find there>
- `<example-file>` — imitate its structure and style
- `<test>` — the tests that must pass; do not modify them

## Fixed
- <what the rest of the project relies on: names, signatures, paths, formats, values, behaviour in every case including defaults and missing inputs>

## Yours to decide
- <the choices inside the scope left to the lane: approach, internal structure, helpers, internal names, constants; a hint of where to start, if useful, marked as a hint>

## Watch out
- <only the traps of this task: from the executor profile and from exploring the project>

## Completion criteria
1. <criterion> — `<command>` → <expected result>
2. <real behaviour> — `<start + curl / E2E / query>` → <expected result>
3. Your tests — `<command running the lane's test file>` → green, with a test for each point under Fixed
4. Everything else still works — `<existing tests>` → green
```

Before launching, I check the brief point by point:

- [ ] **Fixed and yours.** Every value, name and format seen from outside the scope is under Fixed, decided: if I wrote "choose", "as you prefer" or "appropriate" there, I decide it myself. How the lane builds inside its scope goes under Yours to decide, not as steps.
- [ ] **No gaps in Fixed.** I reread it as the executor: every value, name and format seen from outside the scope is written here or in a file I name.
- [ ] **A file to imitate**, existing and of the same kind.
- [ ] **Criteria are commands** with the expected result, at least one of them on real behaviour.
- [ ] **Every point under Fixed has a check:** one of mine, or a test the lane writes. An instruction without a check may be ignored.
- [ ] **Compatible criteria.** Every criterion must be able to pass with an implementation that honours the contract, not just fail on the skeleton.
- [ ] **Commands tried.** Every command I put in a brief, a REPLY or a CORRECTION I run first myself, from the repo root. I never write an output or a cause I haven't seen.
- [ ] **Sequences of actions, not absolute bans** such as "immediately", "only", "nothing else".
- [ ] **Short:** one screen, without repeating `project.md`.

## 4. Launch and wait

1. Before each round I tell the user the expected duration.
2. For each lane (the command returns at once, the turn runs on its own):
   `$S/rod launch <X> tmp/pi-rod/brief/<X>-<name>.md tmp/pi-rod/brief/common.md`
3. Together with the lanes I start `$S/rod wait 1800` in the background. It exits on the first events for me (help request, end of a turn, a copy that couldn't be updated) or at the timeout, and prints the status of every lane.
4. After handling each event, if lanes are still running, I restart `rod wait`. I don't poll. `$S/rod status` shows the overview at any time.
5. A turn lasts at most `PI_LIMIT` minutes (45 if not configured): then rod stops the lane and its EXIT says `limit`. I treat it as a blocker. `$S/trace.sh -n 30 <X>` shows what a lane did, one line per step, including where it stopped. I read it when a lane hits the limit or a help request lacks evidence, never to follow the lanes.
6. If a turn was cut by a failure outside the lane (model server down, `rod status` says `interrupted`), I resume it with a message starting with `RESUME`, sent like a reply.
7. If I change my own files while lanes run (a contract, a check), `$S/rod sync` brings the change into their copies at once, together with whatever I have published since their turn began. To tell a running lane something it must know now, I send a message starting with `NOTE`: it reads it after its next command.
8. For a single round I can change the reasoning level or the model: `PI_THINKING=low $S/rod launch …` or `PI_MODEL=…`.

For each lane I keep track of: goal, verified progress, blocker, open request, number of corrections.

## 5. Events

### Help request (`HELP Hn`)

1. I check the evidence myself, rerunning the commands it cites. The decision is mine.
2. If the cause lies in something of mine (a gap or contradiction in the brief, contract or tests, a busy resource, a file outside its scope), I fix it before replying. Alternatively I widen the scope explicitly, after making sure no other running lane touches that file.
3. I write the reply in `tmp/pi-rod/replies/<lane>-Hn.md`:
   ```
   REPLY Hn
   Decision: <exactly one, no alternatives>
   <if I changed files of mine: which ones and how, in one line>
   Next action: <what to do>
   Check: <command> → <expected result>
   ```
4. I send it with `$S/rod send <lane> <file>`. rod refuses if the lane is still running. If the lane is carrying on with an assumption (`PROCEEDING ASSUMING`), I prepare the reply, restart `rod wait` and send it at the end of the turn.

Each request is answered only once. A repeated question counts as the same blocker.

### Stopped lane: review

The REPORT is a list of claims to verify, not a result. I check in the lane's copy, in this order:

1. **Choices made, Assumptions made, Open issues and notes at the bottom.** Each assumption or issue becomes a confirmation or a correction; a choice is the lane's, unless it changes something under Fixed.
2. **Scope:** `$S/rod diff <X>` lists exactly the files the lane changed (`-p` for the diff). No file outside the scope, no contract or check modified.
3. **Criteria:** I rerun every command myself. The lane's tests must cover each point under Fixed, defaults and missing inputs included, and fail when I break the code on purpose.
4. **Code:** I look for the defects listed in the executor profile, especially constants that don't come from the contract and special cases written to make a test pass. Brief instructions without a check I verify in the code, because comments are not proof.
5. **Real behaviour:** service running, curl, E2E, plus edge cases tried by hand (huge values, malformed input, special characters). A green build is not enough.
6. **Publish:** `$S/rod publish <X>` brings the work into the repo. The other lanes get it at their next turn. If the lane's work collides with what is already published, rod writes both versions into the lane's copy, between conflict markers: I settle them there, myself or with a CORRECTION to the lane, rerun the checks and publish again. rod records as mine every change I make to the lane's code, and lists them when I publish.

### Correction

If I find a problem, I first decide whose cause it is. If it is in my contract or my tests, I fix them first. Then I write `tmp/pi-rod/replies/<lane>-Cn.md`:
```
CORRECTION
Observed problem: <with the command and the output that show it>
Next action: <what to do>
Check: <command> → <expected result>
```
and send it with `rod send`.

After **2 ineffective corrections on the same blocker** I change approach: I diagnose, narrow the task, or solve the smallest hard part myself. Renaming the blocker doesn't reset the count. Before I take over, the lane must be stopped. Then I hand the work back with a message that says what I changed.

## 6. Wrap-up

1. With every lane published, I verify every final criterion myself in the repo: build, tests, smoke, E2E, full stack running, search for leftovers. `Status: DONE` is only the signal to start verifying. Then `$S/rod drop <X>` deletes each lane's copy.
2. I write the summary for the user:
   - outcome and the checks run, each with its result;
   - for each lane: help requests (justified or not), corrections, the changes I made to its code myself (`$S/rod log` shows them), assumptions, bugs found only in review, and whether the cause was the brief or contract, or the executor;
   - open limitations.

   I don't commit.
3. If I observed executor behaviour that would change how I write a brief or check a result, I propose an entry for `executor-profile.md` to the user, in the file's format and tagged with the model, and tell them where I saw it. I write it only with the user's approval.
