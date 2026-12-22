BUS-88 is done, and all four field reports are addressed. The code builds, and the existing test and the new ones passed 100 runs each in the normal, AddressSanitizer/UBSan and ThreadSanitizer builds. I haven't committed anything.

**Changes**
- **Lifetime:** publishes and `Subscription`s now share the bus's internal state, so destroying the bus from a handler, or before its subscriptions, is safe.
- **One-shot and cross-handler unsubscribe:** a handler is checked just before each call. A running one is destroyed only after its last call returns.
- **Threads:** a mutex protects the bookkeeping. It is never held while a handler or a captured object's destructor runs.
- **Allocation:** `publish()` walks the live handler list instead of copying it, so it doesn't allocate.
- **Interface:** the public names and signatures are unchanged, and I edited no other team's files. The new tests are `test_bus_reentrancy.cpp`, `test_bus_threads.cpp` and `test_bus_alloc.cpp`, with a shared `check.hpp`.

**Decisions the ticket doesn't settle**
1. **Bus destructor:** outside a handler, it also waits for handlers that another handler had already reset but that are still running.
2. **Reset after the bus is gone:** if a handler destroyed the bus while another thread was still running a handler, resetting that handler's `Subscription` from outside a handler waits for it. Rule 5 says `reset()` "does nothing" here, but returning early would let you delete objects still in use (rule 2).
3. **Concurrent calls:** the same handler can run on several threads at once, because serializing calls would mean waiting (rule 4).
4. **Subscribing during bus destruction:** a captured destructor that does this gets an inactive `Subscription`, and the new handler is destroyed.
5. **`active()`:** it turns `false` as soon as the handler is unsubscribed, even if that handler is still running.

**Things to check**
- **`AlarmPanel` is still not thread-safe (HMI team):** its handler appends to `shown_` with no lock, while `shown()` returns a reference to it. If the camera thread publishes an alarm while the HMI reads, or two threads publish alarms at once, that is a data race. The bus can't fix it, so please pass it to them.
- **Control loop timing:** `publish()` now takes a mutex before and after each handler. It's held briefly, but `std::mutex` doesn't protect against priority inversion, so measure this if the 1 kHz thread runs at real-time priority.
- **Where destructors run:** captured objects can now be destroyed on whichever thread finishes the last call, including the control loop, so slow destructors will cost time there.
- **Deadlocks still possible:** calling `reset()` outside a handler while holding a lock that the handler needs will hang. So can unusual setups where captured destructors on two threads each end up waiting for the other.