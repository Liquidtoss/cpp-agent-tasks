KV-131 is done: sequences now share KV cache blocks, and all three field reports are fixed. The code builds without warnings. The existing and new tests pass, both normally and with the address and undefined-behavior sanitizers. Nothing is committed.

## What changed
- **Long system prompts:** full blocks go into a prefix cache, and `start()` reuses the longest matching run. The cache compares actual tokens and the whole preceding prefix, so hash collisions can't mix up blocks. If an early block of a prefix is evicted, the later ones become usable again once it is rebuilt.
- **Forking:** `fork()` shares every block and writes or copies nothing. `append()` copies a partly filled last block only when it can't write in place. An unfinished copy protects only the tokens it covers, so writing after those is still in place.
- **Missing free blocks:** `start()` and `append()` now check that enough blocks are available before changing anything, so a failed call leaks nothing.
- **New functions:** I added `idle_blocks()`, `held_blocks()`, `on_copy_finished()` and `is_cached()`. The rest of the public interface is the same, and I didn't edit files owned by other teams.
- **Docs:** I updated `README.md` and the comments in `kv_cache.hpp`.

## Tests
`tests/test_kv_sharing.cpp` has a scenario test for most of the requirements. It also makes random calls and checks them against a simple model and a fake device that enforces the `block_store.hpp` rules.

It runs 100 random seeds by default. I also ran about 1,000 more with the sanitizers, and you can pass a first and last seed to run others. I broke the code in eight deliberate ways, and the tests caught each one.

## Decisions the ticket doesn't settle
- `on_copy_finished()` throws `std::out_of_range` for an unknown or already finished copy, and `is_cached()` does the same for a block that doesn't exist.
- A failed `start()` no longer uses up a sequence number.
- An idle block with an unfinished copy keeps its original idle time, so it doesn't move to the back of the eviction order when the copy finishes.
- Which free block gets taken is unspecified; it is currently the most recently freed one.

## Before you deploy
- **Runtime team:** the runtime must call `on_copy_finished()` for every copy. Otherwise the blocks involved can never be reused once their sequences let go of them.
- **Callers:** the cache now uses the `hasher` passed to its constructor, which was previously ignored. The hasher must therefore outlive the cache, so any caller passing a temporary one needs fixing.