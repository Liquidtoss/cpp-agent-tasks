The three crashes in BUS-88 are fixed, and handlers can now subscribe, reset, publish and destroy the bus while they run. The existing test and the new ones pass with GCC (normal, ASan/UBSan and Release) and with plain Clang; Clang's sanitizer build wouldn't link because its ASan runtime isn't installed here. I also ran 40,000 randomized scenarios under ASan/UBSan against a simple model of your rules, with no failures.

**Changes**
- **Bus state** (`src/event_bus.cpp`): it now lives in a shared block that stays valid if a handler destroys the `EventBus`. `Subscription` holds a weak reference to it, so it can safely outlive the bus.
- **Handler lists:** each topic uses a linked list, so adding handlers doesn't disturb a publish in progress. An unsubscribed handler is skipped at once. It is destroyed immediately, or when its last running call returns.
- **Public interface:** names, parameters and return types are unchanged, and I edited no other team's files. Private members changed, so code using the header needs a rebuild.
- **Tests:** `tests/test_bus_reentrancy.cpp` covers the new behavior, and `tests/test_bus_allocation.cpp` checks that `publish()` doesn't allocate.

**Decisions the ticket doesn't settle**
1. **While `~EventBus` is running**, `active()` is already `false` and `subscriber_count()` is 0. `publish()` does nothing, and `subscribe()` discards the handler and returns an inactive `Subscription`.
2. **`reset()` during `~EventBus`** still destroys that handler before returning, so a handler's destructor can rely on it.
3. **Move-assigning a `Subscription`** now installs the new one before unsubscribing the old one. This is needed because destroying the old handler may destroy the `Subscription` itself.
4. **Memory cleanup:** a removed handler's list entry is freed only once no publish on that topic is running. So `publish()` never allocates, but it can free memory inside the control loop.
5. **Exceptions in destructors:** if a handler's captured state publishes from its destructor, it must catch exceptions there. One that escapes a destructor terminates the program, and the bus can't prevent that.
6. **Constructing an `EventBus`** now allocates, so it can throw `std::bad_alloc`.
7. **Includes:** the header still includes `<map>` and `<vector>`, which it no longer needs itself, in case other teams' code relies on them.

Nothing is committed.