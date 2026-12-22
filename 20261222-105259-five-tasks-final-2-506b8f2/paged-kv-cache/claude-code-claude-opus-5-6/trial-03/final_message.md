KV-131 is implemented: sequences now share KV blocks, and all three field reports are fixed. The code builds without warnings, and both `test_kv_basic` and the new `test_kv_sharing` pass. They also pass with AddressSanitizer and UBSan on.

## Changes
- **`KvCache`:**
  - **Forks and appends:** forks share blocks, and appends copy only when they must. An unfinished copy only blocks writes to the tokens it covers.
  - **Matching:** cached blocks are matched on their actual tokens and everything before them, never on the hash alone. A block also stays findable if the block before it is evicted and later recomputed.
  - **Failed requests:** `start()` and `append()` check that there are enough blocks before changing anything, so failed requests no longer lose blocks.
- **`tests/test_kv_sharing.cpp`:** has a targeted test for most rules, plus random calls checked against a separate model of the ticket. By default it runs 200 random seeds in about 2 seconds; I also ran 2,000 with sanitizers on. To try more, pass a range, such as `test_kv_sharing 0 2000`.
- **Test strength:** I broke the code in seven ways to see if the tests noticed. Six made them fail, and the seventh made them hang.
- **`README.md`:** has a short paragraph on sharing.

## Check before merging
The cache now uses the `PrefixHasher` after construction; before, it ignored it. **The hasher must outlive the cache**, so any code that passes a temporary, such as `KvCache(n, b, store, FnvHasher{})`, still compiles but is now a bug. I noted this in the header, but callers outside this repo need checking.

## Decisions the ticket doesn't settle
- `on_copy_finished()` throws `std::out_of_range` for an unknown or already finished copy, and `is_cached()` does the same for a block that doesn't exist.
- An idle block's age counts from when it became idle. A copy that finishes later doesn't reset it.
- `start()` reuses whole blocks only. If a prompt is fully cached and ends on a block boundary, its last block is written again and then swapped for the cached one, so it briefly needs one available block.
- A failed `start()` doesn't use up a sequence ID.
- The most recently freed block is taken first, as before. `release()` now frees blocks last to first, so new sequences may get different block IDs than they used to.
- The cache keeps the tokens of cached prefixes in host memory, including those of an evicted block while a later cached block or a sequence still depends on it.

Nothing is committed, and I didn't touch the files owned by other teams.