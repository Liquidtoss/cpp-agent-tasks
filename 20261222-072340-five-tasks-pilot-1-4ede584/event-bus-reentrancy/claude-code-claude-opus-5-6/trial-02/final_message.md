I've rewritten the event bus internals so handlers can subscribe, reset, publish or destroy the bus while they run. All three field crashes are fixed. Both test programs pass with g++ and clang++, and with g++ under AddressSanitizer and UndefinedBehaviorSanitizer. I couldn't run the clang sanitizer build because its runtime libraries aren't installed here.

## Changes
- **Structure (`event_bus.hpp`, `event_bus.cpp`):** each handler now has its own node in a priority-ordered list per topic, instead of living in a vector that can move.
    - A publish holds on to only the node it is running. That node remembers whether its bus still exists, so the bus or the `Subscription` can disappear mid-call.
    - Unsubscribing takes effect immediately and destroys the handler at once, or after its last running call returns, including when that call throws.
    - New handlers are skipped by any publish that started before they were added.
- **Constraints:** `publish()` still allocates nothing. The public interface is source-compatible, and I didn't touch any files owned by other teams.
- **Tests (`tests/test_bus_reentrancy.cpp`):** 16 new scenarios cover all seven rules. They include handlers whose destructors call back into the bus, and an allocation count over 501 nested publishes.

## Decisions the ticket doesn't settle
1. **Using a bus while it is being destroyed:** a captured object's destructor may still call it. `publish()` then does nothing, and `subscribe()` returns an inactive `Subscription`. `reset()` works normally.
2. **Bus destroyed by a handler's destructor:** this is as safe as a running handler doing it, whether it's triggered by `reset()` or at the end of a call.
3. **The event is copied:** `publish()` makes a 16-byte copy on the stack. A handler can then destroy the object holding the original event, such as the recipe screen, without later handlers reading freed memory.
4. **Assigning over an active `Subscription`:** the new subscription is put in place before the old handler is unsubscribed and destroyed. This keeps `sub = bus.subscribe(...)` safe inside that same handler.
5. **Empty handlers:** publishing to an empty `std::function` still throws `std::bad_function_call`, as before.

Two limits remain. Rule 7 can't help if a handler throws out of a `publish()` made inside a destructor, because C++ ends the program unless that destructor catches it. Recursion depth is limited only by the thread's stack.

I haven't committed anything.