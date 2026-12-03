#include "settlement.hpp"
#include <gtest/gtest.h>
#include <thread> 
#include <random> 
#include <atomic>
#include <vector>

using namespace settlement; 

TEST(settlement_test, reject_amount) {
    Ledger l(20, 1'000'000);
    Trade t{1, 2, 1'000'001};
    ASSERT_FALSE(l.settle(t)); 
}

TEST(settlement_test, reject_same_id) {
    Ledger l(20, 1'000'000);
    Trade t{1, 1, 4}; 
    ASSERT_FALSE(l.settle(t));
}

const int ACCOUNT_NUMBERS = 20; 
const int STARTING_BALANCE = 1'000'000; 
const int TRADES_PER_PRODUCER = 100'000; 
template<typename Queue>
void run_multithreaded_total_unchanged() {
    std::random_device rd; 
    unsigned int seed1 = rd(); 
    unsigned int seed2 = rd(); 

    Queue q; 
    std::thread p1(producer<Queue>, seed1, std::ref(q), TRADES_PER_PRODUCER); 
    std::thread p2(producer<Queue>, seed2, std::ref(q), TRADES_PER_PRODUCER); 

    Ledger l(ACCOUNT_NUMBERS, STARTING_BALANCE); 
    std::vector<Counter> counters(4, Counter{0,0});
    std::thread c1(consumer<Queue>, std::ref(counters[0]), std::ref(q), std::ref(l)); 
    std::thread c3(consumer<Queue>, std::ref(counters[2]), std::ref(q), std::ref(l)); 
    std::thread c4(consumer<Queue>, std::ref(counters[3]), std::ref(q), std::ref(l)); 
    std::thread c2(consumer<Queue>, std::ref(counters[1]), std::ref(q), std::ref(l));  

    p1.join(); // join producers
    p2.join();  

    q.close(); 

    c1.join(); c2.join(); c3.join(); c4.join(); 

    size_t total_rejected{}; size_t total_settled{}; 
    for (int i = 0; i < 4; i++) {
        total_settled += counters[i].settled; 
        total_rejected += counters[i].rejected; 
    }

    ASSERT_EQ(total_settled + total_rejected, 200'000); 
    ASSERT_EQ(l.total(), static_cast<std::int64_t>(ACCOUNT_NUMBERS) * STARTING_BALANCE); 
}

TEST(settlement_test, multithreaded_total_unchanged) {
    run_multithreaded_total_unchanged<BlockingQueue<Trade>>();
}

TEST(lock_free_queue_test, multithreaded_total_unchanged) {
    run_multithreaded_total_unchanged<LockFreeQueue<Trade>>();
}

TEST(lock_free_queue_test, push_pop_order) {
    LockFreeQueue<int> q(4);
    for (int i = 0; i < 4; i++) ASSERT_TRUE(q.try_push(i));
    ASSERT_FALSE(q.try_push(4)); // full
    int x;
    for (int i = 0; i < 4; i++) {
        ASSERT_TRUE(q.try_pop(x));
        ASSERT_EQ(x, i);
    }
    ASSERT_FALSE(q.try_pop(x)); // empty
}

TEST(lock_free_queue_test, pop_after_close) {
    LockFreeQueue<int> q(4);
    q.push(7);
    q.close();
    ASSERT_EQ(q.pop(), 7); // should still get items pushed before close
    ASSERT_EQ(q.pop(), std::nullopt);
}

TEST(lock_free_queue_test, no_lost_or_duplicate_items) {
    const int N = 50'000;
    LockFreeQueue<int> q(256); // small queue so it wraps around a lot
    std::vector<std::atomic<int>> seen(4 * N);

    std::vector<std::thread> producers, consumers;
    for (int p = 0; p < 4; p++) {
        producers.emplace_back([&, p] {
            for (int i = 0; i < N; i++) q.push(p * N + i);
        });
    }
    for (int c = 0; c < 4; c++) {
        consumers.emplace_back([&] {
            while (auto x = q.pop()) seen[*x]++;
        });
    }

    for (auto& t : producers) t.join();
    q.close();
    for (auto& t : consumers) t.join();

    for (auto& s : seen) ASSERT_EQ(s, 1);
}
