KV-131 is done: sequences now share blocks through forks and through a prefix cache. The code builds without warnings, and all tests pass, both normally and with `KV_SANITIZE=ON`. Nothing is committed.

## The three field reports
- **Recomputed system prompts:** `start()` reuses the longest run of matching cached blocks and writes only the tokens after it.
- **Forks copying everything:** `fork()` only adds a user to each block. `append()` copies a partly filled last block when it's shared, cached, or protected by an unfinished copy of the tokens about to be written.
- **Free blocks going missing:** a `start()` that didn't fit lost the blocks it had already taken. `start()` and `append()` now check that everything fits before they change anything.

## How it works
- **Hash collisions:** the hash only narrows the search. Tokens are always compared on the host, so a collision can't mix up two prefixes.
- **Evicted earlier blocks:** a cached block is still recognised if the block before it is evicted and later recomputed.
- **Other files:** I added a short README section on sharing and didn't edit any files owned by other teams.

## Tests
- `tests/test_kv_sharing.cpp` covers specific scenarios, including eviction order, failed calls and hash collisions.
- `tests/test_kv_random.cpp` runs 1,000 random call sequences against a simple model of the ticket's rules. It compares every write, copy and visible state. It takes about 2 s normally and 11 s with sanitizers.

## Decisions the ticket doesn't settle
- **Hasher lifetime:** the cache now keeps a reference to the `hasher` passed to the constructor, which used to be ignored. It must outlive the cache, so **check that no caller passes a temporary one**. The header says this too.
- **Invalid arguments:** `on_copy_finished()` with an unknown or already finished copy, and `is_cached()` with a block that doesn't exist, throw `std::out_of_range`.
- **Unknown sequences:** `append()` with no tokens still throws if the sequence doesn't exist.
- **Failed `start()`:** it no longer uses up a sequence ID.
- **Choice of free block:** the most recently freed block is taken first, as before.
- **Host memory:** the cache keeps the tokens of each cached prefix on the host. For an evicted block, they stay for as long as a sequence or a longer cached prefix still depends on them.