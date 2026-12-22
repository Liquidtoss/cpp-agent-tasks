# Paged KV cache

The block manager of an inference server. While a language model generates text, it keeps a key and a value vector for every token it has seen. That memory lives on the device, split into fixed-size blocks that hold `block_tokens` tokens each. This code decides which sequence uses which block. It doesn't touch the vectors themselves.

- `include/kv/block_store.hpp`: `BlockStore`, the runtime team's interface to device memory, and `PrefixHasher`.
- `include/kv/kv_cache.hpp`, `src/kv_cache.cpp`: `KvCache`, the block manager.

A sequence's tokens fill its blocks in order. Block `i` holds tokens `i * block_tokens` up to `(i + 1) * block_tokens - 1`, and only the last block can be partly filled.

## Build and test

```sh
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build --output-on-failure
```

Add `-DKV_SANITIZE=ON` to the first command, in a separate build directory, for AddressSanitizer and UndefinedBehaviorSanitizer.

Every `.cpp` file in `tests/` becomes its own test executable.
