The event bus now meets all six rules in BUS-88, and the four crashes from the field reports are covered by tests. The code builds without warnings on GCC and clang. The existing and new tests pass on both compilers, and also with GCC under the address/undefined-behaviour and thread sanitizers. Clang's thread-sanitizer runtime isn't installed here, so that combination wasn't tested. Nothing is committed.

## What changed
- **Bus code** (`event_bus.hpp`, `event_bus.cpp`):
  - The bus's state is now shared with its subscriptions and with any publish in progress, so it can outlive the `EventBus` object.
  - One mutex guards that state, and it is never held while a handler or a captured object's destructor runs.
  - `publish()` steps from one handler to the next without copying a list or allocating memory.
  - The public interface is source-compatible, and no file owned by another team was touched.
- **Tests:** `test_bus_reentrancy.cpp` covers single-threaded cases, including exceptions and the no-allocation rule. `test_bus_threads.cpp` covers waiting, not waiting and a stress run.
- **`README.md`:** there is a new section for people who write handlers.

## Decisions the ticket doesn't settle
1. **Resetting again still waits.** If a one-shot handler resets itself and is still running, a later `reset()` or `~Subscription()` outside a handler waits for it to finish. The same applies after the bus is destroyed, although the ticket says `reset()` then "does nothing". Otherwise the caller could delete objects the handler is still using.
2. **The bus destructor** also waits for handlers that were unsubscribed earlier but are still running.
3. **Replacing a subscription from its own handler** (`sub = bus.subscribe(...)`) means `sub` only stands for the new handler. Resetting it later doesn't wait for the old one.
4. **Circular waits:** if two handlers being destroyed on different threads each reset the other's subscription, neither wait could ever finish. The second `reset()` returns early instead of deadlocking. This only covers handlers of the same bus.
5. **Subscribing while the bus is being destroyed** returns an inactive `Subscription`.
6. **Same handler on two threads:** if two threads publish on one topic, its handlers can run on both at once, because rule 4 rules out making one wait.

## For the HMI team
`AlarmPanel` isn't thread-safe itself. If alarms are published from another thread, its handler changes `shown_` while the HMI may be reading it through `shown()`. The bus can't fix that, so their code needs its own lock.