---
name: verify-harness
description: Check a change to this repository by running the harness and graders. Use before calling a change to harness/, scripts/, tasks/ or tests/ done.
---

# Verify the harness

Run these from the repository root. None of them starts an agent or costs API credit.

## Doctor

```sh
python -m harness list
g++ --version | head -1; clang++ --version | head -1
sysctl vm.mmap_rnd_bits
```

The task list must load, and both compilers must be present. If `vm.mmap_rnd_bits` is above 28, ThreadSanitizer can fail to start; run `sudo sysctl vm.mmap_rnd_bits=28`.

## Pick the check

| Changed | Run | Pass looks like |
|---|---|---|
| `harness/`, `scripts/`, `tests/` | `python -m unittest discover -s tests -t .` | `OK` |
| `harness/grade.py`, `validate.py`, `backends.py` or `run.py` | the unit tests, then validate one task | `VALID` |
| `tasks/<id>/` | validate that task | `VALID` |
| Docs or skills only | nothing here; read the diff | |

Validate one task:

```sh
python -m harness validate <id> --runs 1 --backend local > /tmp/validate.log 2>&1; tail -15 /tmp/validate.log
```

One run of `arbiter-stuck-owner` took 6.5 minutes in a cloud container, so give the command time or run it in the background.

## Evidence

- Quote the final `VALID` or `OK` line and the command that printed it.
- `VALID` means the reference passed, and the starter and every mutant failed. A mutant that passes is a grader bug, so fix the grader and leave the mutant as it is.
- A task is done only at `--runs 3`. CI runs that on every push, so cite the CI job instead of repeating it locally.
- The local backend skips the task image. The `validate-docker` CI job covers it.
