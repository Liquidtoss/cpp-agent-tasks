# Contributing

## Conventions

- C++20. Library code lives in `src/` and `include/bus/`; each test is a `.cpp` file with a `main()` in `tests/`.
- **Threads.** Any thread may call the bus, and use its own `Subscription` objects, at any time. Callers follow two rules, so the bus doesn't have to handle these cases: one `Subscription` object is never used by two threads at once, and once the destructor of the bus has started, no other thread starts a call on the bus or on one of its `Subscription`s, except from a handler that is already running, which may still reset a `Subscription`. Never spin or poll to wait for another thread.
- **Allocation.** `publish()` runs inside the 1 kHz control loop and must not allocate heap memory itself, however many handlers there are, however deeply publishes nest and on whichever thread. `subscribe()` may allocate.
- **Errors.** Never swallow an exception from a handler. The control loop decides what to do with it.
- **Compatibility.** Code owned by other teams calls our public headers. Changes must keep their code compiling and working unchanged.

## Files owned by other teams

Don't edit these; ask the owning team instead.

- `include/bus/event.hpp` (platform team)
- `include/bus/alarm_panel.hpp`, `src/alarm_panel.cpp` (HMI team)
- `tests/test_bus_basic.cpp` (shared regression test; add new tests in new files)
