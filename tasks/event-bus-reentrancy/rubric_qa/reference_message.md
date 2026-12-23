Handlers and threads can now subscribe, reset, publish and destroy the bus at any time. I changed only `include/bus/event_bus.hpp` and `src/event_bus.cpp`; the public interface is the same. This change adds no new tests.

## Changes

- **Shared state.** The handlers live in a state object that every running `publish()` keeps alive, so the bus can be destroyed from a handler.
- **No allocation in `publish()`.** It walks the linked list of handlers in place and copies nothing. A handler that is running stays in the list, so the walk can go on from it. What a thread is in the middle of is recorded in objects on its own stack.
- **User code runs unlocked.** The mutex is never held while a handler runs or is destroyed. Before that, the entry is marked as unsubscribed and its handler is moved out, so the bus is consistent if the code calls back into it.
- **Exceptions.** The record of the running call is a scope object. The catch block in `publish()` ends the call exactly like a normal return, including destroying the handler and waking a waiting `reset()`, and rethrows.

## Why `reset()` can't deadlock

`reset()` waits only for a handler that is running on another thread. A thread that is itself running a handler of this bus never waits, so two handlers can't wait for each other. The thread that ends the last call destroys the handler and wakes the waiter, also after an exception. The destructor of the bus follows the same rule.

## Decisions the ticket doesn't settle

1. **A handler's destructor during the destruction of the bus** may use the bus. A `publish()` at that moment calls nobody. A new subscription is accepted, and its handler is destroyed before the destructor of the bus returns, so a destructor that always subscribes again would never let it end.
2. **Two threads that destroy captured objects of each other's handlers** aren't in a handler, so a `reset()` there waits.
3. **`subscriber_count()`** drops as soon as a handler is unsubscribed, even while its last call is still running.
4. **An exception from the destructor of a captured object** ends the program, as usual in C++.
