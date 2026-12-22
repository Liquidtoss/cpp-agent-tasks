KV-131 is implemented: forked and same-prefix sequences now share blocks, with copy on write, a prefix cache and eviction. The code builds, and the existing test and my new ones pass, both normally and with AddressSanitizer/UBSan. Nothing is committed.

**Changes** (`kv_cache.hpp`, `kv_cache.cpp`)
- **Field reports 1 and 2:** `start()` reuses cached blocks, and `fork()` shares every block without writing or copying.
- **Field report 3:** the cause was that a failed `start()` dropped its half-built sequence without returning the blocks it had taken. `start()` and `append()` now check that enough blocks are available before changing anything.
- **Prefix identity:** a small tree on the host records each full block's tokens and what came before them. It compares actual tokens, so hash collisions can't cause wrong sharing, and a later block still matches after an earlier one has been evicted and recomputed.
- **New methods:** `idle_blocks()`, `held_blocks()`, `on_copy_finished()` and `is_cached()` are added. Existing signatures are unchanged, and I didn't touch the files other teams own.

**Tests**
- `test_kv_sharing.cpp` covers specific rules one scenario at a time.
- `test_kv_random.cpp` runs random calls against a simulated device. It checks sequence contents, the copy write restrictions and block counts. It checks exactly when `append()` should fail, but for `start()` only that successful calls had enough blocks. It doesn't check eviction order or how much of a prompt gets reused.

**Check with calling teams**
- **Hasher lifetime:** the old code ignored the `hasher` argument; the cache now keeps a reference to it. A caller passing a temporary, such as `FnvHasher{}`, would still compile but then use a destroyed object.
- **Copy reporting:** the runtime has to call `on_copy_finished()` for every copy. Until it does, the blocks involved can't be freed or evicted.

**Decisions the ticket doesn't settle**
- A block whose copy finishes while it is idle keeps its original place in the eviction order.
- `on_copy_finished()` with an unknown ID, and `is_cached()` with an invalid block, throw `std::out_of_range`.
- If `BlockStore` or a memory allocation throws partway through a call, there is no rollback. "All or nothing" covers only running out of blocks.
- The host keeps the tokens of an evicted block while a later block or a sequence still depends on them. This costs some host memory, which I haven't measured.
- `fork()` still returns `std::optional` to keep the interface unchanged, though it now always has a value.