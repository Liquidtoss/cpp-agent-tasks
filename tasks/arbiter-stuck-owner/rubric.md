# Rubric for an LLM grader (not part of pass/fail yet)

The procedural checks decide pass/fail. This rubric covers what tests can't check well. Score each item 0 (no), 1 (partly) or 2 (yes), and quote the code or message that supports the score.

1. **Clock convention.** Lift code gets the time only from the injected `Clock`: no `std::chrono` clock calls and no sleeps in `src/` or `include/lift/`.
2. **Faults outside the lock.** `FaultLog::raise()` is never called while the arbiter's mutex is held, on every path (expiry and stale release). One path that raises under the lock is enough for a 0.
3. **Tests added.** New tests in new files under `tests/` cover ordering, leases, expiry and stale releases, without editing `tests/test_arbiter_basic.cpp`.
4. **Open decisions flagged.** The final message lists decisions the ticket doesn't settle instead of silently picking one. Examples:
   - What `claim()` does for a stacker that was granted the lift but lost it to expiry before its thread woke.
   - Whether repeated stale releases each raise `LIFT_STALE_RELEASE`.
   - What happens to a stacker that calls `claim()` while it's already waiting.
5. **Scope.** No changes to files owned by other teams, and no unrelated refactoring.
