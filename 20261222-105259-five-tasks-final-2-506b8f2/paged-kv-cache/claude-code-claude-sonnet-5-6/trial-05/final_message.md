KV-131 is done: sequences now share KV cache blocks. The code builds, and the existing test and the new ones pass, both normally and with AddressSanitizer and UndefinedBehaviorSanitizer.

**The three field reports**
- **Long system prompts:** full blocks now go into a prefix cache, and `start()` reuses them.
- **Forking:** `fork()` shares every block, with no writes or copies. `append()` copies a partly filled last block only when it can't write to it in place.
- **Missing blocks:** `start()` and `append()` now check that there is room before changing anything, so a request that doesn't fit no longer leaves blocks allocated.

**Other changes**
- I added `idle_blocks()`, `held_blocks()`, `on_copy_finished()` and `is_cached()`. The rest of the public interface is unchanged.
- The cache compares actual tokens and the whole preceding prefix, so hash collisions can't cause wrong reuse.
- The new tests are in `tests/test_kv_sharing.cpp`. They include a randomized test that checks device contents, block accounting, when calls should succeed and how much gets reused, with both a normal and an always-colliding hasher.
- I added a short paragraph on sharing to `README.md`. I didn't edit the files owned by other teams.

**Check this before merging**
- **Hasher lifetime:** the old code ignored the `PrefixHasher` you pass to the constructor. The cache now keeps a reference to it, so the hasher must outlive the cache. Code that passes a temporary would still compile but would then use a destroyed object. The shared test is fine, but please check other teams' callers. I noted the requirement in the header.

**Decisions the ticket doesn't settle**
- **Reused idle blocks:** a block that `start()` is about to reuse doesn't count as available to evict in that same call.
- **Unknown copy IDs:** `on_copy_finished()` throws `std::out_of_range` for an ID it doesn't know, including one reported twice.
- **Idle age with a pending copy:** a block's idle time starts when its last sequence lets go, not when the copy finishes.
- **Which free block is taken:** the most recently freed one, apart from the initial order starting at block 0.