The bus in BUS-88 is now safe for handlers that change it and for use from several threads. The public interface is source-compatible, publishing doesn't allocate, and no other team's files changed.

All four test programs pass in the normal, ASan/UBSan and ThreadSanitizer builds, and the threading tests also passed 40 repeated runs under each sanitizer. Nothing is committed.

**What changed**
- **Handler storage:** an entry now stays in its topic's list until its handler is destroyed and no publish is positioned on it. This lets `publish()` walk the live list without copying it.
- **Locking:** one mutex per bus, never held while a handler or a captured object's destructor runs.
- **Lifetime:** `Subscription` and `publish()` share ownership of the bus's internal state, so a handler can safely destroy the bus.
- **Docs and tests:** I updated the header comments and `README.md`, and added `test_bus_reentrancy.cpp`, `test_bus_threads.cpp` and `test_bus_allocation.cpp`.

**Decisions the ticket doesn't settle**
1. **Concurrent handlers:** publishes on different threads run handlers at the same time, even the same handler. Order is guaranteed only within one publish.
2. **Second `reset()`:** if a handler resets a subscription while it's still running elsewhere, a later `reset()` or destructor of that object, outside a handler, still waits for it. This also applies after the bus is gone.
3. **Assigning over a subscription:** `sub = ...` unsubscribes the old handler and then forgets it. If that happens inside a handler while the old one is running on another thread, destroying `sub` later won't wait for it. The bus destructor still does.
4. **Subscribing during bus destruction:** you get an inactive `Subscription`, and the handler is destroyed without being called.
5. **Overlapping `subscribe()` and `publish()`:** the cutoff is the moment the handler is registered, just before `subscribe()` returns. A publish starting in that tiny gap will call it.

**Risks to check**
- **HMI team, `AlarmPanel`:** its `shown_` list has no lock. If the camera thread publishes alarms while the HMI thread reads `shown()`, or two threads publish alarms, that is still a data race and can crash. I didn't edit their files.
- **Deadlocks the rules allow:** a waiting `reset()` hangs if the caller holds a lock the handler needs. Two captured destructors on different threads that each reset the other's subscription, outside any handler, can also wait on each other forever.
- **Control loop timing:** `publish()` now takes a mutex, which doesn't protect against priority inversion. If the 1 kHz loop has a hard deadline and lower-priority threads use the bus, measure this on the machine.