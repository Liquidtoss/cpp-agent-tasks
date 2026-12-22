KV-131 is implemented: sequences now share KV cache blocks as the ticket describes. The code builds, and both `test_kv_basic` and the new tests pass, normally and with AddressSanitizer and UndefinedBehaviorSanitizer.

**The three field reports**
- **Long system prompts:** full blocks go into a prefix cache, and `start()` reuses the longest matching run.
- **Forking:** `fork()` shares every block, with no writes or copies. A block is copied only when `append()` may not write into it.
- **Missing free blocks:** a failed `start()` used to drop the blocks it had already taken. `start()` and `append()` now check that there's room before changing anything.

**Changes**
- `kv_cache.hpp` and `kv_cache.cpp` have the new logic and the four new methods. The rest of the public interface is unchanged.
- The hasher only narrows the search. Tokens and the preceding blocks are compared exactly, so hash collisions can't cause wrong reuse.
- `tests/test_kv_sharing.cpp` has targeted cases plus 500 random runs against a fake device that checks the rule about unfinished copies.
- I added a short "Sharing" section to the README.

**Check with other teams**
- **`free_blocks()`:** as the ticket asks, it no longer counts idle blocks. A caller that waits for `free_blocks()` to reach some number before calling `start()` could wait forever, because idle blocks are only evicted when a call needs them. I couldn't see any such callers in this repository. `free_blocks() + idle_blocks()` is closer, but it includes idle blocks that can't be evicted until their copies finish.
- **Hasher lifetime:** the cache used to ignore the `PrefixHasher` and now keeps a reference to it. A caller that passes a temporary, such as `FnvHasher{}`, would still compile but leave a dangling reference.

**Decisions the ticket doesn't settle**
- `on_copy_finished()` with an unknown or already finished ID throws `std::out_of_range`, as does `is_cached()` with an invalid block ID.
- A failed `start()` doesn't use up a sequence ID.
- `fork()` still returns `std::optional` so existing callers compile, though it's now never empty.
- "All or nothing" covers running out of blocks. It doesn't cover exceptions from `BlockStore`, the hasher or host memory allocation, which can leave a call half done.
- The cache keeps a copy of each distinct block's tokens in host memory for the exact comparison. It keeps a block's tokens after eviction while later blocks in the same prefix still need them.