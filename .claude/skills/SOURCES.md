# Where these skills come from

`flow` and `verify-harness` were written for this repository. The rest are copies of two MIT-licensed projects (licenses in `licenses/`).

| Source | Commit | Skills |
|---|---|---|
| [mattpocock/skills](https://github.com/mattpocock/skills) | `6634aff3416b6cd9cc6ac825ab68349096ff35eb` | `grill-with-docs`, `grilling`, `domain-modeling`, `to-spec`, `to-tickets`, `wayfinder`, `prototype`, `research`, `codebase-design`, `improve-codebase-architecture`, `diagnosing-bugs`, `retro`, `handoff`, `writing-for-agents` |
| [ahmedbenaw/pstack](https://github.com/ahmedbenaw/pstack) | `d478a0dd244b72c5bbac8c98b132c373a3502375` | `tdd`, `interrogate`, `blast-radius`, `principle-prove-it-works`, `principle-test-behavior-not-implementation`, `principle-fix-root-causes` |

## Changes to the copies

- `interrogate`: two Claude reviewers (Opus and Sonnet) instead of four models from three vendors, two of which Claude Code can't run.
- `blast-radius`, `principle-prove-it-works`: removed references to pstack skills that aren't installed.
- The three `principle-*` skills: added `disable-model-invocation: true`, so their descriptions stay out of every session. `flow` reads them by path.
- `to-spec`, `to-tickets`, `wayfinder`: point to `docs/agents/issue-tracker.md` instead of the setup command.

## Left out on purpose

- Matt's `tdd`, and pstack's `teach`: both packs have a skill with each name. Testing belongs to pstack here, so its `tdd` is the one installed.
- Matt's `code-review`: it has the same name as Claude Code's built-in command, and pstack's `interrogate` does the review.
- Matt's `implement` and `implement-spec`, and pstack's `poteto-mode`: each drives its own full cycle, which would compete with `flow`. `poteto-mode` also hands code to subagents and explores designs in parallel by default, which uses more tokens.

## Updating

Copy the skill folder from the newer commit, make the changes above again, and update the commit here. Read the diff first: a skill is instructions that agents will follow.

Don't also install either project as a plugin for this repository, or its skills will appear twice.
