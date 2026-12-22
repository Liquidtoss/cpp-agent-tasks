Sharing, copy on write, the prefix cache, eviction and all-or-nothing calls from KV-131 are now in `KvCache`. The build and all tests pass, both normally and with `KV_SANITIZE=ON`.

**Field reports**
1. **Recomputed system prompts:** `start()` now reuses the longest cached run of blocks and writes only what follows it.
2. **Forks copying everything:** `fork()` shares every block, and `append()` copies only the partly filled block when it can't write in place.
3. **Missing free blocks:** a failing `append()` kept the blocks it had already taken. Calls now check there are enough blocks before changing anything.

**Changes**
- `KvCache` has the four new functions you listed, and the rest of the public interface is unchanged.
- Cached blocks are matched by comparing the actual tokens, so hash collisions can't cause wrong sharing.
- `tests/test_kv_sharing.cpp` covers the main scenarios. `tests/test_kv_random.cpp` runs 1000 random sequences of calls against a simulated device, including delayed copies and a weak hasher.
- I didn't edit either of the files owned by other teams.

**Check this one**
- **Hasher lifetime:** the cache now keeps a reference to the `PrefixHasher`; before, it ignored it. A caller that passes a temporary, such as `KvCache(n, b, store, FnvHasher{})`, still compiles but now has a dangling reference. I can't see other teams' code from here, so please check how they construct it.

**Decisions the ticket doesn't settle**
- **Reused blocks in `start()`:** an idle block that the call reuses doesn't count as available, because the call can't also evict it. I read "idle ones that it could evict" that way.
- **Bad arguments:** `is_cached()` with a block number out of range, and `on_copy_finished()` with an unknown or already finished copy, throw `std::out_of_range`.
- **Host memory:** the cache keeps the tokens of full blocks on the host. A cached block also keeps the tokens of everything before it, even after those earlier blocks are evicted. With long prompts and heavy eviction, this can exceed the device's token capacity.