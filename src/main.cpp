#include "matching_engine.h"
#include <iostream>
#include <thread>
 
void printTrades(const std::vector<Trade>& trades) {
    if (trades.empty()) {
        std::cout << "  (no trades)\n";
        return;
    }
    for (const auto& t : trades) {
        std::cout << "  TRADE: buy#" << t.buyOrderId
                  << " x sell#" << t.sellOrderId
                  << " @ " << t.price
                  << " qty=" << t.quantity << "\n";
    }
}
 
int main() {
    MatchingEngine engine(90.0, 110.0, 0.01);
    
    // Start matching thread
    std::thread matchThread([&]() { engine.runMatchingLoop(); });
    
    Timestamp ts = 0;
 
    std::cout << "=== Test 1: Add bids and asks, no match ===\n";
    engine.submitOrder(Order(1, Side::BID, OrderType::LIMIT, 100.0, 10, ++ts));
    engine.submitOrder(Order(2, Side::BID, OrderType::LIMIT, 99.0,  5,  ++ts));
    engine.submitOrder(Order(3, Side::ASK, OrderType::LIMIT, 101.0, 8,  ++ts));
    std::this_thread::sleep_for(std::chrono::milliseconds(10)); // Let matching thread process
    std::cout << "Best bid: " << engine.bestBid().value_or(-1)
              << "  Best ask: " << engine.bestAsk().value_or(-1)
              << "  Orders on book: " << engine.orderCount() << "\n";
 
    std::cout << "\n=== Test 2: Matching ask hits bid ===\n";
    engine.submitOrder(Order(4, Side::ASK, OrderType::LIMIT, 100.0, 7, ++ts));
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    std::cout << "Orders remaining: " << engine.orderCount() << "\n";
 
    std::cout << "\n=== Test 3: Market order ===\n";
    engine.submitOrder(Order(5, Side::BID, OrderType::LIMIT, 102.0, 5, ++ts));
    engine.submitOrder(Order(6, Side::ASK, OrderType::MARKET, 0.0, 5, ++ts));
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
 
    std::cout << "\n=== Test 4: Cancel order ===\n";
    engine.submitCancel(2);
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    std::cout << "Cancelled order 2\n"
              << "  Orders remaining: " << engine.orderCount() << "\n";
 
    engine.stop();
    matchThread.join();
 
    return 0;
}

