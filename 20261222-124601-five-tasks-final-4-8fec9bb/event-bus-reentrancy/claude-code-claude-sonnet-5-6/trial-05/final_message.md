The bus now handles all four field reports. All three test programs passed 30 repeated runs each in the normal, AddressSanitizer/UBSan and ThreadSanitizer builds.

**Changes** (only `event_bus.hpp`, `event_bus.cpp` and two new test files; public interface unchanged):
- **Changes during a publish:** each publish walks an unchanging snapshot of the handler list, so subscribing or resetting can't invalidate it, and `publish()` doesn't allocate.
- **Handler lifetime:** a handler is destroyed only once it is unsubscribed and no call to it is running.
- **Destroying the bus:** its internal state is shared, so publishes in progress and leftover `Subscription`s stay safe.
- **Threads:** one mutex guards the state, and it is never held while a handler or a capture's destructor runs.
- **Tests:** `test_bus_reentrancy.cpp` covers changes made from handlers and destructors, exceptions and allocation-free publishing. `test_bus_threads.cpp` covers the waiting rules and a stress run.

**Decisions the ticket doesn't settle**
1. **A later `reset()` still waits.** If a handler resets or replaces its own subscription, a `reset()` or destructor of that `Subscription` on another thread still waits for the running call. Otherwise the owner could be deleted while the handler is using it.
2. **Outliving the bus:** if the bus was destroyed from a handler that is still running, `reset()` on another thread waits for it. This reads rule 2 as stronger than rule 5's "does nothing".
3. **Bus destructor:** outside a handler, it also waits for handlers that were already unsubscribed but are still running.
4. **Subscribing during bus destruction** returns an inactive `Subscription` and discards the handler.
5. **Self-reset from a capture's destructor** returns immediately, because the handler can't finish being destroyed until that destructor returns.
6. **Event copy:** `publish()` copies the `Event`, so a handler can safely delete whatever held the original.

**Limits to know about**
- **Possible deadlocks:** the waiting rules allow some that the bus can't prevent:
  - calling `reset()` while holding a lock that the handler needs;
  - handlers on two different buses, each resetting a subscription to the other's running handler;
  - two threads destroying handlers whose capture destructors reset each other.
- **Narrow race on destruction:** if a handler destroys the bus just as another thread is entering `publish()`, before it has taken its reference to the shared state, behavior is still undefined. Nothing stored inside the bus object can fully close that gap.
- **Control loop timing:** `publish()` takes the mutex briefly for each handler. A `subscribe()` on another thread holds it while building the new list, which can delay the 1 kHz loop slightly. I didn't measure this.
- **Memory:** a small record of each removed handler stays until the next `subscribe()` on that topic.

**For the HMI team:** `AlarmPanel` is still not thread-safe. The publishing thread appends to `shown_` with no lock, so reading `shown()` from the HMI thread while the camera publishes alarms is a data race. The bus can't fix that, and I didn't edit their files.

Nothing is committed.