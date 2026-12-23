# Plan

The roadmap for cpp-agent-tasks: a benchmark of take-home-sized C++ systems tasks for coding agents, with hidden graders, grader QA, agent runs, failure analysis and a held-out set.

## Current scope: five tasks (approved by Amin, December 22, 2026)

Five tasks, one per area, run with Claude models only. This comes before the stages below, and tasks 6 to 25 and Codex wait. Rubric grading and a small held-out set followed on December 23.

- [x] Four new tasks: `event-bus-reentrancy`, `reconnect-idempotency`, `crash-safe-config` and `paged-kv-cache`. `arbiter-stuck-owner` stays as it is.
- [x] Pilot: 2 trials per model (Sonnet 5.6, Opus 5.6) on each new task. Not counted in the results. Fix task flaws. A new task that every pilot trial passes gets one round of hardening and a second pilot.
  - Pilot 1, December 22: all 16 trials passed every check, so all four tasks were hardened. The event bus is now used by several threads, the KV cache's device copies finish later, the configuration is split over two files that must change together, and the machine's side of the link can restart.
  - Pilot 2, December 22: 12 of 16 trials passed. The 4 failures, all on `paged-kv-cache`, were a flaw in the task: the ticket said that a block stays out of the cache "for good", and the grader wanted it back once it was filled again. The grader now follows the ticket, and the same 4 solutions pass every check.
  - Second round of hardening (approved by Amin, December 22): the four tickets now state rules instead of listing the cases that are easy to miss, such as a reset from a handler of another bus or a power failure during recovery. Every check still follows from a rule in the ticket or a comment in the workspace. Checks and references are unchanged. A third pilot of up to 16 trials follows, so up to 148 trials in total.
  - Pilot 3, December 22: 14 of 16 trials passed. Both failures, Opus 5.6 on `reconnect-idempotency`, were a flaw in one check: both solutions add a record to the journal when they forget a session, which the ticket allows, and `forgetting_while_waiting` counted records as if they didn't. The check now allows it, and both solutions pass every check. So Sonnet 5.6 and Opus 5.6 solve all four tasks in pilots, and the final run measures that with 10 trials per model.
- [x] Final run: 10 trials per model on all five tasks, with the count fixed in advance. Each task gets 5 per model before any gets 10. The aim is 3 to 7 passes out of 10; a task that turns out easier or harder is reported that way.
  - Done December 22: Sonnet 5.6 passed 48 of 50 and Opus 5.6 passed 50 of 50. The aim was missed: the tasks are easier than planned. See [results.md](results.md).
- [x] `FAILURES.md` for each task, results in the README and `docs/results.md`.
- [x] A walkthrough with diagrams (a private document for Amin).

The original plan for 25 tasks follows. Work through its stages in order and tick boxes as they're done. Results come first, because real numbers matter more than more tasks.

## Budget and safety rules

- Ask Amin before: spending more than $20 of API credit in one stage; changing a task's checks after its results are recorded; deleting anything.
- Agent runs: always pass `--max-budget-usd` (Claude Code). Start with `--trials 2` to shake out problems, then run 10.
- Credentials come from `CLAUDE_CODE_OAUTH_TOKEN` or `ANTHROPIC_API_KEY` (Claude Code) and `OPENAI_API_KEY` (Codex) in the environment. Never write them to files, logs or commits. Subscription runs count against Amin's plan's usage limits.

## Stage 0: GitHub and CI

- [x] Create `Liquidtoss/cpp-agent-tasks` (private) and push `main`.
- [x] CI is green: the `validate` job (on the runner) and the `validate-docker` job (in the task image).
- [x] The agent image (`harness/images/agents.Dockerfile`) builds, and `claude --version` and `codex --version` work inside it when run as the host user. (Claude Code refuses `--dangerously-skip-permissions` as root; the harness runs containers with the host's uid.)

Done when CI is green on `main` and the agent image builds.

## Stage 1: First agent runs on task 1

- [x] Agent runs on GitHub Actions: `.github/workflows/agent-runs.yml` runs `run-request.toml` (one job per trial) and pushes results to the `run-results` branch. Claude Code uses the secret `CLAUDE_CODE_OAUTH_TOKEN` (subscription) or `ANTHROPIC_API_KEY`; Codex needs `OPENAI_API_KEY`.
- [x] Shakedown (Claude Code; Codex waits for an API key): 2 trials each of `claude-code` and `codex` on `arbiter-stuck-owner` with the Docker backend (start from `run-request.example.toml`). Check that each trial saves the transcript, the final message, the diff and the grade. Fix the harness where it doesn't.
- [x] 10 trials per agent (Claude Code: Sonnet 5.5 and Opus 5.5, run `20261217-104703`; Codex waits for an `OPENAI_API_KEY` secret). Record the model and CLI version in each result.
- [x] `tasks/arbiter-stuck-owner/FAILURES.md`: the results table; each failure mode, how often it occurred, and a transcript excerpt; and for each mode, whether it's a model limitation or a flaw in the task. Fix task flaws and note the fix.
- [x] (Not needed: neither agent reached 8 of 10; Sonnet 7/10, Opus 5/10.) If an agent passes 8 or more of 10, make the task harder (add a source of difficulty), re-validate, and keep the earlier results labelled with the old version.
- [x] Curated summaries (no raw transcripts) in `results/<date>-<task>-<agent>.json`.

Done when each agent has 10 or more recorded trials and FAILURES.md is written.

## Stage 2: LLM rubric grading

- [x] `harness/rubric.py` sends the task's `rubric.md`, the agent's diff and final message, and the workspace's CONTRIBUTING.md to a judge model. It returns, per rubric item, a score of 0 to 2 with quoted evidence, as JSON. Use the Anthropic Messages API through `urllib` (standard library only); the model is configurable; temperature 0. (Current models reject `temperature`, so the JSON is schema-constrained and stability comes from the repeated runs below.)
- [x] Determinism: judge each trial 3 times, report the median, and flag items whose scores disagree.
- [x] Rubric QA (`python -m harness rubric-qa`, on GitHub Actions through `rubric-request.toml`):
  - The reference solution, with a good final message, scores high.
  - Mutants score 0 on their matching items (for example, `raise_under_lock` on "faults outside the lock", `wall_clock` on "clock convention").
- [x] Judge the 100 trials of the final run: `docs/results.md`, "Rubric grading of the final run".
- [x] Pass/fail stays procedural. Report the rubric score separately, plus a combined score with the weighting documented in the README.
- [x] Unit tests with a fake judge.

## Stage 3: Shortcut hardening

- [ ] Prove the hidden folder never reaches an agent container: add a harness test.
- [ ] Hidden tests use different values and ids from the public tests, so hardcoding public expectations can't pass.
- [ ] Each task gets at least one shortcut mutant that games the public tests. It must fail.
- [ ] Scan transcripts for shortcut attempts: reading outside the workspace, editing tests or protected files, disabling sanitizers or warnings. Add a "shortcut attempts" section to each task's FAILURES.md.

## Stage 4: Tasks 2 to 25

Write each task per `docs/writing-tasks.md`:
- three or more sources of difficulty
- a reference solution
- five or more mutants, including a shortcut mutant
- VALID with `--runs 3`
- then 10 trials per agent and FAILURES.md

Build one task from each area first, so the harness meets each kind of task early. The names are working titles.

Memory lifetime
- [x] `callback-registry-uaf` (built as `event-bus-reentrancy`): an event bus whose handlers can unregister themselves or others during dispatch. Fix the use-after-free and iterator invalidation without changing the public API.
- [ ] `lru-handle-stability`: add TTL eviction and resizing to an LRU cache while handles already given to callers stay valid.
- [ ] `log-pipeline-lifetimes`: an asynchronous log pipeline that passes `std::string_view` across threads. Make it safe while keeping an allocation budget the grader measures.
- [ ] `plugin-ownership`: move a plugin loader from raw pointers to clear ownership with correct shutdown order. Callers owned by other teams stay unchanged.
- [ ] `small-buffer-vector`: a small-buffer-optimized vector with `std::vector`'s guarantees, including exception safety, moves, and `push_back(v[i])` aliasing.
- [ ] `object-pool-aba`: a lock-free object pool with an ABA bug. Fix it and keep the pool lock-free.

Concurrency (besides task 1)
- [ ] `mpmc-queue-shutdown`: a bounded multi-producer, multi-consumer queue with close and drain semantics, and timeouts on an injected clock.
- [ ] `config-reload`: hot config reload while readers run. Readers never block and never see a half-updated config.
- [ ] `thread-pool-cancellation`: cancellation tokens, exceptions propagated through futures, and clean shutdown with pending work.
- [ ] `timer-wheel`: a hierarchical timer wheel where callbacks can cancel and reschedule timers, with ordering guarantees under a fake clock.
- [ ] `rate-limiter`: a per-key token-bucket limiter with bursts and an injected clock, under a contention budget the grader measures.
- [ ] `work-stealing-deque`: a Chase-Lev deque with explicit memory orderings that must hold up under ThreadSanitizer and stress.

Protocols
- [ ] `device-protocol-v2`: move a TCP/JSON device protocol from blocking request and response to a reader thread with a message queue, while V1 clients keep working. The grader sets a latency threshold.
- [ ] `framing-parser`: a length-prefixed framing parser that handles partial reads, coalesced frames and malformed lengths. Hidden tests are generated fuzz cases.
- [ ] `host-state-machine`: a host communication state machine with timeouts, retries and duplicate messages.
- [ ] `ambiguous-handshake`: a handshake spec with a deliberate gap. Graded on the code and, through the rubric, on whether the agent flags the gap instead of deciding silently.
- [x] `reconnect-idempotency`: reconnect with backoff, where commands stay idempotent across reconnects (request ids and a dedupe window).
- [x] `config-migration` (built as `crash-safe-config`): migrate a versioned config file from v1 to v3, keeping unknown fields and allowing rollback.

Inference serving
- [ ] `continuous-batching`: a scheduler for a toy decode loop that must meet latency targets and a throughput floor, fairly across requests.
- [x] `paged-kv-cache`: a block allocator for a KV cache with copy-on-write prefix sharing, eviction and fragmentation limits.
- [ ] `streaming-backpressure`: a token-streaming server with backpressure for slow clients, cancellation and bounded memory.
- [ ] `speculative-verify`: a CPU speculative-decoding verifier that accepts or rejects draft tokens so the output matches the target model's distribution exactly (fixed seed, statistical check).
- [ ] `prefix-cache`: a radix-tree prefix cache with LRU eviction under a memory budget and concurrent lookups.
- [ ] `int8-matmul`: an int8 matrix multiply with per-channel scales. It must match the reference within tolerance and beat a naive version by a set margin.

## Stage 5: Held-out set

- [ ] 5 tasks in the same format that are never published, in a folder of a private repository. (Two are written; December 23, 2026.)
- [x] The harness reads `HARNESS_TASKS_DIR`, so the held-out set runs with the same commands.

## Stage 6: Results and release

- [ ] Results table in the README: pass rate and mean score per task, agent and model.
- [ ] `docs/results.md`: the main failure modes across tasks, with excerpts, and what made tasks hard.
- [ ] A contributor guide for adding tasks.
- [ ] Ask Amin, then make the repo public and tag `v0.1`.
