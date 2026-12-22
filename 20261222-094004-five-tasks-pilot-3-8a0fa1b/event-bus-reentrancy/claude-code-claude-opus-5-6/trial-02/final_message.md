BUS-88 is done: the event bus now follows all six rules, and all four crashes from the field reports are covered. The code builds without warnings. The existing test and the three new ones pass in the normal, ASan/UBSan and TSan builds, repeated 5–10 times each. The new re-entrancy and thread tests fail on the old code. Nothing is committed yet, and no file owned by another team was changed.

## Changes
- **Bus state (`event_bus.hpp`, `event_bus.cpp`):** `EventBus` and `Subscription` now share ownership of the bus's internal state. A publish in progress or a leftover `Subscription` therefore stays safe after the bus is destroyed.
- **Publishing:** `publish()` finds the next handler again after each call, so handlers can change the subscriptions freely. It never allocates, and no lock is held while a handler or a captured object's destructor runs.
- **Unsubscribing:** a `reset()` that has to wait sleeps until the running calls finish, then destroys the handler itself. Inside a handler it never waits, and the last running call cleans up.
- **Tests:** there are new tests for re-entrancy, threads and allocation, plus a small shared header, `tests/check.hpp`.
- **Other files:** `CMakeLists.txt` now has a 120 s test timeout, so a deadlock shows up as a failed test. `README.md` has a section on handlers and threads.

## Decisions the ticket doesn't settle
1. **The bus destructor also waits for handlers that were already unsubscribed** but are still running or being destroyed. You can then safely delete what they used. It doesn't wait if it's called from inside a handler.
2. **Using a bus while it's being destroyed** (from a captured object's destructor): `publish()` calls nothing, `subscriber_count()` is 0, and `subscribe()` returns an inactive `Subscription`.
3. **When a handler destroys the bus**, other handlers may still be running on other threads. As rule 5 says, a later `reset()` does nothing, so it doesn't wait for them either.
4. **The same handler can run on two threads at once** if both publish on its topic. Making them take turns would break rule 4, so handlers must protect their own shared data. This affects `AlarmPanel`: its `shown_` list has no lock, so the HMI team should check it if alarms can be published from more than one thread, or while the screen reads the list.

## Deadlocks that callers must avoid
Both follow from the ticket's rules and are described in the README:
- **Locks:** don't call `reset()` while holding a lock that the handler also takes.
- **Two buses:** if handlers of two different buses reset each other's subscriptions at the same time, they can wait for each other forever.