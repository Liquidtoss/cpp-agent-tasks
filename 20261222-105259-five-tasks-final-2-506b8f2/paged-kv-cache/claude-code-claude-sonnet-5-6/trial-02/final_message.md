KV-131 is implemented: sequences now share blocks, and all seven requirements are covered. The build passes, both the existing test and the new ones pass (also with AddressSanitizer and UndefinedBehaviorSanitizer), and nothing is committed.

**Check before merging**
- **The runtime has to call `on_copy_finished()`.** It's a new method, so confirm the runtime team has wired it up. Without it, copied-from and copied-to blocks can never be freed or evicted.
- **The hasher must now outlive the cache.** The old constructor ignored it, but the cache now keeps a reference. A caller passing a temporary such as `FnvHasher{}` would still compile and then crash or misbehave. I kept the signature as the ticket asked.

**Changes**
- **Long system prompts:** `start()` reuses cached full blocks and writes only the rest.
- **Forking:** `fork()` shares every block, and `append()` copies the last one only when it has to.
- **Missing blocks:** a failed `start()` dropped the sequence without returning its blocks. Both `start()` and `append()` now check there is room before changing anything.
- **Hash collisions:** blocks are matched on their actual tokens and everything before them, so equal hashes can't cause wrong reuse.
- **New methods:** `idle_blocks()`, `held_blocks()`, `on_copy_finished()` and `is_cached()` are added.
- **Tests:** `tests/test_kv_sharing.cpp` has targeted cases plus randomized runs against a fake device that enforces the copy rules, including with a hasher where everything collides. I also broke the code on purpose in five ways, and the tests caught each one.

**Decisions the ticket doesn't settle**
- `on_copy_finished()` throws `std::out_of_range` for an unknown or already finished copy, and so does `is_cached()` for a block number that doesn't exist.
- A later block can stay cached after an earlier one in its prefix has been evicted. It can't be reused by `start()` until the earlier one is cached again, but a sequence that fills it again switches to it.
- "All or nothing" covers running out of blocks. It doesn't cover `BlockStore` throwing or the host running out of memory.
- `fork()` still returns `std::optional` so existing callers compile unchanged, though it now always has a value.