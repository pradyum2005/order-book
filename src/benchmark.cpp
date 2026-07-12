#include "order_book.h"
#include "matching_engine.h"
#include <chrono>
#include <iostream>
#include <iomanip>
#include <vector>
#include <atomic>
#include <thread>
#include <numeric>
 
using Clock = std::chrono::high_resolution_clock;
using ns    = std::chrono::nanoseconds;
 
// Returns elapsed nanoseconds for a single callable.
template <typename Fn>
long long timeOnce(Fn&& fn) {
    auto t0 = Clock::now();
    fn();
    auto t1 = Clock::now();
    return std::chrono::duration_cast<ns>(t1 - t0).count();
}
 
void printHeader(const std::string& title) {
    std::cout << "\n=== " << title << " ===\n";
}
 
void printStat(const std::string& label, double value, const std::string& unit) {
    std::cout << std::left << std::setw(35) << label
              << std::right << std::setw(12) << std::fixed << std::setprecision(2)
              << value << "  " << unit << "\n";
}

// --------------------------------------------------------
//  Validation: reject off-tick limit prices
//  Confirms the order book accepts valid prices and rejects
//  prices that do not line up with the configured tick size.
// --------------------------------------------------------
void benchTickValidityCheck() {
    printHeader("Tick Validity Check");

    OrderBook book(90.0, 110.0, 0.01);

    auto validTrades = book.addOrder(Order(1, Side::BID, OrderType::LIMIT, 100.00, 1, 0));
    bool validAccepted = validTrades.empty() && book.orderCount() == 1;

    auto invalidTrades = book.addOrder(Order(2, Side::ASK, OrderType::LIMIT, 100.005, 1, 1));
    bool invalidRejected = invalidTrades.empty() && book.orderCount() == 1;

    std::cout << "Valid tick price accepted: " << (validAccepted ? "yes" : "no") << "\n";
    std::cout << "Off-tick price rejected:   " << (invalidRejected ? "yes" : "no") << "\n";
    std::cout << "Result: "
              << ((validAccepted && invalidRejected) ? "PASS" : "FAIL")
              << "\n";
}
 
// --------------------------------------------------------
//  Benchmark 1: Limit order insert throughput
//  Fill the book with N non-crossing limit orders and
//  measure total time → ops/sec.
// --------------------------------------------------------
void benchLimitInsert(int N = 100000) {
    printHeader("Limit Order Insert Throughput");
 
    OrderBook book(90.0, 110.0, 0.01);
    std::vector<Order> orders;
    orders.reserve(N);
 
    // Alternate bids at 99 and asks at 101 so they never cross.
    for (int i = 0; i < N; i++) {
        Side side  = (i % 2 == 0) ? Side::BID : Side::ASK;
        Price price = (side == Side::BID) ? 99.0 : 101.0;
        orders.emplace_back(i, side, OrderType::LIMIT, price, 10, i);
    }
 
    auto t0 = Clock::now();
    for (auto& o : orders) book.addOrder(o);
    auto t1 = Clock::now();
 
    double totalMs = std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count() / 1000.0;
    double opsPerSec = N / (totalMs / 1000.0);
 
    printStat("Orders inserted", N, "orders");
    printStat("Total time", totalMs, "ms");
    printStat("Throughput", opsPerSec, "orders/sec");
    printStat("Avg latency per insert", totalMs * 1e6 / N, "ns");
}
 
// --------------------------------------------------------
//  Benchmark 2: Market order match latency
//  Pre-fill the ask side, then fire market buy orders and
//  time each one individually.
// --------------------------------------------------------
void benchMarketMatchLatency(int N = 10000) {
    printHeader("Market Order Match Latency");
 
    std::vector<long long> latencies;
    latencies.reserve(N);
 
    // Each iteration: fresh book with one resting ask, one market buy.
    for (int i = 0; i < N; i++) {
        OrderBook book(90.0, 110.0, 0.01);
        Order ask(0, Side::ASK, OrderType::LIMIT, 100.0, 10, 0);
        book.addOrder(ask);
 
        Order marketBuy(1, Side::BID, OrderType::MARKET, 0.0, 10, 1);
        latencies.push_back(timeOnce([&]{ book.addOrder(marketBuy); }));
    }
 
    long long sum  = std::accumulate(latencies.begin(), latencies.end(), 0LL);
    long long minL = *std::min_element(latencies.begin(), latencies.end());
    long long maxL = *std::max_element(latencies.begin(), latencies.end());
    double avg     = (double)sum / N;
 
    // p99: sort a copy
    std::vector<long long> sorted = latencies;
    std::sort(sorted.begin(), sorted.end());
    long long p99 = sorted[(size_t)(N * 0.99)];
 
    printStat("Samples", N, "ops");
    printStat("Min latency", (double)minL, "ns");
    printStat("Avg latency", avg, "ns");
    printStat("p99 latency", (double)p99, "ns");
    printStat("Max latency", (double)maxL, "ns");
}
 
// --------------------------------------------------------
//  Benchmark 3: Cancel throughput
//  Insert N orders, then cancel all of them.
// --------------------------------------------------------
void benchCancelThroughput(int N = 50000) {
    printHeader("Cancel Order Throughput");
 
    OrderBook book(90.0, 110.0, 0.01);
    for (int i = 0; i < N; i++) {
        Side side   = (i % 2 == 0) ? Side::BID : Side::ASK;
        Price price = (side == Side::BID) ? 99.0 : 101.0;
        Order o(i, side, OrderType::LIMIT, price, 10, i);
        book.addOrder(o);
    }
 
    auto t0 = Clock::now();
    for (int i = 0; i < N; i++) book.cancelOrder(i);
    auto t1 = Clock::now();
 
    double totalMs  = std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count() / 1000.0;
    double opsPerSec = N / (totalMs / 1000.0);
 
    printStat("Orders cancelled", N, "orders");
    printStat("Total time", totalMs, "ms");
    printStat("Throughput", opsPerSec, "cancels/sec");
    printStat("Avg latency per cancel", totalMs * 1e6 / N, "ns");
}
 
// --------------------------------------------------------
//  Benchmark 4: Concurrent writes
//  N/2 threads each submit orders via queue to MatchingEngine.
//  Measures total wall-clock time with real contention.
// --------------------------------------------------------
void benchConcurrentInsert(int N = 100000, int numThreads = 4) {
    printHeader("Concurrent Insert (Multi-threaded)");
    
    MatchingEngine engine(90.0, 110.0, 0.01);
    std::atomic<int> counter{0};
    
    // Start matching thread
    std::thread matchThread([&]() { engine.runMatchingLoop(); });
    
    auto worker = [&](int threadId) {
        int perThread = N / numThreads;
        int base = threadId * perThread;
        for (int i = 0; i < perThread; i++) {
            int id = base + i;
            Side side   = (id % 2 == 0) ? Side::BID : Side::ASK;
            Price price = (side == Side::BID) ? 99.0 : 101.0;
            Order o(id, side, OrderType::LIMIT, price, 1, id);
            while (!engine.submitOrder(o)) {
                std::this_thread::yield();
            }
            counter.fetch_add(1, std::memory_order_relaxed);
        }
    };
    
    auto t0 = Clock::now();
    std::vector<std::thread> threads;
    for (int t = 0; t < numThreads; t++)
        threads.emplace_back(worker, t);
    for (auto& t : threads) t.join();
    engine.stop();
    matchThread.join();
    auto t1 = Clock::now();
    
    double totalMs  = std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count() / 1000.0;
    double opsPerSec = N / (totalMs / 1000.0);
    
    printStat("Threads", numThreads, "");
    printStat("Total orders", N, "orders");
    printStat("Total time", totalMs, "ms");
    printStat("Throughput", opsPerSec, "orders/sec");
}
 
// --------------------------------------------------------
//  Benchmark 5: Callback overhead
//  Measure how much the onTrade callback adds per trade.
// --------------------------------------------------------
void benchCallbackOverhead(int N = 10000) {
    printHeader("Callback Overhead");
 
    // Without callback
    double withoutCb = [&]() {
        std::vector<long long> lats;
        lats.reserve(N);
        for (int i = 0; i < N; i++) {
            OrderBook book(90.0, 110.0, 0.01);
            book.addOrder(Order(0, Side::ASK, OrderType::LIMIT, 100.0, 1, 0));
            Order buy(1, Side::BID, OrderType::MARKET, 0.0, 1, 1);
            lats.push_back(timeOnce([&]{ book.addOrder(buy); }));
        }
        return (double)std::accumulate(lats.begin(), lats.end(), 0LL) / N;
    }();
 
    // With callback (increments an atomic — minimal but real work)
    double withCb = [&]() {
        std::vector<long long> lats;
        lats.reserve(N);
        std::atomic<int> tradeCount{0};
        for (int i = 0; i < N; i++) {
            OrderBook book(90.0, 110.0, 0.01);
            OrderBookCallbacks cbs;
            cbs.onTrade = [&](const Trade&) { tradeCount.fetch_add(1, std::memory_order_relaxed); };
            book.setCallbacks(cbs);
            book.addOrder(Order(0, Side::ASK, OrderType::LIMIT, 100.0, 1, 0));
            Order buy(1, Side::BID, OrderType::MARKET, 0.0, 1, 1);
            lats.push_back(timeOnce([&]{ book.addOrder(buy); }));
        }
        return (double)std::accumulate(lats.begin(), lats.end(), 0LL) / N;
    }();
 
    printStat("Avg latency without callback", withoutCb, "ns");
    printStat("Avg latency with callback",    withCb,    "ns");
    printStat("Callback overhead",            withCb - withoutCb, "ns");
}
 
int main() {
    std::cout << "Order Matching Engine — Day 3 Benchmarks\n";
    std::cout << std::string(50, '-') << "\n";
 
    benchTickValidityCheck();
    benchLimitInsert();
    benchMarketMatchLatency();
    benchCancelThroughput();
    benchConcurrentInsert();
    benchCallbackOverhead();
 
    std::cout << "\n" << std::string(50, '-') << "\n";
    std::cout << "Done.\n";
    return 0;
}