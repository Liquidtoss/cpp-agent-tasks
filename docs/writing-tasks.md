# Writing a task

## 1. Pick something agents get wrong for real reasons

Aim for take-home size: an hour or more for a strong engineer, with several sources of difficulty in one task. Good sources in C++:

- Concurrency that must hold up under ThreadSanitizer, including rare interleavings
- Memory lifetime that must hold up under AddressSanitizer and UndefinedBehaviorSanitizer
- Codebase conventions stated in the repository, not in the prompt (for example, "never raise faults while holding a lock")
- Code owned by other teams that must keep working unchanged
- Exact boundaries and edge cases written into the spec
- Performance targets measured by the grader

When an agent passes a first version easily, make it harder. Agents are usually stronger than a first draft assumes.

## 2. Build the starter workspace

A small, realistic repository: a README, a CONTRIBUTING.md with the conventions, a build (CMake), and at least one public test the agent can run. List files the agent must not change in `task.toml` under `protected`, and say so in CONTRIBUTING.md or the prompt.

## 3. Write the prompt

Write it like a ticket. State every behavior the grader checks, including exact names, fault codes, signatures and boundaries. Ask the agent to list any decisions the ticket doesn't settle. Leave real ambiguities in place on purpose, and accept every reasonable reading of them in the grader.

## 4. Write the hidden grader

`hidden/grade.sh <workspace> <hidden dir> <scratch dir>` prints one `CHECK <name> PASS|FAIL <reason>` line per check. Every check must be declared in `task.toml` under `[checks]`; the harness fails any check that isn't reported and invalidates checks that aren't declared.

- Build the agent's sources with the hidden tests under sanitizers.
- Run each check in its own process with a timeout, so one deadlock fails one check.
- Control time with a fake clock. When a check depends on thread timing, repeat the scenario enough times that a buggy solution fails every run.
- Failure messages should say what was expected and what happened.

## 5. Reference solution and mutants

`reference/` holds the files that make a correct solution. Each `mutants/<name>/` holds the files that turn the reference into one realistic mistake, such as granting in the wrong order, a missing lock, raising under a lock, using the wall clock, or an off-by-one at a boundary. Writing the reference often turns up the best mutants: keep every bug you hit along the way.

## 6. Validate

```sh
python -m harness validate <task> --runs 3
```

The reference must pass every check on every run; the starter and every mutant must fail. Then run agents and write `FAILURES.md`.
