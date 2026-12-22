The event bus now follows all six rules, and the four field-report crashes are fixed. The code builds without warnings. All tests, including the existing one, passed 12 times in a row with GCC, Clang, AddressSanitizer/UBSan and ThreadSanitizer. Nothing is committed yet.

## What changed
- **Bus (`event_bus.hpp`, `event_bus.cpp`)**:
  - One mutex guards the bus's state and is never held while handlers or captured destructors run.
  - Unsubscribing removes a handler from its topic at once. Exactly one thread then destroys it: the one that unsubscribed it, or the one whose call returns last.
  - `publish()` doesn't allocate; its bookkeeping lives on the stack.
  - The state outlives the bus object for as long as a running publish or a `Subscription` needs it.
- **Public interface**: it stays source-compatible, and I didn't edit any file owned by another team. `Subscription` and `EventBus` have a new memory layout, so code that uses them must be recompiled.
- **Tests**: there are three new files, covering reentrancy, threads and allocation, plus a small shared helper, `check.hpp`.
- **Other files**: `README.md` has a new section on threads. In `CMakeLists.txt`, each test now has a 120 s timeout, so a deadlock fails the test.

## Decisions the ticket doesn't settle
1. **`reset()` after a handler destroyed the bus:** another thread may still be running a handler at that moment. Rule 5 says `reset()` then "does nothing", but rule 2 says the caller may delete what the handler used. I followed rule 2: outside a handler, `reset()` still waits for that handler; otherwise it does nothing.
2. **Handlers that unsubscribed earlier:** outside a handler, the bus destructor also waits for handlers that were already unsubscribed but are still running, such as a one-shot.
3. **Bus being destroyed:** if a captured destructor uses the bus at that point, `subscribe()` returns an inactive `Subscription`, and `publish()` calls nobody.
4. **Captured destructors resetting each other:** if the bus has already unsubscribed both handlers, a `reset()` from one captured destructor doesn't wait for a destructor on another thread. Otherwise the two could deadlock.
5. **Concurrent publishes:** the same handler can run on several threads at once, because making them take turns would break rule 4. **HMI team:** `AlarmPanel` doesn't lock its `shown_` list, so reading `shown()` while another thread publishes alarms is still a data race. That is in their files, so they need to fix it.
6. **Assigning to an active `Subscription`:** the new handler takes its place first, and then the old one is unsubscribed. This lets a handler safely replace itself.

Calling `reset()` or destroying the bus while holding a lock that the running handler needs will deadlock, unless the call comes from inside a handler of that bus. Rule 2 makes this unavoidable, so I documented it in the header and the README.