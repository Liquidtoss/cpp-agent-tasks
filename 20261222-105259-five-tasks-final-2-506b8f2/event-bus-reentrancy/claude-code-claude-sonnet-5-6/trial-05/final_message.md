The event bus now handles all four field reports: handlers and capture destructors can change or destroy it, and several threads can use it. The existing test and my new ones pass in the plain, ASan/UBSan and TSan builds, including 200 repeated runs of each.

**Changes**
- `EventBus` and `Subscription` keep the same public interface. The changes are in `event_bus.hpp` and `event_bus.cpp`, and no other team's files were edited.
- The bus's state is now shared, so a running publish or a leftover `Subscription` stays safe after the bus is destroyed.
- A handler stays in its list until it has been destroyed. A publish can therefore keep its place while handlers come and go, without allocating.
- One mutex per bus guards the state. It is never held while a handler or a captured object's destructor runs.
- New tests are in `test_bus_reentrancy.cpp`, `test_bus_threads.cpp` and `test_bus_allocation.cpp`.

**Decisions the ticket doesn't settle**
1. **Reset after the bus is gone:** if a handler destroys the bus while another handler is still running on a second thread, a later `reset()` of that second handler waits for it, unless the caller is itself inside a handler of that bus. Rule 5 says `reset()` does nothing then, but returning early would break rule 2's promise that you can delete what the handler used.
2. **Handler already being destroyed elsewhere:** inside a handler, `reset()` returns without waiting, even if another thread is still destroying the target. This can happen while the bus is being destroyed.
3. **Bus destructor:** outside a handler, it also waits for handlers that were reset earlier and are still running.
4. **Self-reference:** if a handler's own captured destructor destroys the bus, the bus doesn't wait for that handler, since it would be waiting on itself.
5. **Subscribing during bus destruction:** `subscribe()` returns an inactive `Subscription` and discards the handler.
6. **Concurrent calls:** the same handler can run on several threads at once, because serializing calls would mean waiting on other threads (rule 4).

**Before you ship**
- **`AlarmPanel` (HMI team):** its `shown_` vector has no lock. It is unsafe if two threads publish alarms, or if `shown()` is read while another thread publishes. The bus can't fix this, so please tell the HMI team.
- **Deadlock risk for callers:** outside a handler, `reset()` waits for the running handler. Don't call it while holding a lock that the handler also takes.
- **Control loop timing:** `publish()` now locks the mutex before and after each handler call. I didn't measure the cost or jitter at 1 kHz. If the loop runs at real-time priority, check for priority inversion, as `std::mutex` doesn't protect against it by default.

Nothing is committed; the changes are in your working tree.