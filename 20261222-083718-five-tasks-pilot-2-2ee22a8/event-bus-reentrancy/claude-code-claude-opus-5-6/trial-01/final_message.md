The event bus now follows all nine rules in the ticket, which covers the four field reports. The one exception is a rare case where two of the rules contradict each other (first item under "Decisions for you to check").

All tests pass, including `test_bus_basic`, with GCC, Clang, ASan/UBSan and TSan. I also ran the threaded test 100 times in each of the four builds with no failures. Nothing is committed.

## What changed
- **Bus state (`event_bus.hpp`, `event_bus.cpp`):** it now lives in a shared object that outlives the `EventBus` when a publish or a `Subscription` still needs it. The public interface is unchanged.
- **Locking:** one mutex protects the bookkeeping and is never held while a handler runs or is destroyed. Waiting uses a condition variable, with no polling.
- **Publishing:** each publish skips handlers added after it started, and a removed handler is destroyed when its last running call returns. `publish()` allocates nothing.
- **Tests:** there are new tests for reentrancy, threads (including a stress test) and allocation, plus a small helper, `tests/check.hpp`.
- **README:** a new section gives the rules for handlers and threads.

## Trap for handler authors
On a thread that is running a handler of the same bus, `reset()` doesn't wait, so the handler may still be running elsewhere. This also applies to a handler whose `Subscription` is owned by another handler. Such handlers should own what they use, for example through a `shared_ptr`. My first stress test made this mistake and crashed; I fixed the test and added the warning to the README.

## Decisions for you to check
- **Possible deadlock:** suppose destroying handler Z destroys the bus, while another thread is destroying handler Y, whose destructor resets Z's subscription. Rule 5 makes that thread wait for Z, and rule 7 makes the bus destructor wait for Y, so both hang. I followed the rules as written.
- **Bus destroyed inside a handler:** the destructor never waits there, even for a handler that another thread is destroying at that moment.
- **Bus destroyed while a handler is being destroyed:** if a handler's own destructor destroys the bus, the bus waits for all other handlers but not for that one.
- **Using the bus during its destructor:** it behaves as empty. `publish()` does nothing, and `subscribe()` returns an inactive `Subscription`.
- **When a call counts as started:** it starts once the bus has picked the handler. A `reset()` that doesn't wait can therefore return just before another thread enters the handler's first line.
- **Move-assigning a `Subscription`:** the new subscription is taken over first, then the old handler is unsubscribed. This is safe even if the old handler owns that `Subscription`.
- **Old includes kept:** the header still includes `<map>` and `<vector>`, in case other teams' code relies on them.