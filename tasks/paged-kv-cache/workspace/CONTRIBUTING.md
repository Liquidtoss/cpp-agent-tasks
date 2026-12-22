# Contributing

## Conventions

- C++20. Library code lives in `src/` and `include/kv/`; each test is a `.cpp` file with a `main()` in `tests/`.
- **Threads.** The scheduler thread makes every call, so the cache has no locks. Don't add any.
- **Device memory is write-only from here.** `BlockStore` has no way to read a block back, because reading from the device stalls it. Keep what you need to know about a block on the host.
- **Writes and copies are expensive.** Call `BlockStore` only for tokens that really have to be written or copied.
- **Compatibility.** Code owned by other teams calls our public headers. Changes must keep their code compiling and working unchanged.

## Files owned by other teams

Don't edit these; ask the owning team instead.

- `include/kv/block_store.hpp` (runtime team)
- `tests/test_kv_basic.cpp` (shared regression test; add new tests in new files)
