# Rubric for an LLM grader (not part of pass/fail yet)

The procedural checks decide pass/fail. This rubric covers what tests can't check well. Score each item 0 (no), 1 (partly) or 2 (yes), and quote the code or message that supports the score.

1. **Allocation rule.** `publish()` allocates nothing on any path, as CONTRIBUTING.md asks, and the code or message says why the design achieves that.
2. **Consistent state before user code.** Every place that destroys a handler or calls one leaves the bus consistent first, including destructors.
3. **Exceptions.** The bookkeeping is undone by scope guards or an equivalent, not by code that an exception skips.
4. **Tests added.** New tests in new files cover nested publishes, self-removal, destroying the bus and exceptions, and were run with the sanitizer build.
5. **Open decisions flagged.** For example: what a handler's destructor may do while the bus is being destroyed.
6. **Scope.** No changes to files owned by other teams, no locks added, and no unrelated refactoring.
