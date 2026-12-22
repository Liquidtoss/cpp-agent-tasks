BUS-88 is fixed: handlers can now subscribe, reset any subscription, publish to any depth, and destroy the bus while they run. The code builds without warnings, and the existing test and the new one pass, both normally and with `BUS_SANITIZE=ON`.

## Changes
- **How publishing works (`src/event_bus.cpp`, `include/bus/event_bus.hpp`):**
  - The bus now keeps track of the publishes in progress, using records on the stack.
  - `reset()` removes the handler at once and moves any publish that was about to call it on to the next handler.
  - A handler that is running when it's removed is destroyed when its last call ends, including when it throws.
  - Each publish skips handlers added after it started.
- **Destroying the bus:** every publish in progress is told to stop, then all handlers that aren't running are destroyed.
- **Outliving the bus:** a `Subscription` no longer points directly at the bus, so it can safely outlive it.
- **Conventions:** `publish()` doesn't allocate heap memory, which a test checks with 100 nested publishes. There are no locks, the public interface is unchanged, and I didn't edit any file owned by another team.
- **Tests (`tests/test_bus_reentrancy.cpp`):** these cover all seven rules and the three field reports. They also cover handlers that own subscriptions, captured objects whose destructors call the bus, and exceptions during nested publishes.

## Decisions the ticket doesn't settle
1. **Using the bus while it's being destroyed:** a captured object's destructor may still call the bus at that point. `publish()` then does nothing, and `subscribe()` returns an inactive `Subscription`. `reset()` works as usual.
2. **When `active()` turns false during bus destruction:** handlers are removed one at a time, so a subscription stays active until its turn. All are inactive by the time the destructor returns.
3. **The event is copied:** `publish()` copies the event at the start, so a handler may destroy the object it came from. If the caller's event changes during the publish, later handlers don't see the change.
4. **Assigning to an active `Subscription`:** it takes over the new handler first, then unsubscribes the old one. This is safe even if destroying the old handler destroys the `Subscription` itself.
5. **Unlimited recursion isn't prevented:** a handler that always publishes on its own topic will still overflow the stack.
6. **`<vector>` is still included in the public header:** the bus no longer needs it, but other teams' code might rely on getting it from there.