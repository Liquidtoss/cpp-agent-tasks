# Machine configuration

Reads and writes the configuration file of the tray-handling machine. The operators switch the machine off at the main breaker, so the power can fail at any moment.

- `include/cfg/fs.hpp`: `Fs` and `File`, the platform team's file interface. It says what survives a power failure.
- `include/cfg/config_store.hpp`, `src/config_store.cpp`: `ConfigStore`, which loads, changes and saves the configuration.
- `docs/format.md`: the file format and its versions.
- `tests/mem_fs.hpp`: `MemFs`, a simple in-memory `Fs` for tests. It doesn't simulate power failures or errors.

## Build and test

```sh
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build --output-on-failure
```

Add `-DCFG_SANITIZE=ON` to the first command, in a separate build directory, for AddressSanitizer and UndefinedBehaviorSanitizer.

Every `.cpp` file in `tests/` becomes its own test executable.
