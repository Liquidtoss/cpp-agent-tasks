The event bus now follows all nine rules in the ticket. It builds with g++ and clang++, and the existing and new tests pass, including under AddressSanitizer/UBSan and ThreadSanitizer. Repeated runs of the thread tests showed no failures. I didn't touch any files owned by other teams, and nothing is committed.

## What changed
- **`src/event_bus.cpp`, `include/bus/event_bus.hpp`:**
  - The bus's state now lives in an internal object that running publishes and `Subscription`s keep alive, so a handler can destroy the bus safely.
  - One mutex guards the bookkeeping, and it is never held while a handler runs or is destroyed.
  - `publish()` doesn't allocate, and waiting threads sleep rather than poll.
  - The public interface is source-compatible, but the class layout changed, so everything using the header must be recompiled.
- **Tests:** there are three new test files, for re-entrancy, threads and allocation, plus a small helper, `tests/check.hpp`.
- **`README.md`:** a short section covers using the bus from handlers and threads.

## Decisions the ticket doesn't settle
1. **Resetting while the bus is being destroyed** still waits for a running handler. Once the destructor has returned, `reset()` does nothing, even if a handler is still running on another thread.
2. **Handlers that own each other's subscriptions** would wait for each other forever when the bus is destroyed. The bus detects this, and one of them skips the wait; by then their calls have already returned.
3. **A handler that destroys the bus** doesn't wait for running handlers, but it does wait for ones another thread is already destroying. It skips that wait if it would deadlock.
4. **While the bus is being destroyed**, `subscribe()` returns an inactive `Subscription`, `publish()` calls nobody and `subscriber_count()` is 0.
5. **Assigning to a `Subscription`** stores the new one before resetting the old one, because destroying the old handler may delete either object.
6. **`publish()` copies the event**, so a handler may delete the original.

## Remaining risks for callers
- **Two buses:** if handlers of two different buses reset each other's subscriptions while both run, they deadlock. This follows from rule 5.
- **Locks:** calling `reset()` or destroying the bus while holding a lock that a running handler needs also deadlocks.
- **`AlarmPanel`:** it changes its list of shown alarms without a lock. If alarms are published on one thread while the HMI reads `shown()` on another, that is still a data race. The bus can't fix this, so the HMI team should look at it.