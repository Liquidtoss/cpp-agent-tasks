The event bus now meets all six rules in BUS-88, and the four crashes from the field reports are fixed. All tests pass, including the existing one:
- **GCC:** they pass in the normal, AddressSanitizer/UBSan and ThreadSanitizer builds.
- **Clang:** they pass in a normal build. The ThreadSanitizer runtime for Clang isn't installed here.
- **Repeat runs:** I ran the threading test 25 more times under each GCC sanitizer build with no failures.

Nothing is committed.

## Changes
- **`event_bus.hpp`, `event_bus.cpp`:** The bus's data now lives in a shared object that subscriptions and running publishes keep alive, so either can outlive the bus. One mutex protects it, and it is never held while a handler or a captured object's destructor runs.
- **`publish()`:** It finds its place again after every handler, so handlers can be added or removed at any point. It doesn't allocate heap memory.
- **Compatibility:** The public interface is unchanged. I kept the header's old standard includes in case other teams' code relies on them. I didn't touch any files owned by other teams.
- **Tests:** There are three new tests, for reentrancy, threads and allocation, plus a small shared `check.hpp`.
- **`README.md`, `CMakeLists.txt`:** I added a short README section on threads, and a 120 s test timeout so a deadlock shows up as a failure.

## Decisions the ticket doesn't settle
1. **Same handler on two threads:** if two threads publish on one topic, they can run the same handler at the same time. Rule 4 rules out making one wait, so handlers must protect their own data. `AlarmPanel` doesn't, so the HMI team should know if alarms can come from several threads.
2. **Who destroys a running handler:** the thread that finishes its last call always does, even when another thread is waiting in `reset()`. Captured objects can therefore be destroyed on the control-loop thread.
3. **Destroying the bus:** from a thread that isn't running a handler, this also waits for handlers that were unsubscribed earlier but are still running.
4. **`reset()` after the bus is gone:** if a handler destroyed the bus and another handler is still running, `reset()` on the running one still waits for it, unless called from a handler. "Does nothing" could also mean returning at once, but then the caller could delete data that is still in use.
5. **Subscribing while the bus is being destroyed:** this is possible from a captured object's destructor. It returns an inactive `Subscription`, and the handler is dropped.
6. **Assigning over an active `Subscription`:** the new subscription is put in place before the old handler is unsubscribed and destroyed.

**Possible deadlock:** `reset()` and destroying the bus can now wait, so don't call them while holding a lock that the handler needs. The README says this too.