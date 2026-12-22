The bus now handles all four field reports: handlers and capture destructors can change or destroy it, and it can be used from several threads. All tests pass in the plain, AddressSanitizer/UBSan and ThreadSanitizer builds, and the last two also passed 100 repeated runs. Nothing is committed.

**What changed** (`event_bus.hpp`, `event_bus.cpp`; the public interface is the same)
- **Lifetime:** the bus's internal state is shared, so publishes and `Subscription`s can safely outlive the `EventBus`.
- **Publishing:** `publish()` looks up the next handler after each call instead of iterating a container that can change. It doesn't allocate.
- **Locking:** a mutex guards the bookkeeping and is never held while a handler or a captured object's destructor runs.
- **Waiting:** `reset()` and the destructor wait only where rule 2 requires it. A `Subscription` keeps its reference after `reset()`, so a later reset from an outside thread still waits for a handler that is still running.
- **Tests:** three new files cover reentrancy, threading and the no-allocation rule.

**For the HMI team**
`AlarmPanel` is still not thread-safe. Its handler appends to `shown_` without a lock, so reading `shown()` while the camera publishes alarms is a data race, as are two threads publishing alarms at once. I didn't edit it because they own it.

**One limit to check**
If a handler replaces its own subscription (`sub = bus.subscribe(...)`) and keeps running, destroying `sub` from another thread waits only for the *new* handler. I read "that handler" in rule 2 as the one the `Subscription` currently holds. Don't free data the old handler uses at that point; destroying the bus from an outside thread does wait for it. If rule 2 should cover replaced handlers too, the `Subscription` would have to track them as well.

**Other decisions the ticket doesn't settle**
- **Concurrent calls:** one handler can run on several threads at once. Running them one at a time would mean waiting, which rule 4 forbids.
- **Subscribing during bus destruction:** `subscribe()` returns an inactive `Subscription` and drops the handler.
- **Bus destructor:** from an outside thread, it also waits for handlers unsubscribed earlier that are still running. If one of those is waiting on the destroying thread, they deadlock.
- **Reset after the bus is gone:** this can still wait if the handler is running on another thread. Rule 5 says `reset()` does nothing, but rule 2's safety promise seemed more important.
- **Cases where `reset()` can return before destruction finishes:**
  - It's called from the handler's own capture destructor.
  - It's called from a handler while another thread is already destroying the target.
- **Deadlocks you can still write:** if two captured objects' destructors on different threads each reset the other's subscription, both wait forever.
- **Control loop timing:** `publish()` now takes a mutex briefly around each handler call. If the 1 kHz loop runs at real-time priority, consider priority inversion with the camera and HMI threads.