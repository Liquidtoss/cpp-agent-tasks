The bus is now safe for handlers that change it and for use from several threads, which covers all four field reports. The public interface is unchanged and I edited no other team's files. The build and all tests pass, including under ASan/UBSan and ThreadSanitizer, and the re-entrancy and threading tests also passed 100 repeated runs in each of those builds.

**Changes**
- **Shared state** (`src/event_bus.cpp`): publishes and subscriptions keep it alive, so a handler can destroy the bus while it is publishing.
- **Handler lifetime:** each handler is tracked until it is actually destroyed, including after it has been unsubscribed. This is what lets `reset()` and `~EventBus` wait, or hand the destruction to the last running call.
- **Locking:** the lock is never held while a handler or a captured object's destructor runs.
- **Allocation:** `publish()` allocates nothing.
- **Tests:** I added `test_bus_reentrancy.cpp`, `test_bus_threads.cpp` and `test_bus_no_alloc.cpp`. The "it waits" checks confirm that a call hasn't returned after 50 ms.

**For the HMI team**
`AlarmPanel::shown_` has no lock. With the camera publishing from its own thread, the handler can add to it while the HMI thread reads `shown()`. The bus can't fix that, and I didn't edit their files.

**Decisions the ticket doesn't settle**
1. **A later `reset()` can still wait.** This applies after the bus was destroyed, or after a `reset()` inside a handler that couldn't wait. Calling it again outside a handler waits until the old handler is gone, so it is then safe to delete what the handler used. The ticket says `reset()` "does nothing" on a dead bus; it changes nothing there, but it can block.
2. **Self-reset during destruction:** if a captured object's destructor resets its own handler's subscription, the call returns at once, because waiting would deadlock.
3. **Subscribing while the bus is being destroyed** returns an inactive `Subscription` and discards the handler.
4. **Move assignment** installs the new subscription before destroying the old handler, as `std::unique_ptr` does.

**Limits to know about**
- **Assigning over a subscription inside a handler** (`sub = bus.subscribe(...)`) doesn't wait, and `sub` then forgets the old handler. If that handler is still running on another thread, a later `sub.reset()` won't wait for it. If your one-shot handlers re-subscribe like this and their owners are deleted from another thread, this needs fixing.
- **Possible deadlock:** if two captured objects' destructors, running on different threads, each reset the other's subscription, both wait forever. The waiting rules in the ticket make this unavoidable.
- **Concurrent calls:** one handler can run on several threads at once. The bus doesn't serialize calls.
- **Control loop timing:** `publish()` now locks a mutex before and after each handler, and does a lookup in an ordered map to find the next one. I didn't measure the cost against your 1 kHz budget, and a plain `std::mutex` doesn't protect against priority inversion.