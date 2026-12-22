KV-131 is implemented: sequences now share KV cache blocks. The code builds, and both the existing test and the new ones pass, with and without the sanitizers. Nothing is committed.

**The three field reports**
- **System prompts:** full blocks now go into a prefix cache, and `start()` reuses them.
- **Forking:** `fork()` shares every block and writes nothing. A partly filled block is copied only when an `append()` needs it.
- **Missing free blocks:** a failed call used to keep the blocks it had already taken. `start()` and `append()` now check the space first, so a failed call changes nothing.

I also added the four new functions, `tests/test_kv_sharing.cpp` and a short paragraph in `README.md`. I didn't touch the files owned by other teams.

Besides the tests in the repo, I compared the code with a deliberately simple model of the ticket over 30,000 random runs. Writes, copies, return values and block states all matched. I wrote both, so this wouldn't catch a misreading of the ticket, and I didn't keep the model in the repo.

**Tell the teams that call this code.** The public interface still compiles as before, but:
- **Hasher lifetime:** the cache used to ignore the `PrefixHasher` and now keeps a reference to it. A caller that passes a temporary still compiles but would crash or misbehave.
- **Copy reports:** the runtime must call `on_copy_finished()`, otherwise blocks involved in copies are never freed or evicted.
- **Block IDs:** a sequence's blocks can change during `append()`, so callers need to read `blocks()` again afterwards.

**Decisions the ticket doesn't settle**
- **Duplicate blocks kept because of a copy:** they stay out of the cache until they become free, even if truncated and refilled with different tokens.
- **Evicted prefixes:** the cache keeps a small record in host memory (including the tokens) while a sequence or a later cached block still depends on that prefix. This is how later blocks can be found again.
- **Which free block is taken:** the most recently freed one, except that at startup they go in order from 0.
- **Bad input:** `on_copy_finished()` with an unknown ID, or `is_cached()` with an out-of-range block, throws `std::out_of_range`.
- **Exceptions:** if `BlockStore` or the hasher throws partway through a call, the cache isn't rolled back.