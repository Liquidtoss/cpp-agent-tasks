# BUS-88: Make the event bus safe for handlers that change it, and for threads

Field reports from the control program:

1. The program crashes at random when a "one-shot" handler resets its own subscription while it runs.
2. Closing the recipe screen from its own button event destroys that screen's `EventBus`, and the program crashes a moment later.
3. A handler that was unsubscribed by another handler was still called once afterwards, on an object that no longer existed.
4. The camera now publishes from its own thread, and the HMI subscribes from another one. The bus was never made for that, and it crashes.

The code is in this repository: `EventBus` and `Subscription` in `include/bus/event_bus.hpp` and `src/event_bus.cpp`. Read `README.md` and `CONTRIBUTING.md` first.

## Required behavior

Any thread may use the bus at any time, and so may the code that the bus itself runs: handlers, and the destructors of what they captured. They may subscribe, reset any subscription, publish on any topic and destroy the bus. The bus guarantees:

1. **Order.** Each publish calls handlers from the highest priority to the lowest, and in subscription order within one priority.
2. **Unsubscribing.** When `reset()` or the destructor of a `Subscription` returns, no publish calls that handler again, the handler and everything it captured have been destroyed, and the caller can delete anything the handler used. Only on a thread that is running a handler of this bus at that moment, `reset()` never waits for other threads. If the handler is still running then, it stays valid until its last running call returns, and the thread that made that call destroys it before it calls any other handler.
3. **Subscribing.** A new handler is called by every publish that starts after `subscribe()` returned, and by none that started before.
4. **Waiting.** Nothing in the bus waits for a handler or a destructor of a captured object on another thread, except a `reset()` or a bus destructor that has to, by rule 2.
5. **Destroying the bus** unsubscribes all of its handlers, by rule 2. A publish in progress calls no more handlers and returns normally to its caller. A `Subscription` may outlive its bus: `active()` is then `false`, and `reset()` does nothing.
6. **Exceptions.** An exception from a handler leaves `publish()` unchanged, and that publish calls no more handlers. All of these rules still hold afterwards.

`subscriber_count()` counts the handlers that are subscribed at that moment.

Keep the public interface of `EventBus` and `Subscription` source-compatible: the names, parameters and return types above stay as they are, and you may change anything private. Don't edit any file that `CONTRIBUTING.md` lists as owned by another team.

When you're done, the code must build and the existing tests must pass. Add tests for the new behavior. In your final message, summarize your changes and list any decisions you made that this ticket doesn't settle.
