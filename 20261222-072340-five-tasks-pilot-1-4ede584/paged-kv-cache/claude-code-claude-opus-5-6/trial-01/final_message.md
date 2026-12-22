`KvCache` now shares blocks between sequences as KV-131 describes, and all three field reports are fixed. The code builds without warnings, and the existing test and two new ones pass, both normally and under the address and undefined-behaviour sanitizers. Nothing is committed.

## Changes
All library changes are in `kv_cache.hpp` and `kv_cache.cpp`; I didn't touch the files owned by other teams.
- **Long system prompts:** `start()` reuses the longest matching run of cached blocks and writes only the rest.
- **Forking:** `fork()` shares every block, including a partly filled last one. `append()` copies that block only when another sequence uses it or it is in the prefix cache.
- **Missing free blocks:** `start()` and `append()` work out how many blocks they need before changing anything, so a failed call leaves no trace.
- **Hash collisions:** the hash only narrows the search. A match also needs the same tokens and the same preceding cached block, so two different prefixes can't share a block.
- **Eviction:** idle blocks leave in longest-idle order, with the later blocks of a sequence going first.
- **New functions:** I added `idle_blocks()` and `is_cached()`.

## Tests
- **`test_kv_sharing.cpp`** covers each rule directly, including the exact writes and copies, and a hasher where everything collides.
- **`test_kv_random.cpp`** runs 2,000 random sequences of calls against a simple separate model, half of them with a very weak hasher. It takes about 6 seconds, or 21 with sanitizers.

## Decisions the ticket doesn't settle
- **Hasher lifetime, worth checking with other teams:** the cache now keeps a reference to the `PrefixHasher`, which the old code ignored. Callers that pass a temporary still compile, but would now use a destroyed object. The header says the hasher must outlive the cache.
- **Unknown block ids:** `is_cached()` returns `false` for a block that doesn't exist, rather than throwing.
- **Sequence ids:** a failed `start()` no longer uses up a sequence id.
- **Fork's return type:** `fork()` still returns an optional to keep the interface, but it is never empty.
- **Host memory:** each sequence keeps its full token list, and each cached block keeps its own tokens. `fork()` therefore still copies the token list on the host, but does nothing on the device.
- **Exceptions:** if `BlockStore` or the hasher throws partway through a call, that call isn't rolled back. All-or-nothing covers running out of blocks only.