KV-131 is done: sequences now share blocks through `fork()` and a prefix cache, with copy on write, idle/held tracking and eviction. The code builds without warnings, and all tests pass, both normally and under AddressSanitizer and UndefinedBehaviorSanitizer. Nothing is committed, and I didn't touch any files owned by other teams.

## The three field reports
1. **Recomputed system prompts:** `start()` reuses the longest run of cached blocks that matches the prompt and always leaves at least one token to compute.
2. **Copying on fork:** `fork()` only adds users to the existing blocks. `append()` copies just the tokens it needs, and only when it can't write in place.
3. **Lost free blocks:** `start()` and `append()` check that there are enough blocks before changing anything. Previously a failed `start()` leaked the blocks it had already taken.

## How it works
- **Matching:** hashes only narrow the search. A match also compares the tokens and everything before them on the host, so hash collisions can't mix up prompts. It also means a cached block can be found again after the block before it was evicted and recomputed.
- **Unfinished copies:** each block tracks the copies still reading or writing it. This decides whether writing in place is allowed, whether the block can be evicted, and whether it is held.

## Tests
`tests/test_kv_sharing.cpp` has a scenario for each main rule. It also runs random calls against a simulated device and checks block contents, write rules, eviction order, counts, and when calls succeed. It does this with the normal hasher and with one where every hash collides. Besides the 100 seeds in the test suite, I ran another 1,600 once.

I also added a short paragraph on sharing to `README.md`.

## Decisions the ticket doesn't settle
- `on_copy_finished()` with an unknown or already finished copy, and `is_cached()` with an invalid block, throw `std::out_of_range`.
- When a copy finishes on an idle block, its idle time isn't reset.
- When several blocks are free, the most recently freed one is used first, as before.
- A failed `start()` no longer uses up a sequence number.
- The host keeps the full token list for each sequence, so forking still copies that list in host memory, but nothing on the device.

## Check before you deploy
- **The runtime must call `on_copy_finished()` for every copy.** Otherwise the blocks involved can never be freed or evicted.
- **The hasher must now outlive the cache.** The old code ignored it, so any caller passing a temporary hasher still compiles but would now break. I noted this in the header.