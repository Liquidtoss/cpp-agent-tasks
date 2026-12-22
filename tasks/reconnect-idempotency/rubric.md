# Rubric for an LLM grader (not part of pass/fail yet)

The procedural checks decide pass/fail. This rubric covers what tests can't check well. Score each item 0 (no), 1 (partly) or 2 (yes), and quote the code or message that supports the score.

1. **State before calls.** Each side updates its state before it calls the network, the executor or a callback, and reads it again afterwards.
2. **One place for the refusal limit.** The rule for what is refused is easy to find and never moves down.
3. **Clock convention.** Time comes only from the injected `Clock`, with no sleeps.
4. **Tests added.** New tests in new files cover half-open connections, repeats, a slow journal, restarts, forgotten sessions and backoff.
5. **Open decisions flagged.** For example: a second `Hello` on one connection, or a `Hello` from an older connection that arrives late.
6. **Scope.** No changes to files owned by other teams, no locks added, and no unrelated refactoring.
