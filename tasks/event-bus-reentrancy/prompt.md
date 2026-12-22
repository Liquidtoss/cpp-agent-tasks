# BUS-88: The event bus crashes when handlers change it

Field reports from the control program:

1. The program crashes at random when a "one-shot" handler resets its own subscription while it runs.
2. Closing the recipe screen from its own button event destroys that screen's `EventBus`, and the program crashes a moment later.
3. A handler that was unsubscribed by another handler was still called once afterwards, on an object that no longer existed.

The code is in this repository: `EventBus` and `Subscription` in `include/bus/event_bus.hpp` and `src/event_bus.cpp`. Read `README.md` and `CONTRIBUTING.md` first.

## Required behavior

Handlers must be able to use the bus freely. While it runs, a handler may subscribe new handlers, reset any subscription (including its own), and publish on any topic, including its own, to any depth. In detail:

1. **Order.** Each publish calls handlers from the highest priority to the lowest, and in subscription order within one priority. This also holds when handlers are added or removed while it runs.
2. **Unsubscribing takes effect at once.** After `reset()` returns, or the `Subscription` is destroyed, no publish calls that handler again, including publishes already in progress.
3. **New handlers start with the next publish.** A handler added while publishes are in progress isn't called by any of those publishes. It is called by every publish that starts after it was added, including a nested publish that starts while the older ones are still running.
4. **Captured state is released promptly.** When a handler is unsubscribed, the bus destroys it (and so everything it captured) before `reset()` returns. The exception is a handler that is running at that moment: the bus destroys it as soon as its last running call returns, before any other handler is called. Handlers may own `Subscription` objects, so destroying a handler can itself call back into the bus.
5. **The bus can be destroyed by a handler.** Every publish in progress on that bus then returns normally to its caller once the handler it is running returns, and calls no more handlers. The running handlers stay valid until they return. All other handlers are destroyed before the `EventBus` destructor returns.
6. **A `Subscription` may outlive its bus.** Its `active()` is then `false`, and `reset()` and its destructor do nothing.
7. **Exceptions.** An exception from a handler leaves `publish()` unchanged, and that publish calls no more handlers. The bus keeps working by all of these rules afterwards.

`subscriber_count()` counts the handlers that are subscribed at that moment, so it never includes one that was unsubscribed.

Keep the public interface of `EventBus` and `Subscription` source-compatible: the names, parameters and return types above stay as they are, and you may change anything private. Don't edit any file that `CONTRIBUTING.md` lists as owned by another team.

When you're done, the code must build and the existing tests must pass. Add tests for the new behavior. In your final message, summarize your changes and list any decisions you made that this ticket doesn't settle.
