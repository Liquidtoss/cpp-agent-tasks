# Contributing

## Conventions

- C++20. Library code lives in `src/` and `include/cfg/`; each test is a `.cpp` file with a `main()` in `tests/`.
- **Files.** All file access goes through the injected `Fs`. Library code never uses `<fstream>`, `<filesystem>` or system calls. Read the comments in `fs.hpp` before you write a file: they are the only guarantees the machine's disk gives.
- **Errors.** Library code reports errors through `Status`, not through exceptions.
- **Unknown settings.** Newer tools and other teams put their own settings in the file. Never drop or change a line you don't know.

## Files owned by other teams

Don't edit these; ask the owning team instead.

- `include/cfg/fs.hpp` (platform team)
- `docs/format.md` (platform team)
- `tests/mem_fs.hpp`, `tests/test_config_basic.cpp` (shared regression test; add new tests in new files)
