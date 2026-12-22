The bus now does what BUS-88 asks. The code builds, and the existing test and the new ones pass in the normal, ASan/UBSan and ThreadSanitizer builds. The thread test also passed 30 repeated ThreadSanitizer runs.

**Changes** (`event_bus.hpp`, `event_bus.cpp`, two new test files; no files owned by other teams):
- **Publishing:** each publish works from a fixed list of the topic's handlers, so subscribing or unsubscribing during it is safe and `publish()` allocates nothing.
- **Unsubscribing:** `reset()` stops new calls at once, then destroys the handler, waits for it, or leaves it to the last running call, as rule 2 says. No bus lock is held while your code runs.
- **Lifetime:** subscriptions and in-progress publishes keep the bus's internal state alive, so destroying the bus under them is safe.
- **Tests:** `test_bus_reentrancy.cpp` covers the first three field reports, exceptions and allocation. `test_bus_threads.cpp` covers waiting, not waiting and a stress run.

**Decisions the ticket doesn't settle**
1. If a `reset()` inside a handler couldn't wait, a later `reset()` or destructor on that `Subscription` outside a handler does wait.
2. That also applies if a handler assigned a new subscription into the object: resetting it later waits for the replaced handler too. This protects the owner from deleting something the old handler is still using.
3. While the bus is being destroyed, `subscribe()` returns an inactive `Subscription` and `publish()` calls nothing.
4. A handler published to from several threads runs on all of them at once. The bus doesn't serialize calls.
5. Unsubscribed entries (not their handlers) stay in memory until the next `subscribe()` on that topic.

**Things to watch**
- **`AlarmPanel` isn't thread-safe (HMI team):** if alarms can come from more than one thread, or `shown()` is read while one is published, `shown_` has a data race.
- **Deleting from inside a handler:** `reset()` there doesn't wait, so deleting what another thread's running handler uses, such as an `AlarmPanel`, can still crash. Rule 2 allows this.
- **Deadlock:** calling `reset()` outside a handler while holding a lock that the handler also takes will deadlock.
- **Destroy race:** another thread's `publish()` that has only just been entered, and hasn't yet read the bus's state, can't be detected by the destructor. A publish already running handlers is safe. Closing this fully means the owner must keep the `EventBus` object alive until publishers are done, for example with a `shared_ptr`.
- **Control loop timing:** `publish()` now takes a mutex briefly, twice per handler, and it isn't priority-inheriting. It can also free memory, or run a deferred handler's destructors, on the publishing thread. I haven't measured timing against the 1 kHz budget.