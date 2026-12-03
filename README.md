# Trade Settlement

A C++ multithreading exercise where producer threads generate random trades, consumer threads settle them against a shared ledger of accounts (one mutex each), and the trades pass through one of two concurrent queues:

- **`BlockingQueue`**: mutex + condition variable.
- **`LockFreeQueue`**: bounded MPMC ring buffer (Vyukov's design).

The invariant: however the threads interleave, the total balance never changes. Code is in [settlement.hpp](settlement.hpp).

## Build and run

Requires CMake 3.15+ and a C++23 compiler.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/trade_settlement   # runs both queues; Total must be 20,000,000
./build/testing            # unit tests
```

For ThreadSanitizer, configure with `-DENABLE_TSAN=ON` (applies to `trade_settlement` only).

> **macOS:** don't run `ctest` in the build directory. Its `Testing/` folder clashes with the `testing` executable on case-insensitive filesystems.

## Bugs fixed

1. **Deadlock from two `lock_guard`s in `settle()`**: two threads locking the same pair of accounts in opposite order wait on each other forever. Fix: one `std::scoped_lock` for both mutexes.
2. **Self-deadlock when `buyer == seller`**: `scoped_lock` was given the same mutex twice. Fix: reject the trade before locking.
3. **Lost shutdown in `BlockingQueue::close()`**: setting `closed` without the mutex let a consumer miss `notify_all()` and sleep forever. Fix: set `closed` under the mutex, then notify.
