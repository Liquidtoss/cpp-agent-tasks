KV-131 is implemented: sequences now share blocks, following your seven requirements. The code builds, and both the existing test and the new ones pass, normally and with AddressSanitizer and UndefinedBehaviorSanitizer.

**The three field reports**
1. **Long system prompts:** full blocks now go into a prefix cache, and `start()` reuses the matching run.
2. **Forking:** `fork()` shares every block and writes and copies nothing. A copy happens only if a later `append()` needs one.
3. **Missing free blocks:** the cause was that a failed `start()` or `append()` kept the blocks it had already taken. Both now check that there is room before changing anything.

**Changes**
- `include/kv/kv_cache.hpp` and `src/kv_cache.cpp` hold the implementation, including the four new methods. I didn't touch the files owned by other teams.
- To stay safe against hash collisions, the host keeps each cached prefix's tokens and compares them; the hash is only used for lookup.
- `tests/test_kv_sharing.cpp` is new. It has targeted cases and a randomized test against a simulated device that finishes copies late and out of order. I also broke the code on purpose in eight ways; the tests catch all eight.

**Decisions the ticket doesn't settle**
- **Duplicate blocks that are kept:** such a block stays out of the cache until it is freed and reused, even if it is truncated and rewritten with different tokens. It can still switch to an identical cached block when it fills again.
- **Bad arguments:** `on_copy_finished()` with an unknown copy, and `is_cached()` with a block that doesn't exist, throw `std::out_of_range`.
- **Host memory:** an evicted block's tokens stay on the host while cached blocks after it still depend on them. This is what lets those later blocks be reused.

**Check these against other teams' code**
- **Hasher lifetime:** the cache now keeps a reference to the `PrefixHasher`. A caller that passes a temporary would still compile but then use a destroyed object.
- **Copying:** `KvCache` can no longer be copy-constructed.
- **`free_blocks()`:** released blocks that are cached now count as idle, not free, as the ticket asks. Code that uses `free_blocks()` to decide whether to admit a request will underestimate the room.