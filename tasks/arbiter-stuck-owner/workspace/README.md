# Tray lift

Control code for the lift that the tray stackers share on the tray-handling line.

- `include/lift/arbiter.hpp`, `src/arbiter.cpp`: `LiftArbiter`, which decides which stacker may use the lift.
- `include/lift/stacker.hpp`, `src/stacker.cpp`: `Stacker`, the motion team's code that moves trays and calls the arbiter.
- `include/lift/clock.hpp`: the injected `Clock` (`SteadyClock` on the machine).
- `include/lift/fault_log.hpp`: `FaultLog`, which reports faults to the operator console and the factory host.

## Build and test

```sh
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build --output-on-failure
```

Sanitizer builds: add `-DLIFT_SANITIZE=address` (AddressSanitizer and UndefinedBehaviorSanitizer) or `-DLIFT_SANITIZE=thread` (ThreadSanitizer) to the first command, in a separate build directory.

Every `.cpp` file in `tests/` becomes its own test executable.
