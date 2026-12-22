The event bus now meets all six rules in the ticket, and the four reported crashes are fixed. All three test programs pass 10 runs in a row with GCC release, ASan+UBSan and TSan builds, and with Clang. Against the old bus code, both new test programs fail.

## What changed
- **Bus code (`include/bus/event_bus.hpp`, `src/event_bus.cpp`)**:
  - The bus's state now stays alive as long as any `Subscription` or running publish needs it, so either can outlive the bus.
  - No lock is held while a handler or a captured object's destructor runs.
  - `publish()` doesn't allocate, including when publishes nest; a test checks this.
  - The public interface is unchanged, and no file owned by another team was edited.
- **Tests**: `tests/test_bus_reentrancy.cpp` covers callbacks into the bus, exceptions and allocation. `tests/test_bus_threads.cpp` covers waiting, deadlocks and a stress run.
- **`CMakeLists.txt`**: each test now has a 120 s timeout, so a deadlock fails instead of hanging.
- **`README.md`**: there is a new section on threads and callbacks.

## Decisions the ticket doesn't settle
1. **Resetting after the bus is gone:** I took "does nothing" literally, so `reset()` doesn't wait. This matters only if a handler destroyed the bus while another handler was running on a different thread. That other handler may still be running after `reset()` returns, so don't delete what it uses yet.
2. **Handlers already unsubscribed:** when the bus destructor has to wait, it also waits for handlers that were reset earlier but are still running or being destroyed.
3. **Handlers that own each other's `Subscription`:** if two threads are destroying such a pair while the bus is destroyed, rule 2 taken strictly would deadlock. One `reset()` detects this and returns early. The same applies when a captured destructor resets the handler it belongs to.
4. **Using a bus while it is being destroyed:** captured destructors can still call it. `subscribe()` returns an inactive `Subscription`, `publish()` calls nothing, and `subscriber_count()` is 0.
5. **Event copy:** `publish()` copies the event, because a handler may destroy the original.
6. **Simultaneous calls:** a handler can run on several threads at once if they publish on its topic together. Handlers with shared state need their own protection. `AlarmPanel` has none, so the HMI team should check this if alarms can come from more than one thread, or if `shown()` is read while another thread publishes.

**Remaining deadlock risks:** `reset()` can still deadlock if the caller holds a lock the handler needs. It can also deadlock if handlers of two different buses each reset the other's subscription from different threads. Rule 2 requires the wait in both cases.