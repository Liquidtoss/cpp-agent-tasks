The event bus now follows all six rules, for handlers and captured destructors that change it as well as for use from several threads. The existing and new tests pass with GCC (plain, ASan/UBSan and TSan) and with Clang (plain). I couldn't run TSan with Clang because its runtime isn't installed here. The threaded test also ran 60 times under TSan with more test processes than CPU cores, with no failures. Nothing is committed.

## What changed
- **`src/event_bus.cpp`, `include/bus/event_bus.hpp`**:
  - **Shared state:** the bus state now lives in an object shared by the bus, its `Subscription`s and every publish in progress, so it can outlive the bus.
  - **Locking:** one mutex guards that state. It is never held while a handler or a captured destructor runs.
  - **Publishing:** `publish()` remembers the last handler it called and looks up the next one from there, so the handler list can change at any point. It allocates no memory.
  - **Move-assignment:** assigning to a `Subscription` is now safe even if destroying the old handler also destroys that `Subscription`.
- **Tests**: there are new files for reentrancy, threads and allocation, plus a small helper header, `tests/check.hpp`.
- **`CMakeLists.txt`**: each test now has a 120-second timeout, so a deadlock fails instead of hanging.
- **`README.md`**: a new section covers threads and callbacks.

The public interface is source-compatible, and I didn't touch any file owned by another team.

## Decisions the ticket doesn't settle
1. **Same handler on several threads:** simultaneous publishes may call the same handler at the same time. Running them one by one would make one publish wait for another's handler, which rule 4 forbids. Handlers must protect their own data, so **the HMI team should check `AlarmPanel`**: its handler and `shown()` use a vector without a lock.
2. **What counts as running a handler:** a destructor of a captured object doesn't count, unless a handler is also running further up the same thread. A `reset()` in such a destructor can therefore wait. Handlers of a different bus don't count either.
3. **Destroying the bus outside a handler:**
   - It first waits for running handlers, then destroys the idle ones, so a running handler can still reset any subscription.
   - It also waits for handlers that were unsubscribed earlier but aren't destroyed yet.
4. **While the bus is being destroyed:** captured destructors can still call it. `subscribe()` returns an inactive `Subscription`, `publish()` calls nothing and `subscriber_count()` is 0.
5. **Event copy:** `publish()` passes handlers a copy of the event, because a handler may destroy the original. `Event` is a small plain struct today; if it ever owned heap memory, copying it could allocate.
6. **Deadlocks callers can still cause:** calling `reset()` outside a handler while holding a lock that the running handler needs will deadlock. That follows from rule 2, and it's documented in the header and README.