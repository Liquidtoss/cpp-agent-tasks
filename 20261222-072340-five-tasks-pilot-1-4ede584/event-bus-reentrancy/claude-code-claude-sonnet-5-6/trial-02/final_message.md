BUS-88 is fixed: handlers can now subscribe, reset, publish and destroy the bus while they run. The existing test and the new ones pass with g++ (normal and ASan/UBSan builds) and with clang++. I didn't edit any other team's files, and nothing is committed.

**The three crashes**
- **One-shot reset and unsubscribed-but-still-called:** `publish()` was iterating a vector that handlers could change under it. Each topic is now a list, and a handler that is running stays in place until its last call returns.
- **Bus destroyed by its own handler:** the bus's state is now shared with any publish in progress, so that publish can finish safely. A `Subscription` holds a weak reference to it, so it can safely outlive the bus.

**Changes**
- `src/event_bus.cpp` holds the new logic. In `include/bus/event_bus.hpp`, the public signatures are unchanged; I changed private members, added an explicit constructor and destructor, and updated comments.
- `tests/test_bus_reentrancy.cpp` covers the behaviour in your list.
- `tests/test_bus_allocation.cpp` checks that `publish()` doesn't allocate, including with nested publishes.

**Decisions the ticket doesn't settle**
1. **While the bus is being destroyed**, handler destructors can still call it, but nothing happens: `publish()` calls nothing, `subscribe()` returns an inactive `Subscription`, `active()` is `false` and `subscriber_count()` is 0. `reset()` does nothing there, and the destructor destroys that handler itself before it returns.
2. **Destruction order** of the remaining handlers when the bus is destroyed is unspecified.
3. **Move-assigning a `Subscription`** puts the new subscription in place before the old handler is destroyed, so that handler's destructor sees the new one.
4. **Exceptions:** if a handler unsubscribes itself and then throws, it is destroyed while the exception propagates. So handler destructors must not let exceptions escape.
5. **Costs:**
   - `subscriber_count()` now takes time proportional to the number of handlers on the topic.
   - Constructing an `EventBus` now allocates memory.
   - Walking a list may be a little slower than a vector in the 1 kHz loop; I didn't measure it.
6. **Rebuild needed:** the code is source-compatible, but the size and layout of both classes changed, so everything that includes the header must be recompiled.