The event bus now handles handlers that change it and calls from several threads. The public interface is unchanged and no other team's files were edited. All tests pass in the normal, AddressSanitizer/UBSan and ThreadSanitizer builds, and the two sanitizer builds also passed 30 repeated runs.

**One problem remains for the HMI team.** `AlarmPanel`'s handler adds to `shown_` with no lock, and `shown()` reads it with none. Publishes now run in parallel, so two threads publishing alarms, or one reading `shown()` while another publishes, is still a data race. This could be the camera/HMI crash in report 4 if the camera publishes alarms. The bus can't fix it without breaking "threads don't block each other", and the file is theirs.

## Changes
- **Publish** walks the handler list in place, so it doesn't allocate. Handlers added after it started are skipped.
- **Unsubscribe** takes effect immediately. The handler is destroyed once its last running call returns, and `reset()` waits as your rules describe.
- **Locking:** there is one mutex per bus, never held while a handler runs or is destroyed.
- **Bus destruction:** publishes in progress share the bus's internal state, so they can finish safely after the `EventBus` is gone.
- **Tests:** I added tests for reentrancy, threading and no-allocation, plus `tests/check.hpp`. I also gave each test a 120 s timeout in `CMakeLists.txt`, so a deadlock fails instead of hanging.

## Decisions the ticket doesn't settle
1. **Two rules can conflict.** Thread B's `reset()` is destroying a handler, whose destructor waits for a handler running on thread A. That handler then destroys the bus. Rule 5 says B must wait for A, and rule 7 says A's destructor must wait for B, so they would deadlock. In this case only, the bus destructor returns before B has finished destroying the handler.
2. **Rule 8 over rule 5.** Once a handler has destroyed the bus, `reset()` does nothing, even if that handler's subscription is still running on another thread. So `reset()` returning doesn't make it safe to delete what that handler uses.
3. **Destructors that reset each other.** While the bus is being destroyed, `reset()` doesn't wait for a handler that is only being destroyed, not running. This avoids two destructors waiting on each other.
4. **Subscribing during destruction** returns an inactive `Subscription` and discards the handler.

## Things to watch
- **Deadlocks your rules still allow:** handlers on two different buses that reset each other can hang. So can calling `reset()` while holding a lock that the running handler needs.
- **Control loop timing:** `publish()` takes the mutex between handlers, and `subscribe()` allocates while holding it. A low-priority thread could therefore briefly delay the 1 kHz loop. I didn't measure this.