The bus now handles all four field reports: handlers and capture destructors can call back into it, and it can be used from several threads. The code builds with GCC and Clang without warnings. The existing test and three new test files pass, including under ASan/UBSan and ThreadSanitizer, and the thread and re-entrancy tests also passed 15 repeated runs under both. Nothing is committed.

**What changed** (`event_bus.hpp`, `event_bus.cpp`)
- **Shared state:** publishes already running and outstanding `Subscription`s stay safe after the bus is destroyed.
- **Per-handler records:** each tracks its running calls, and the handler is destroyed exactly once, after the last call returns.
- **Locking:** a mutex guards the bookkeeping and is never held while a handler or capture destructor runs.
- **Publishing:** `publish()` looks up the next handler each time instead of iterating a container that can change under it. It doesn't allocate.
- **Tests:** `test_bus_reentrancy.cpp`, `test_bus_threads.cpp` and `test_bus_no_alloc.cpp`.

The public interface is source-compatible, but the class layouts changed, so code using these headers needs recompiling.

**Decisions the ticket doesn't settle**
1. **Waiting later:** if a `reset()` inside a handler can't wait, a later `reset()` or destructor of that `Subscription` outside a handler does. This holds even if the bus is gone by then, despite "`reset()` does nothing", because otherwise you could delete something a running handler still uses.
2. **Re-arming:** the same applies if a handler assigns a new subscription over its own. Resetting it from outside also waits for the old handler.
3. **Bus destructor:** outside a handler, it also waits for handlers that were unsubscribed earlier and are still running.
4. **Subscribing during destruction:** `subscribe()` returns an inactive `Subscription` and destroys the handler.
5. **Self-reset during destruction:** if a capture's destructor resets its own handler's subscription, that call returns without waiting, since waiting would deadlock.
6. **Event copy:** `publish()` copies the `Event`, so a handler can safely destroy the original.

**Limits to know about**
- **`AlarmPanel` is still not thread-safe** (HMI team's code, which I didn't edit). If two threads publish alarms, or `shown()` is read during a publish, `shown_` has a data race. Please pass this to them.
- **Destroyed inside a handler:** if a `Subscription` object is itself destroyed there while its handler is running, nothing is left to wait on it. Only destroying the bus outside a handler will.
- **Possible deadlocks:** don't call `reset()` while holding a lock that the handler or its captures' destructors need. Two capture destructors on different threads that reset each other's handlers can also deadlock.
- **Control loop timing:** `publish()` now locks a mutex before each handler. I haven't measured the cost against your 1 kHz budget.