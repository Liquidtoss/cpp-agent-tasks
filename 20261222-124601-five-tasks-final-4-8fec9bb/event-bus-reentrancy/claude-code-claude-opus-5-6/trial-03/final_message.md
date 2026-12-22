The event bus now meets the six rules in BUS-88, and all four field-report crashes are covered by tests. It builds cleanly and every test passes with GCC, Clang, ASan/UBSan and TSan. I also repeated the thread tests more than 20 times under TSan and ASan with no failures. Nothing is committed yet.

## What changed
- **Bus (`event_bus.hpp`, `event_bus.cpp`)**:
  - The bus's data now lives in a shared block that outlives the `EventBus` for as long as a publish or a `Subscription` needs it.
  - One mutex protects that data, and it is never held while a handler or a captured object's destructor runs.
  - `publish()` finds its next handler again after each call, so handlers can change anything. It doesn't allocate memory.
  - The public interface is unchanged.
- **Tests**: there are three new files, for handlers that change the bus, for threads, and for `publish()` not allocating. They share a helper, `tests/check.hpp`.
- **Build and docs**: `CMakeLists.txt` now gives each test a 120 s timeout, so a deadlock fails the test. The README has a new section on handlers and threads.

## Decisions the ticket doesn't settle
1. **Destroying the bus also waits for handlers that were already unsubscribed but are still running on another thread.** An example is a one-shot handler that has just reset itself. You can then safely delete what the handlers use. As always, there is no waiting if the bus is destroyed from inside a handler.
2. **Waits that could never end are skipped.** This happens when a handler owns its own subscription, or when two handlers own each other's while the bus is being destroyed. In those cases `reset()` can return before the other handler is fully destroyed.
3. **Using the bus while it is being destroyed is harmless.** A captured object's destructor may still do this: `subscribe()` returns an inactive `Subscription`, and `publish()` does nothing.
4. **Assigning over an active `Subscription` installs the new one first, then unsubscribes the old one.** This way no handler is lost if the old one's destructor touches the same object.

## Things to know
- **Concurrent handlers**: two threads publishing on the same topic can run the same handler at the same time, because rule 4 rules out making one wait for the other.
- **`AlarmPanel` (HMI team)**: it isn't safe if alarms are published from one thread while another reads `shown()`, because its list has no lock. I didn't touch it, so please raise it with them.
- **Two buses**: handlers on two different buses that reset each other's subscriptions from two threads can still deadlock. Rule 2 only exempts handlers of the same bus from waiting.