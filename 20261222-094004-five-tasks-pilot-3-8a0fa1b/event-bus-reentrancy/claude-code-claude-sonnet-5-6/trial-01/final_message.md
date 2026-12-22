The bus now handles all four field reports. All four test programs pass in the plain, AddressSanitizer/UBSan and ThreadSanitizer builds, and the thread tests also passed repeated runs (about 140–200 in each build). No file owned by another team was edited, and the public signatures are unchanged.

**What changed**
- **Shared state:** the bus's data now lives in an object that publishes and `Subscription`s also hold. Destroying the bus from a handler, or outliving it, is safe.
- **Handler lifetime:** an unsubscribed handler is skipped at once, but destroyed only when no call is running. No lock is held while handlers or captured destructors run.
- **Waiting:** `reset()` and `~EventBus` wait for running calls, except on a thread that is running a handler of that bus.
- **Allocation:** `publish()` doesn't allocate, and a test checks this.
- **Tests:** added `test_bus_reentrancy.cpp`, `test_bus_threads.cpp`, `test_bus_alloc.cpp` and a small `check.hpp`.

**Decisions the ticket doesn't settle**
1. **A second `reset()` still waits.** If a handler resets its own subscription, a later `reset()` or destructor on another thread still waits for the running call. This holds even if the bus has since been destroyed. Rule 5 says that `reset()` "does nothing" then, but returning early would let you delete objects the handler is still using.
2. **Reassigning a `Subscription` inside a handler drops the old one.** After `sub = bus.subscribe(...)` there, destroying `sub` later waits only for the new handler, not for an old one that is still running. Destroying the bus from outside a handler still waits for both. If handlers that re-arm themselves need the stronger promise, I can add it.
3. **Circular teardown returns early.** If two captured destructors would each wait for the other, one `reset()` returns before the other handler is fully destroyed, instead of deadlocking.
4. **A destructor already running elsewhere isn't waited for.** A `reset()` inside a handler returns even if another thread is still destroying the target handler, because it must never wait there.
5. **Subscribing during bus destruction** (from a captured destructor) returns an inactive `Subscription` and destroys the new handler.

**Deadlocks the bus can't prevent**
- Calling `reset()` while holding a lock that the running handler needs.
- Handlers on two different buses resetting each other's subscriptions at the same moment.

**For the HMI team:** `AlarmPanel` is still not thread-safe. Its handler appends to `shown_` on whichever thread publishes, and `shown()` reads it with no lock. With the camera publishing on its own thread, that is a data race if alarms come from it, or from more than one thread. It's their file, so I left it alone.