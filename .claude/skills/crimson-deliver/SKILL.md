---
name: crimson-deliver
description: Delivers a Crimson task - technical interview, a preview the user approves, implementation and independent review by fresh agents, commits and a pull request. Use when the user runs /crimson-deliver with an issue number or a task description, asks to review work ("use crimson review"), or asks to resume a delivery.
argument-hint: <issue number | task text> | review [issue | what it should do] | resume [issue]
---

# /crimson-deliver

Input: `$ARGUMENTS`

One tab delivers one task. You talk with the user, decide with them and write the decisions down. Agents do the implementing and reviewing, so their code reading and build output stay out of this chat.

## Files

Each task has its own folder, `deliver/<issue number>/` under the folder `git rev-parse --path-format=absolute --git-common-dir` prints, which all worktrees share. Until the issue exists it is `deliver/draft-<short-name>/`; rename it once you have the number. Work with no issue is named after its branch. Give agents the folder's full path, `<folder>` below.

| File | Holds |
|---|---|
| `task.md` | `Step:`, `Issue:` and `Branch:` lines, the task and its "Done when" list, the user's decisions, the approved preview |
| `report.md` | written by the implementer |
| `review.md` | written by the reviewer |

Agents see only their prompt and these files, so write each decision into `task.md` as it is made. Keep old folders.

After an agent returns, check its file with `test -s`. If it is missing, run that agent once more telling it so, then tell the user. Don't write it yourself.

## Start

1. The working tree must be clean; otherwise ask.
2. An issue number: `gh issue view`, assign it to the user; the interview starts from it: show its requirements in a few lines and ask what is stale or wrong. Don't audit it first, but say so when the code you read contradicts it. A description needs no issue yet.

A **tiny change** (obvious, local, no decision to make) is done here, without interview or agents. Say that you are doing so. It still goes on a task branch, never on `main`, and is committed when the user says.

## Interview

The goal is a design both of you have tested, written down well enough that someone who never saw this chat can build it. It has two parts, in this order:

1. **Requirements:** the problem and why it matters, what the user wants to be able to do, what is out of scope, and how we know it is done.
2. **Technical design:** how it works inside.

For the technical part:

- Start from the code the user wants to write, then what is inside: data, ownership, when things run, what each option costs. Show real code.
- One question at a time, with concrete options and one recommendation with its cost.
- Check how the code works before proposing: read it yourself, and use an `Explore` agent only for a broad sweep. Say when a claim is unchecked.
- For anything touching the OS, hardware or a file format, ask whether a light library already does it.
- For a guard against a rare case, say what only it catches and what exists only because of it.

## Preview

Write it into `task.md`, short enough to read on one screen:

- **Files** that change and what changes in each.
- **New mechanisms** as real code, each with the alternative rejected and why.
- **Commits**, in order, each building on its own.
- **Risks**, including every assumption not checked.
- **For the implementer:** what you learned about the code that would otherwise be read again.

When it has a new mechanism or changes a design, run `crimson-critic` before asking: "Review the preview in `<folder>/task.md`." Show the user the preview and the critic's points, with your own view of each. On approval, add `Approved.` to `task.md`.

## Issue and branch

After approval, write the issue from the interview, in CONTRIBUTING.md's shape with its labels, show it and create it only on the user's yes. For an existing issue, show an update only if the interview changed its scope or "Done when". Then branch from `main` as CONTRIBUTING.md says.

## Implement and review

1. `crimson-implementer`: "Implement `<folder>/task.md`."
2. `crimson-reviewer`: "Review against `<folder>/task.md`; write `<folder>/review.md`."
3. On FAIL, run `git add -A`, so the next review sees only the fixes. Ask the user about findings routed `ask` and record the answer. Then a new implementer: "Fix the blocking findings in `<folder>/review.md`; the task is `<folder>/task.md`." Use `model: opus` for a fix round. Review again with `effort: low`.
4. After three failed reviews, stop and ask.

Use `model: opus` for the first implementation too when the change spans engine and editor or is risky. Don't stop a running agent or discard work unless the user asks.

## Finish

1. `git reset -q`, then commit in the preview's chunks per CONTRIBUTING.md; the last ends `Fixes #<n>`.
2. Draft the pull request from the template, show it and ask once: "Push and open this PR?" Push only on yes. Never merge.
3. Set `Step: done`.

## review

For work already written. Keep the tree as it is. Write `task.md` from the issue or the user's words (ask what the change should do if unknown), then run the reviewer. On a branch with commits, it reviews `main..HEAD` and the uncommitted changes. Go on to Finish only if asked.

## resume

Take the folder of the number given, else of the current branch (`Branch:` in `task.md`); if neither fits, list the unfinished ones and ask. Read its `task.md` and continue from its `Step:` line (`interview`, `preview`, `issue`, `implement`, `review`, `finish`). Update that line before each step.
