I've reworked `EventBus` and `Subscription` so handlers, captured destructors and any thread can use the bus while it runs, covering all four field reports. The existing test and three new ones passed 15 times in a row in each of four builds: GCC, Clang, address/undefined sanitizers and thread sanitizer. Nothing is committed.

## What changed
- **Shared state:** the bus's data now lives in an object shared by the bus, its `Subscription`s and running publishes. A publish can therefore finish after its bus is gone, and no lock is held while handlers or captured destructors run.
- **`publish()`:** it finds the next handler by its position in the order, so it needs no copy of the handler list and allocates nothing. Handlers added after the publish started are skipped.
- **Unsubscribing:** a handler is destroyed exactly once, either by whoever unsubscribes it or by the thread whose call returns last, even if the handler throws.
- **Tests and docs:** the new tests cover calls back into the bus, threads and allocation. I also updated `README.md`. The public interface is unchanged, and I didn't edit any files owned by other teams.

## Decisions the ticket doesn't settle
1. **One-shot handlers:** if a handler resets its own `Subscription` and is still running, a later `reset()` or the destructor outside a handler waits for it. Otherwise the owner could delete objects still in use. Assigning a new `Subscription` over the old one loses this protection.
2. **Destroying the bus** outside a handler also waits for handlers that were unsubscribed earlier but are still running.
3. **Rules 2 and 5 conflict** if one handler destroys the bus while another is still running on a different thread. I followed rule 5, so `reset()` does nothing and doesn't wait. The owner must make sure the other handler has finished before deleting what it uses.
4. **Captured destructors** don't count as running a handler, so a `reset()` inside one can wait for other threads, but never for the handler being destroyed.
5. **While the bus is being destroyed**, a captured destructor that calls `subscribe()` gets an inactive `Subscription`, and `publish()` does nothing.

## For your callers
- **Deadlock risk:** don't hold a lock that a handler needs while resetting a `Subscription` or destroying the bus. This is now in the README.
- **Concurrent calls:** two threads can publish at once, so the same handler can run on both at the same time.
- **`AlarmPanel` (HMI team):** it isn't thread-safe. Its handler changes the list that `shown()` returns, with no lock. If alarms are published from another thread while the HMI reads that list, it's a data race the bus can't prevent.