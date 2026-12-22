The bus now meets the six guarantees in BUS-88, and all four field reports are addressed. The code builds, and the existing test plus three new test files pass under gcc, ASan/UBSan and ThreadSanitizer, including 200 repeated runs of each. A clang build passes once too. No files owned by other teams were edited, and nothing is committed.

**What changed**
- **Lifetime:** the bus state is now shared, so publishes in progress and `Subscription`s can safely outlive the `EventBus`.
- **Locking:** a mutex guards that state and is never held while a handler or a captured object's destructor runs.
- **Unsubscribing:** a handler is destroyed only once it has no running calls. `reset()` and the bus destructor wait for that only when the calling thread isn't running a handler of this bus.
- **No allocation in `publish()`:** each publish tracks its position with a small record on the stack.
- **Public interface:** names, parameters and return types are unchanged; only private members differ.
- **New tests:** in `tests/`, `test_bus_reentrancy.cpp`, `test_bus_threads.cpp` and `test_bus_allocation.cpp`.

**Decisions the ticket doesn't settle** (please check these)
1. **Bus destructor and already-reset handlers:** it also waits for a handler that reset itself and is still running on another thread, so nothing is still running once it returns (unless it was destroyed from a handler).
2. **`reset()` after the bus is gone:** if a handler destroyed the bus, a handler may still be running elsewhere. `reset()` from a non-handler thread then still waits for it, so it's safe to delete what the handler used.
3. **Subscribing while the bus is being destroyed:** you get an inactive `Subscription`, and the handler is destroyed without being called.
4. **When "destroyed on return" can't hold:**
   - A captured destructor that resets its own subscription returns at once, because waiting would deadlock.
   - On a handler thread, `reset()` also returns at once if another thread is still destroying that handler.
5. **Event copy:** handlers receive a copy of the `Event`, so a handler can safely delete whatever owned the original.
6. **Constructor:** `EventBus()` now allocates, so it can throw `std::bad_alloc`.

**Things to watch**
- **`AlarmPanel` is still not thread-safe (HMI team's file).** Its handler appends to `shown_` with no lock. Publishing alarms from the camera thread while the HMI reads `shown()`, or publishing alarms from two threads at once, is a data race. The bus can't fix this, so please raise it with them.
- **Deadlocks callers can still cause:** don't call `reset()` or destroy the bus from a non-handler thread while holding a lock that the handler also takes. The call has to wait for the handler, and the handler is waiting for your lock.
- **Cost:** `publish()` now locks and unlocks around each handler call, and `reset()` searches the topic's handlers one by one. I didn't measure either against your 1 kHz loop's timing budget.