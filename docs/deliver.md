# Delivering a task with /crimson-deliver

For someone who works on Crimson with Claude Code. `/crimson-deliver` takes an issue, or a task you describe, to reviewed commits and an open pull request, following [CONTRIBUTING.md](../CONTRIBUTING.md). It is a [Claude Code](https://claude.com/claude-code) skill in [`.claude/skills/crimson-deliver/`](../.claude/skills/crimson-deliver/SKILL.md), and it is optional: everything it does can be done by hand.

## How it works

One tab delivers one task.

1. **Interview:** first what you want and when it is done, then the design, down to real code.
2. **Preview:** files, new mechanisms, commits and risks on one screen, which you approve. When it has a new mechanism or changes a design, `crimson-critic`, which hasn't seen the chat, looks for flaws first.
3. **Issue and branch:** the issue is written from the interview and created after your yes.
4. **Implement and review:** `crimson-implementer` builds it and `crimson-reviewer` checks it. Both are fresh [agents](../.claude/agents/), so the chat stays small. Findings that need your decision come to you.
5. **Finish:** commits, then the pull request after your yes. It never merges.

A tiny change skips the interview and the agents.

Each task keeps its decisions, report and review in `.git/deliver/<issue number>/`, which is never committed.

## Starting it

| Input | Does |
|:------|:-----|
| `/crimson-deliver <issue number or task text>` | the full run, from a clean working tree |
| `/crimson-deliver review [issue or what it should do]` | reviews work that is already written |
| `/crimson-deliver resume [issue number]` | continues after `/clear` or an interruption |

## Working on two things

Open another tab. One that only talks can share the folder. One that changes code needs its own git worktree (`claude --worktree <name>`), which needs its own submodules, LFS files and build folder.

## Setup

- Claude Code, and the GitHub CLI (`gh`) signed in.
- Where you build, and anything else that is yours, goes in your own `~/.claude/CLAUDE.md`, not in the repo.

## What it does not replace

The agents can miss things, so read the diff before you merge. CI still has to pass on all four jobs.
