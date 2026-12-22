KV-131 is implemented: all seven requirements and the four new `KvCache` methods. The code builds, and the existing test and the new ones pass, both normally and with AddressSanitizer and UndefinedBehaviorSanitizer.

**Field reports**
1. **Recomputed system prompts:** `start()` now reuses the longest matching run of cached blocks.
2. **Forks copying everything:** `fork()` now shares all blocks, and copying happens only on the first write that needs it.
3. **Missing blocks:** the cause was that a failed `start()` dropped the sequence without returning the blocks it had taken. `start()` and `append()` now check that there's room before changing anything.

**Changes**
- **Code:** the work is in `src/kv_cache.cpp` and the private part of `kv_cache.hpp`. The existing public signatures are unchanged.
- **Block identity:** the hasher is only used for lookup. A match is confirmed by comparing the tokens and everything before them, so hash collisions can't share the wrong block.
- **Tests:** `tests/test_kv_sharing.cpp` has targeted cases and a randomized test, also run with a hasher that always collides. The randomized test checks device contents, copy safety, block counts and when calls succeed. It doesn't check eviction order or which prefix gets reused; only the targeted cases cover those.
- **Docs:** I added a short paragraph on sharing to `README.md`.

I didn't edit either file owned by another team.

**Check with the other teams**
- **Hasher lifetime:** the old constructor ignored the hasher, but the cache now keeps a reference to it. A caller that passes a temporary, such as `KvCache(n, b, store, FnvHasher{})`, still compiles but would now use a destroyed object. I couldn't check this, since no such caller is in this repository.
- **Copy callbacks:** the runtime has to call `on_copy_finished()` for every copy. Until it does, the blocks involved can't be freed or evicted.

**Decisions the ticket doesn't settle**
- `on_copy_finished()` throws `std::out_of_range` for an unknown or already finished copy.
- `is_cached()` throws the same for a block ID out of range.
- A failed `start()` doesn't use up a sequence ID.
- To identify cached blocks after an earlier block in their prefix is evicted, the cache keeps that block's tokens in host memory. They're dropped once nothing depends on them. In the worst case this grows with the number of blocks times the longest sequence length in blocks.