KV-131 is done: sequences now share blocks, and all three field reports are fixed. The code builds without warnings. The existing test and the new ones pass, both normally and with AddressSanitizer and UndefinedBehaviorSanitizer. Nothing is committed.

## Changes
- **System prompts:** `start()` reuses the longest cached run of blocks and writes only the rest. Matches compare the actual tokens, so hash collisions can't mix up prompts. A cached block can still be reused after an earlier block of its prefix was evicted and recomputed.
- **Forking:** `fork()` only adds a user to each block. `append()` copies a block only when it may not write in place. While a copy is unfinished, it still writes in place past the tokens being copied.
- **Missing blocks:** `start()` and `append()` check that enough blocks are available before changing anything, so failed calls no longer lose blocks.
- **New functions:** I added `idle_blocks()`, `held_blocks()`, `on_copy_finished()` and `is_cached()`. The rest of the public interface is unchanged, and so are the files owned by other teams.
- **Tests:** `tests/test_kv_sharing.cpp` has a test for each behavior, plus 300 random runs that check every step against the ticket's rules. Half of those runs use a hasher where every hash collides. I also planted 12 bugs in scratch copies: 11 failed the tests and one hung them.

## Decisions the ticket doesn't settle
- **The hasher must now outlive the cache.** The old constructor ignored it, so a caller passing a temporary hasher worked before but would now break. The compiler won't catch this, so **check existing callers**. I documented it in the header.
- **Runtime must report copies:** until `on_copy_finished()` is called for a copy, its blocks can't be evicted or become free.
- **Invalid arguments:** `on_copy_finished()` with an unknown or already finished copy throws `std::out_of_range`, and so does `is_cached()` with an invalid block number.
- **Failed `start()` calls no longer use up a sequence number.**
- **Fully cached prompts still need a block:** if a prompt is a whole number of blocks and all are cached, the last block is recomputed. That needs one available block, even though the sequence then usually switches to the cached one. If only that idle cached block is available, it is evicted and refilled.