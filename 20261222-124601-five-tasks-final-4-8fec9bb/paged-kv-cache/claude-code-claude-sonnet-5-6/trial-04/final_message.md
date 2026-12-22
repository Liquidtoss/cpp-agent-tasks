KV-131 is implemented. The code builds without warnings, and all tests pass, both normally and with AddressSanitizer and UndefinedBehaviorSanitizer. I haven't committed anything.

**Changes**
- **Sharing:** `fork()` now shares blocks, with copy on write in `append()`.
- **Prefix cache:** full blocks are cached, `start()` reuses the longest cached run, and idle blocks are evicted longest-idle first.
- **All or nothing:** `start()` and `append()` check that enough blocks are available before changing anything, which fixes the blocks lost after requests that didn't fit.
- **New methods:** I added `idle_blocks()`, `held_blocks()`, `on_copy_finished()` and `is_cached()`. The rest of the public interface is unchanged.
- **Block identity:** the cache keeps a host-side tree of token prefixes and compares actual tokens, so hash collisions can't cause wrong reuse. A cached block stays findable after an earlier one is evicted and later refilled.
- **Tests:**
  - `tests/test_kv_sharing.cpp` covers specific scenarios.
  - `tests/test_kv_random.cpp` runs 1,000 random sequences of operations against a simulated device. It checks the copy rules, sequence contents, block counts, reuse length and when calls should fail.

I didn't edit `block_store.hpp` or `test_kv_basic.cpp`.

**Decisions the ticket doesn't settle**
1. **Hasher lifetime:** the cache now keeps a reference to the `PrefixHasher`. The old code ignored it, so a caller that passes a temporary, such as `FnvHasher{}`, would still compile but leave a dangling reference. No caller in this repository does that, but please check with the other teams. If any does, the hasher needs a different ownership arrangement.
2. **Idle age with a copy pending:** a block's idle time starts when its last sequence lets go, not when its copy finishes. Once the copy is done, it keeps its original place in the eviction order.
3. **Unknown copy IDs:** `on_copy_finished()` ignores them. You promise exactly one call per copy, so this shouldn't happen.
4. **Host memory:** the cache stores the tokens of cached and in-use prefixes on the host, including evicted blocks that still have cached blocks after them. In a contrived worst case this grows with the square of the block count. I didn't measure memory use.