BUS-88 is done: the bus now lets handlers change or destroy it, and can be used from several threads. The existing and new tests pass with GCC (plain, ASan/UBSan and TSan builds) and with Clang. The two new test files also passed 100 repeated runs each under ASan and TSan.

**Changes**
- **`event_bus.hpp` / `event_bus.cpp`:** the internals are rewritten, and the public interface is source-compatible. State is shared between the bus and its subscriptions, so a `Subscription` can safely outlive the bus.
- **Locking:** one mutex per bus, never held while a handler or its destructor runs. `publish()` doesn't allocate.
- **Tests:** I added `tests/test_bus_reentrancy.cpp` (including an allocation check) and `tests/test_bus_threads.cpp`. Some thread tests use short sleeps or timed waits to set up the ordering, so on a slow machine they could miss the case they target.

**Tell the HMI team:** `AlarmPanel` is still not thread-safe, and I couldn't edit it.
- If two threads publish alarms at once, both push to `shown_` without a lock.
- Calling `shown()` while an alarm is being published is also a data race.

**Decisions the ticket doesn't settle**
1. **Deadlock cases where `reset()` returns early.** This applies to a `reset()` made while destroying a handler, when waiting could never finish. One case is two handlers that own each other's subscriptions. Another is when the bus destructor is waiting on this thread while this thread waits on a handler the destructor's thread holds. The handler may then not be destroyed yet when `reset()` returns.
2. **Destroying the bus from a handler** still waits for handler destructions already in progress on other threads, because all non-running handlers must be gone when the destructor returns.
3. **Calls during destruction** (from a captured object's destructor): `publish()` does nothing, `subscriber_count()` returns 0, and `subscribe()` returns an inactive `Subscription` and destroys the handler.
4. **After the destructor has finished,** `reset()` returns without waiting, even if a handler that destroyed the bus is still running.

**Limits to know about**
- **Deleting objects inside a handler:** there, `reset()` never waits, so it isn't safe to delete what the other handler uses right afterwards. This matters if the recipe screen closes itself while the camera thread is running one of its handlers.
- **Two buses:** handlers on different buses that reset each other at the same time will deadlock, because the ticket requires waiting there. The same happens if you call `reset()` while holding a lock that the running handler needs.
- **Control loop timing:** `publish()` now takes the mutex around every handler call and looks up the next handler in a tree. I haven't measured the cost against your 1 kHz budget.