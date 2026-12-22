# Where these skills come from

`autopilot`, `flow` and `verify-harness` were written for this repository. The rest are copies of two MIT-licensed projects (licenses in `licenses/`).

| Source | Commit | Skills |
|---|---|---|
| [mattpocock/skills](https://github.com/mattpocock/skills) | `6634aff3416b6cd9cc6ac825ab68349096ff35eb` | `grill-with-docs`, `grilling`, `domain-modeling`, `to-spec`, `to-tickets`, `wayfinder`, `prototype`, `research`, `codebase-design`, `improve-codebase-architecture`, `diagnosing-bugs`, `retro`, `handoff`, `writing-for-agents` |
| [ahmedbenaw/pstack](https://github.com/ahmedbenaw/pstack) | `d478a0dd244b72c5bbac8c98b132c373a3502375` | `poteto-mode`, `how`, `why`, `architect`, `arena`, `swarm`, `figure-it-out`, `show-me-your-work`, `no-comments`, `technical-writing`, `unslop`, `tdd`, `interrogate`, `blast-radius`, all `principle-*`, and the agents in `.claude/agents/` |

## Changes to the copies

- `interrogate`: two Claude reviewers (Opus and Sonnet) instead of four models from three vendors, two of which Claude Code can't run.
- `poteto-mode` and the skills it uses: Claude models (`opus`, `sonnet`) replace the default model names, and `general-purpose` replaces `generalPurpose`. `poteto-mode` and `poteto-agent` point to the rules in `autopilot`.
- `poteto-mode`: left out the `orchestrate` and `visual-parity` playbooks and the `watch-pr` and `orch` scripts. The scripts need Bun, and `watch-pr` needs GitHub calls that cloud sessions refuse.
- `blast-radius`, `principle-prove-it-works`: removed references to pstack skills that aren't installed.
- `poteto-mode`, the skills it uses, and `principle-*`: added `disable-model-invocation: true`, so their descriptions stay out of every session. `autopilot` and `flow` read them by path.
- `to-spec`, `to-tickets`, `wayfinder`: point to `docs/agents/issue-tracker.md` instead of the setup command.

## Left out on purpose

- Matt's `tdd`, and pstack's `teach`: both packs have a skill with each name. Testing belongs to pstack here, so its `tdd` is the one installed.
- Matt's `code-review`: it has the same name as Claude Code's built-in command, and pstack's `interrogate` does the review.
- Matt's `implement` and `implement-spec`: each drives its own build, which would compete with `autopilot`.
- pstack's setup, writing-style, TypeScript, session-history and bot skills: not needed for this repository.

## Updating

Copy the skill folder from the newer commit, make the changes above again, and update the commit here. Read the diff first: a skill is instructions that agents will follow.

Don't also install either project as a plugin for this repository, or its skills will appear twice.
