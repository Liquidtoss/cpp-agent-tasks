The event bus now follows all six rules, and the four reported crashes are fixed. All tests pass with GCC, including the ASan/UBSan and TSan builds, and with clang. This machine has no ASan library for clang, so I ran clang without sanitizers. I haven't committed anything.

## What changed
- **Bus (`event_bus.hpp`, `event_bus.cpp`):**
  - Subscriptions and running publishes now share the bus's state, so either can outlive the bus.
  - No handler or destructor of a captured object runs while the bus holds its lock.
  - `publish()` doesn't allocate. It finds each next handler by its position in the order, so handlers can change the bus freely.
  - Public names, parameters and return types are the same.
- **Tests:** there are three new files, for calls back into the bus, threads and allocation, plus a small shared helper, `tests/check.hpp`. I broke the deadlock check and the repeated-reset wait on purpose, and the thread test failed both times.
- **Build and docs:** each test now has a 120 s limit in `CMakeLists.txt`, so a deadlock fails instead of hanging. The README has a short section on handlers and threads.

## Decisions the ticket doesn't settle
1. **Resetting again after a reset inside a handler:** that first reset can't wait, so the `Subscription` remembers the handler. A later `reset()` or destructor outside a handler waits for it. The bus destructor also waits for such handlers.
2. **Assigning or moving a `Subscription` inside its running handler:** this gives up the old handler, so later resets of that object don't wait for it.
3. **Handlers that own each other's subscriptions:** if two destructors would wait for each other forever, one returns without waiting. The same applies when a handler owns its own subscription.
4. **Reset after the bus is destroyed:** it does nothing, as rule 5 says. If a handler destroyed the bus, another handler may still be running on another thread, and `reset()` won't wait for it.
5. **Subscribing while the bus is being destroyed:** the handler is dropped and the returned `Subscription` is inactive.
6. **Event copy:** handlers receive a copy of the event, so a handler can safely delete the original.

## What to watch for
- **Handlers can overlap:** two threads publishing on one topic can run the same handler at the same time. `AlarmPanel` doesn't protect its list of shown alarms, so the HMI team should check this if alarms can come from several threads, or are read on a different one.
- **Deadlocks the bus can't prevent:**
  - Calling `reset()` while holding a lock that the handler needs.
  - Handlers of two different buses resetting each other.