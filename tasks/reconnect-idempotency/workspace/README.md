# Host link

The factory host sends commands to a tray-handling machine ("move tray 7 to slot 3") over a network connection that breaks now and then. Running such a command twice can crash a tray into another.

- `include/hostlink/messages.hpp`: the messages, defined by the protocol team.
- `include/hostlink/ports.hpp`: the interfaces to the network, the machine, its journal and the clock.
- `include/hostlink/command_client.hpp`, `src/command_client.cpp`: `CommandClient`, which runs on the host.
- `include/hostlink/command_server.hpp`, `src/command_server.cpp`: `CommandServer`, which runs on the machine.

The network keeps messages in order while a connection lasts. When it breaks, messages in either direction can be lost, and neither side knows which. The machine can also learn late that an old connection is gone: the host may already be connected again. And the machine's program can stop at any moment, for example when the operator switches the machine off, and start again later.

## Build and test

```sh
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build --output-on-failure
```

Add `-DLINK_SANITIZE=ON` to the first command, in a separate build directory, for AddressSanitizer and UndefinedBehaviorSanitizer.

Every `.cpp` file in `tests/` becomes its own test executable.
