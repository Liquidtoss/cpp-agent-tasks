# Contributing

## Conventions

- C++20. Library code lives in `src/` and `include/lift/`; each test is a `.cpp` file with a `main()` in `tests/`.
- **Time.** Lift code gets the time only from the injected `Clock`. Never call `std::chrono` clocks or sleep in lift code; tests drive time with their own `Clock`.
- **Faults.** Report faults through `FaultLog::raise()` with a `LIFT_` code. `raise()` may call back into the component that raised the fault, so never call it while holding a lock: collect what you need under the lock, unlock, then raise.
- **Locking.** One mutex per component, short critical sections, and condition-variable waits with a predicate.
- **Compatibility.** Code owned by other teams calls our public headers. Changes must keep their code compiling and working unchanged.

## Files owned by other teams

Don't edit these; ask the owning team instead.

- `include/lift/clock.hpp`, `include/lift/fault_log.hpp` (platform team)
- `include/lift/stacker.hpp`, `src/stacker.cpp` (motion team)
- `tests/test_arbiter_basic.cpp` (shared regression test; add new tests in new files)
