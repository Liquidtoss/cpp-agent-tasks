The bus now handles all four field reports. All four test programs (the existing one and three new ones) passed 30 repeated runs each in the normal, ASan/UBSan and ThreadSanitizer builds. I haven't committed anything.

**What changed** (`event_bus.hpp`, `event_bus.cpp`)
- **Shared state:** the bus's data now outlives the `EventBus` object while a publish or `Subscription` still needs it, so a handler can destroy the bus (report 2).
- **Publishing:** `publish()` picks one handler at a time under a mutex and calls it unlocked. Removed handlers are skipped, and ones added after the publish started aren't called (reports 3 and 4).
- **Destroying handlers:** a running handler is destroyed only after its last call returns (report 1). No lock is held while handlers or captured destructors run.
- **Allocation:** `publish()` still doesn't allocate, and a new test checks this.
- **Tests and docs:** I added `test_bus_reentrancy.cpp`, `test_bus_threads.cpp` and `test_bus_alloc.cpp`, and updated the header comments and README. The public interface is source-compatible, and no other team's files changed.

**Decisions the ticket doesn't settle**
1. **A later `reset()` still waits.** If a handler thread reset a subscription while the handler was running, a later `reset()` or destructor outside a handler waits for it. This also applies after a handler destroyed the bus, where "`reset()` does nothing" and rule 2 pull apart; I followed rule 2.
2. **Cases where `reset()` or the bus destructor can return before destruction finishes:**
   - On a handler thread, if another thread is already destroying that handler, it doesn't wait.
   - If it is called from that handler's own captured destructor, waiting would deadlock.
3. **Subscribing to a closing bus** returns an inactive `Subscription` and destroys the handler.
4. **Concurrent calls:** one handler can run on several threads at once. The bus doesn't serialize them.
5. **Move assignment** stores the new subscription first, then releases the old one, which may wait.
6. **"Running"** starts when `publish()` picks the handler, a moment before it is actually entered.

**Things to watch**
- **Deadlock risk:** don't call `reset()` or destroy the bus outside a handler while holding a lock that a handler takes.
- **Raw pointers:** a `reset()` from a handler keeps the lambda and its captures alive, but not an object it only points to. Don't delete that object while the handler may still be running on another thread; capture a `shared_ptr` instead.
- **`AlarmPanel` (for the HMI team):** it isn't thread-safe. Reading `shown()` while the camera thread publishes an alarm is a data race, as are two threads publishing alarms at once. Its `push_back` can also allocate inside `publish()`.
- **Control loop timing:** `publish()` now locks a mutex briefly around each handler. I didn't measure the effect on the 1 kHz loop, and the mutex has no priority inheritance.