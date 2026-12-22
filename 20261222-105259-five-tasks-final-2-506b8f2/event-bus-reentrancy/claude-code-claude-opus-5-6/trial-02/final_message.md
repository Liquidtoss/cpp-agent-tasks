The event bus now follows all six rules, so the four field reports should be fixed. All existing and new tests pass 8 times in a row in the normal, ASan/UBSan and TSan builds. I haven't committed anything.

**The HMI team needs to act on `AlarmPanel`.** The bus can't make it thread-safe. Its handler appends to `shown_` with no lock, so there is a data race if:
- alarms are published on one thread while the HMI reads `shown()` on another, or
- two threads publish alarms at the same time.

I didn't change it, because that team owns the file.

## Changes
- **Bus (`event_bus.hpp`, `event_bus.cpp`)**:
  - The bus's state now stays alive until the last subscription and running publish are finished with it.
  - No lock is held while a handler or a captured object's destructor runs.
  - `publish()` tracks its calls on the stack, so it allocates nothing.
  - The public interface is unchanged.
- **Tests**: `test_bus_reentrancy.cpp` covers single-thread cases and the no-allocation rule. `test_bus_threads.cpp` covers waiting, destruction and a stress run.
- **Build and docs**: each test now has a 120 s timeout, so a deadlock fails instead of hanging. The README has a short section on threads.

## Decisions the ticket doesn't settle
1. **Same handler on two threads:** two simultaneous publishes can run the same handler at the same time. Rule 4 rules out making one wait, so handlers must protect their own data.
2. **Bus destructor and one-shot handlers:** outside a handler, it also waits for handlers that were already unsubscribed but are still running. The caller can then safely delete what they use.
3. **Circular waits:** sometimes two threads are destroying handlers and each needs the other to finish first. One example is two handlers that own each other's subscription when the bus is destroyed. One of them then returns early instead of deadlocking, and if the bus destructor is part of the circle, it is the one that returns early.
4. **Captured destructors:** code there counts as "running a handler" only if a handler of this bus is also running further up that thread's stack. Otherwise its `reset()` waits, as rule 2 says.
5. **Using a bus that is being destroyed:** if a captured object's destructor does this, `subscribe()` returns an inactive `Subscription` and `publish()` calls nothing.
6. **Assigning over an active `Subscription`:** it takes the new handler before destroying the old one, as `unique_ptr` does.

Callers must not hold a lock that a handler needs while they reset its subscription or destroy the bus, because those calls can now wait. This is in the README and the header.