# Machine event bus

The in-process event bus of the tray-handling machine. Sensors publish events, and the parts of the control program that care subscribe to them.

- `include/bus/event.hpp`: `Event` and `Topic`.
- `include/bus/event_bus.hpp`, `src/event_bus.cpp`: `EventBus`, and `Subscription`, the token that keeps a handler subscribed.
- `include/bus/alarm_panel.hpp`, `src/alarm_panel.cpp`: `AlarmPanel`, the HMI team's operator panel. It subscribes to the bus.

## Build and test

```sh
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build --output-on-failure
```

Add `-DBUS_SANITIZE=ON` to the first command, in a separate build directory, for AddressSanitizer and UndefinedBehaviorSanitizer, or `-DBUS_TSAN=ON` for ThreadSanitizer.

Every `.cpp` file in `tests/` becomes its own test executable.
