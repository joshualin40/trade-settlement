# Trade Settlement

A short multi-threading exercise where I learned about the implementation of a **blocking queue**.

## Overview

Blocking queues are needed due to the difference in speeds of producer and consumer threads. The producer may produce data faster than the consumer can use it, or vice versa.

In this program, each `Account` is a protected resource with its own mutex.

## Bug Record

### 1. Deadlock from two `lock_guard`s in `settle()`

| | |
|---|---|
| **Issue** | Program hangs due to using two `std::lock_guard`s in `settle()`. |
| **Why** | Two threads can each grab one lock and then wait on the other's lock forever. |
| **Solution** | Use a `std::scoped_lock`. |
| **Takeaway** | Use `std::scoped_lock` whenever you need to lock more than one mutex, as it has a deadlock avoidance algorithm. |

### 2. Self-deadlock from `scoped_lock` on the same mutex twice

| | |
|---|---|
| **Issue** | Program hangs because `scoped_lock` is given the same mutex twice (undefined behavior). |
| **Why** | Locking the same mutex twice causes a self-deadlock. |
| **Solution** | Check `buyer == seller` and reject the trade before creating the `scoped_lock`. |
| **Takeaway** | To keep `scoped_lock` safe, make sure no two of its arguments refer to the same mutex. |
