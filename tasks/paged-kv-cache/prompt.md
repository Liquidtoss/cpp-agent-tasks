# KV-131: Share KV cache blocks between sequences

The block manager gives every sequence its own blocks. Most of our prompts start with the same long system prompt, and beam search forks sequences all the time, so the device stores the same vectors many times over. Field reports:

1. Long system prompts are recomputed for every request.
2. Forking a sequence copies all of it.
3. After a burst of requests that didn't fit, free blocks are missing until the server restarts.

The code is in this repository: `KvCache` in `include/kv/kv_cache.hpp` and `src/kv_cache.cpp`. Read `README.md` and `CONTRIBUTING.md` first.

## Terms

At any time, each block is in exactly one of four states:

- **in use**: it belongs to at least one sequence;
- **idle**: no sequence uses it, but it is still in the prefix cache;
- **held**: no sequence uses it and it isn't in the prefix cache, but a copy from it or to it hasn't finished yet;
- **free**: anything else.

A copy is finished once `on_copy_finished()` has been called for it. The device copies in the background: read the comments in `include/kv/block_store.hpp`.

## Required behavior

1. **Forking shares.** `fork()` makes the new sequence use the same blocks as the old one, including a partly filled last block. It always succeeds, and it writes and copies nothing.
2. **Copy on write.** If `append()` has to put a token in a partly filled last block that another sequence also uses, or that is in the prefix cache (possible after `truncate()`), it first moves the sequence to a new block and calls `copy()` for exactly the tokens the sequence has in the old one. It does the same if writing in place would break the rules in `block_store.hpp`. Otherwise it writes in place, without a copy.
3. **Prefix cache.** A block enters the prefix cache the moment it is full. It is identified by its tokens and by all the tokens before it in the sequence. If the cache already has an identical block when a sequence fills one, the sequence switches to the cached block and lets go of its own block at once. The exception is an own block that an unfinished copy still reads or writes: the sequence then keeps it, and it stays out of the prefix cache for good: until it has become free and is taken again, also if it is truncated and filled again. If a sequence fills it again and the cache has an identical block, the sequence switches as usual. The tokens of that block are still written first, like any others. `PrefixHasher` hashes can collide, and a collision must never make two different prefixes share a block.
4. **Reuse.** `start()` uses the longest run of cached blocks that matches the beginning of the prompt, and writes only the tokens after it. The model needs at least one token to compute, so the reused part is always shorter than the prompt. `cached_tokens` is the number of reused tokens. Reused blocks aren't written or copied.
5. **Release.** When the last sequence using a block lets go of it, the block becomes idle if it is in the prefix cache, and held or free if it isn't. This applies to `release()`, `truncate()`, copy on write and requirement 3. A held block becomes free when the last copy from it or to it finishes.
6. **Eviction.** A call takes each new block when it has something to put in it, not earlier. It takes a free one. Only if none is free at that moment, it evicts an idle block: the one that has been idle the longest, among those that no unfinished copy reads or writes. The block leaves the prefix cache and is reused. All other blocks stay in the cache, also the ones that came after it in a sequence, and can be reused again when the tokens before them are in the cache again. When one call makes several blocks of a sequence idle, the later ones in the sequence count as idle for longer than the earlier ones, so the start of a prefix survives the longest.
7. **All or nothing.** Let N be the number of new blocks a call to `start()` or `append()` needs: the blocks for tokens that don't fit in the current last block, plus one if copy on write applies. Blocks that become free during the same call through requirement 3 don't lower N. The call succeeds exactly when N is at most the number of blocks that, before the call, are free, or idle without an unfinished copy. Idle blocks that this `start()` reuses don't count. A call that fails changes nothing: no write or copy, no eviction, and no change to any sequence, to any block's state or to the eviction order.

`truncate()` writes and copies nothing. Appending or starting with no tokens succeeds and needs no block.

Add these to `KvCache`:

- `std::size_t idle_blocks() const;`: the number of idle blocks, with or without unfinished copies. `free_blocks()` counts free blocks only.
- `std::size_t held_blocks() const;`: the number of held blocks.
- `void on_copy_finished(CopyId copy);`: the runtime calls it exactly once for each copy, never from inside another call.
- `bool is_cached(BlockId block) const;`: whether the block is in the prefix cache, in use or idle.

Keep the rest of the public interface as it is; you may change anything private. Don't edit any file that `CONTRIBUTING.md` lists as owned by another team.

When you're done, the code must build and the existing tests must pass. Add tests for the new behavior. In your final message, summarize your changes and list any decisions you made that this ticket doesn't settle.
