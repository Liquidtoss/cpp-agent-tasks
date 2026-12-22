The event bus now follows all six rules, and all four field-report crashes are fixed. The existing test and the new ones pass with GCC, with Clang, and with GCC under both sanitizer builds (ASan/UBSan and TSan). I ran each test five times in each build. Nothing is committed.

## What changed
- **Shared state** (`src/event_bus.cpp`, `include/bus/event_bus.hpp`): the bus, its `Subscription`s and every running publish now share one internal state, so a publish can safely outlive the bus. One mutex guards it, and it is never held while a handler or a captured object's destructor runs.
- **Destroying handlers:** a handler is destroyed exactly once, by the first thread to find it unsubscribed and not running. `reset()` waits on a condition variable, so nothing spins or polls.
- **No allocation in `publish()`:** running calls are tracked on the publishing thread's stack.
- **Compatibility:** the public interface is source-compatible, and I didn't touch any file owned by another team.
- **Tests and docs:** there are new tests for reentrancy, threads and allocation, plus a shared `tests/check.hpp`. I also added a short threading note to the README.

## Decisions the ticket doesn't settle
1. **Second `reset()` on the same `Subscription`:** a `reset()` inside a handler can return while the target is still running. A later `reset()` or destructor of that `Subscription`, outside any handler, then waits for it. Otherwise, destroying a screen after its one-shot had reset itself could still crash.
2. **`reset()` after the bus is gone:** it also waits in the rare case where the bus was destroyed inside a handler and this `Subscription`'s handler is still running. I put rule 2 ahead of "does nothing" here.
3. **Bus destructor:** outside a handler, it also waits for handlers that were already unsubscribed but are still running.
4. **Captured destructors:** they don't count as "running a handler", so a `reset()` inside one can wait, unless a handler is also running on that thread. It never waits for a handler its own thread is destroying.
5. **Subscribing while the bus is being destroyed:** this returns an inactive `Subscription`.
6. **Move-assigning a new subscription:** the `Subscription` then covers only the new handler. If a handler replaces its own subscription this way, destroying that `Subscription` later doesn't wait for the old handler.
7. **Event copy:** `publish()` copies the event, so a handler may destroy the object it came from.

## For callers to know
- **Concurrent handlers:** if two threads publish on the same topic, the same handler can run on both at once, because rule 4 forbids waiting. `AlarmPanel` doesn't protect its list of shown alarms, so it isn't safe if alarms come from several threads or if `shown()` is read during a publish. The HMI team should check this.
- **Locks around `reset()`:** don't call `reset()` or destroy the bus while holding a lock that the handler also takes, because it can deadlock. The header says this for `reset()`.