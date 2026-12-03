#pragma once

#include <atomic>
#include <cassert>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <queue>
#include <unordered_map>
#include <random> 
#include <thread>

namespace settlement {

struct Trade {
    int buyer;
    int seller;
    std::int64_t amount;
};

struct Account {
    int id;
    std::int64_t balance;
    std::mutex mu;

    // Constructor: mu is implicitly default-initialized
    Account(int account_id, std::int64_t initial_balance)
        : id(account_id), balance(initial_balance) {}
};

// total amount of money must not change

class Ledger {
    public:
        Ledger(int accounts, std::int64_t initial_balance) {
            for (int i = 0; i < accounts; ++i) {
                lookup[i] = (std::make_unique<Account>(i, initial_balance));
            }
        }
        bool settle(const Trade& t) {
            if (t.buyer == t.seller) return false; 
            std::scoped_lock lock(lookup[t.buyer]->mu,lookup[t.seller]->mu); // must used scoped lock to prevent deadlock. 
            // it can safetly lock two mutexes with a deadlock avoidance alogirhtm
            if (lookup.at(t.buyer)->balance < t.amount) return false; 
            lookup.at(t.buyer)->balance -= t.amount;
            lookup.at(t.seller)->balance += t.amount;
            return true;
        }
        std::int64_t total() const {
            std::int64_t res = 0;
            for (const auto& [key, value]: lookup)
                res += value->balance;
            return res;
        }
    private:
        std::unordered_map<int, std::unique_ptr<Account>> lookup; // id, Account
};

struct Counter {
    Counter(int settled_, int rejected_) : settled(settled_), rejected(rejected_) {}
    size_t settled;
    size_t rejected;
};

template<typename T>
class BlockingQueue {
    public:
        BlockingQueue() {
            closed = false;
        }
        
        // producer thread
        void push(T item) {
            std::unique_lock<std::mutex> locker(mu); // use unique_lock as it allows for manual locking/unlocking. we want to unlock before notifying worker
            q.push(item);
            locker.unlock();
            // now wake on waiting worker
            cv.notify_one();
        }

        // worker thread 
        std::optional<T> pop() { // wait for an item; std::nullopt once closed AND empty 
            // wait until the q is not empty, releasing lock while waiting
            std::unique_lock<std::mutex> lock(mu);
            if (closed && q.empty()) return std::nullopt; // data race! (if it was on line 80). 
            cv.wait(lock, [this]{ return !q.empty() || closed; }); // access class members by capturing this. // makes the current thread wait until predicate condition is true
            if (q.empty()) return std::nullopt; // closed
            T item = q.front(); 
            q.pop(); 
            lock.unlock(); 
            return item;
        }
        void close() {
            {
                std::unique_lock<std::mutex> lock(mu); // must lock this
                closed = true;
            }
            cv.notify_all(); // wake up all waiting workers
        }
    private:
        std::queue<T> q;
        std::mutex mu;
        std::condition_variable cv;
        bool closed;
};

// lock free queue (based on dmitry vyukov's bounded mpmc queue)
// each slot has a sequence number:
// seq == pos means slot is empty and a producer can write to it
// seq == pos + 1 means slot has data and a consumer can read it
template<typename T>
class LockFreeQueue {
    public:
        LockFreeQueue(size_t capacity = 1024) : mask(capacity - 1), buffer(std::make_unique<Cell[]>(capacity)) {
            assert((capacity & (capacity - 1)) == 0); // needs to be power of 2 so we can use & mask instead of %
            for (size_t i = 0; i < capacity; ++i) {
                buffer[i].seq.store(i, std::memory_order_relaxed);
            }
        }

        bool try_push(const T& item) {
            size_t pos = tail.load(std::memory_order_relaxed);
            while (true) {
                Cell& cell = buffer[pos & mask];
                size_t seq = cell.seq.load(std::memory_order_acquire);
                intptr_t diff = (intptr_t)seq - (intptr_t)pos;
                if (diff == 0) {
                    // try to claim the slot. if CAS fails pos gets updated to the new tail
                    if (tail.compare_exchange_weak(pos, pos + 1, std::memory_order_relaxed)) {
                        cell.data = item;
                        cell.seq.store(pos + 1, std::memory_order_release); // release so consumer sees data
                        return true;
                    }
                }
                else if (diff < 0) return false; // full
                else pos = tail.load(std::memory_order_relaxed); // another producer took it
            }
        }

        bool try_pop(T& item) {
            size_t pos = head.load(std::memory_order_relaxed);
            while (true) {
                Cell& cell = buffer[pos & mask];
                size_t seq = cell.seq.load(std::memory_order_acquire);
                intptr_t diff = (intptr_t)seq - (intptr_t)(pos + 1);
                if (diff == 0) {
                    if (head.compare_exchange_weak(pos, pos + 1, std::memory_order_relaxed)) {
                        item = cell.data;
                        cell.seq.store(pos + mask + 1, std::memory_order_release); // slot is free for next time around
                        return true;
                    }
                }
                else if (diff < 0) return false; // empty
                else pos = head.load(std::memory_order_relaxed);
            }
        }

        // same push/pop/close as BlockingQueue so producer and consumer can use either
        // no cv here so we just spin + yield
        void push(T item) {
            while (!try_push(item)) std::this_thread::yield();
        }

        std::optional<T> pop() {
            T item;
            while (true) {
                if (try_pop(item)) return item;
                if (closed.load(std::memory_order_acquire)) {
                    // try once more, producers are all done when close() gets called
                    if (try_pop(item)) return item;
                    return std::nullopt;
                }
                std::this_thread::yield();
            }
        }

        void close() {
            closed.store(true, std::memory_order_release);
        }
    private:
        struct Cell {
            std::atomic<size_t> seq;
            T data;
        };
        size_t mask;
        std::unique_ptr<Cell[]> buffer;
        alignas(64) std::atomic<size_t> head{0}; // put on different cache lines to avoid false sharing
        alignas(64) std::atomic<size_t> tail{0};
        std::atomic<bool> closed{false};
};

// utility functions
template<typename Queue>
void producer(unsigned int seed, Queue& q, int trades_per_producer) {
    std::mt19937 engine(seed); 
    std::uniform_int_distribution<int> account_distrib(0,19);
    std::uniform_int_distribution<int> amount_distrib(1,1'000);

    for (int i = 0; i < trades_per_producer; ++i) { // 100,000 random trades for each producer
        int buyer = account_distrib(engine);
        int seller = account_distrib(engine);
        int amount = amount_distrib(engine);
        Trade t{buyer, seller, amount}; 
        q.push(t); 
    }
}

template<typename Queue>
void consumer(Counter& counter, Queue& q, Ledger& l) {
    auto trade = q.pop(); 
    while (trade.has_value()) {
        if (l.settle(trade.value())) counter.settled += 1;
        else counter.rejected += 1; 
        trade = q.pop();
    }
}
} // namespace settlement
