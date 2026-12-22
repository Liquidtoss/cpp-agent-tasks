KV-131 is implemented: sequences now share blocks, with copy on write, the prefix cache, eviction and all-or-nothing calls. The code builds, and the existing test and two new ones pass, both normally and with AddressSanitizer and UndefinedBehaviorSanitizer. I didn't edit any files owned by other teams.

**The three field reports**
1. **System prompts:** `start()` reuses the longest cached run of blocks and writes only what comes after it.
2. **Forking:** `fork()` shares all blocks and writes and copies nothing.
3. **Missing blocks:** `append()` took blocks one at a time and returned `false` partway through without giving them back. It now checks that the whole call fits before changing anything.

**Changes**
- `KvCache` has the four new functions. Cached prefixes are compared token by token, so hash collisions can't cause wrong reuse.
- `tests/test_kv_sharing.cpp` covers specific cases.
- `tests/test_kv_random.cpp` runs random calls against a simulated device that finishes copies late and out of order. It checks the copy rules, sequence contents, block counts, which calls succeed and how much `start()` reuses.
- `README.md` has a short new section on sharing.

**Check before merging**
- **Hasher lifetime:** the constructor used to ignore the `PrefixHasher`, and now keeps a reference to it. Code that passes a temporary hasher still compiles but would then be broken, so check the other teams' callers, which aren't in this repository.
- **Runtime team:** they need to call `on_copy_finished()` for every copy. Otherwise, blocks involved in copies are never evicted or freed.

**Decisions the ticket doesn't settle**
- `on_copy_finished()` with an unknown or already finished copy throws `std::out_of_range`.
- `fork()` still returns `std::optional`, to keep the interface, but it's never empty.
- A failed `start()` doesn't use up a sequence ID.
- I assumed `BlockStore` and `PrefixHasher` don't throw. An exception partway through a call would leave the cache inconsistent.

**How I read two edge cases**
- Idle blocks that `start()` is about to reuse don't count as available to it, since it can't evict them.
- Because blocks are taken only when needed, a call can evict a cached block that it would have matched a little later. It then writes and caches its own copy.