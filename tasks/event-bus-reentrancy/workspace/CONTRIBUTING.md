# Contributing

## Conventions

- C++20. Library code lives in `src/` and `include/bus/`; each test is a `.cpp` file with a `main()` in `tests/`.
- **Threads.** The bus belongs to the control loop's thread. Every call, handler and destructor runs on that thread, so the bus has no locks. Don't add any.
- **Allocation.** `publish()` runs inside the 1 kHz control loop and must not allocate heap memory itself, however many handlers there are and however deeply publishes nest. `subscribe()` may allocate.
- **Errors.** Never swallow an exception from a handler. The control loop decides what to do with it.
- **Compatibility.** Code owned by other teams calls our public headers. Changes must keep their code compiling and working unchanged.

## Files owned by other teams

Don't edit these; ask the owning team instead.

- `include/bus/event.hpp` (platform team)
- `include/bus/alarm_panel.hpp`, `src/alarm_panel.cpp` (HMI team)
- `tests/test_bus_basic.cpp` (shared regression test; add new tests in new files)
