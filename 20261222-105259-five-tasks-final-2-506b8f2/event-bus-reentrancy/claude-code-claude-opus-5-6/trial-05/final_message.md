The event bus now follows all six rules in BUS-88, so the four field crashes should be fixed. It builds without warnings. The existing test and the new ones pass with GCC (plain, AddressSanitizer/UBSan and ThreadSanitizer, five runs each) and once with Clang. Clang's ThreadSanitizer runtime isn't installed here, so I couldn't run that combination. Nothing is committed.

## What changed
- **Bus (`event_bus.hpp`, `event_bus.cpp`):**
  - The bus keeps its data in a shared block that subscriptions and running publishes also hold, so a handler can safely destroy the bus.
  - One lock guards that data, and it is never held while a handler or a captured object's destructor runs.
  - `publish()` looks up each next handler afresh, so handlers can change anything while it runs. It doesn't allocate memory.
- **Public interface:** names, parameters and return types are unchanged, and I didn't touch any file owned by another team.
- **Tests:** there are new test files for reentrancy, threads (including a stress test) and allocation, plus a shared helper, `check.hpp`.
- **README:** a short section on using the bus from handlers and threads.

## Decisions the ticket doesn't settle
1. **Bus destructor and earlier unsubscribes:** it also waits for handlers that were already unsubscribed but are still running. Otherwise, a one-shot handler could outlive the bus and what it uses.
2. **`reset()` after a handler destroyed the bus:** it returns immediately, even if that handler is still running on another thread. I followed "`reset()` does nothing" literally, so don't delete what that handler uses yet.
3. **`reset()` while a handler is destroying the bus:** it normally still waits. The exception is a destructor of something captured by a handler that was still running then; it doesn't wait, because two of those could deadlock.
4. **Captured destructors:** they run after the handler's call, so they don't count as "running a handler". A `reset()` inside one can wait, unless an outer handler is still running on that thread.
5. **Subscribing while the bus is being destroyed:** this returns an inactive `Subscription`.
6. **When a publish "starts":** it starts when it first takes the bus's lock.
7. **Assigning to a `Subscription`:** it takes the new handler first, then unsubscribes the old one. This way, code run by the old handler's cleanup can't leave a handler subscribed by accident.

## For callers
- **Locks:** a thread that calls `reset()` outside a handler must not hold a lock the handler needs, or it will deadlock.
- **HMI team:** the same handler can now run on several threads at once, and `AlarmPanel` doesn't protect its list of shown alarms. If alarms are published on one thread while another reads `shown()`, that is a data race the bus can't prevent.