# Contributing

## Conventions

- C++20. Library code lives in `src/` and `include/hostlink/`; each test is a `.cpp` file with a `main()` in `tests/`.
- **Threads.** Each side runs on one event-loop thread, so there are no locks. Don't add any.
- **Calls back.** The network, the machine and command callbacks may call back into the object that called them before they return. `ports.hpp` says which calls can do that. Leave your object in a consistent state before you make such a call, and don't assume that nothing has changed after it.
- **Time.** Get the time only from the injected `Clock`. Never call `std::chrono` clocks or sleep in library code.
- **Compatibility.** Code owned by other teams calls our public headers. Changes must keep their code compiling and working unchanged.

## Files owned by other teams

Don't edit these; ask the owning team instead.

- `include/hostlink/messages.hpp` (protocol team)
- `include/hostlink/ports.hpp` (platform team)
- `tests/test_link_basic.cpp` (shared regression test; add new tests in new files)
