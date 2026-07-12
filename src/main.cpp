#include "order_book.h"
#include <iostream>
 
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
    OrderBook book(90.0, 110.0, 0.01);
    Timestamp ts = 0;
 
    std::cout << "=== Test 1: Add bids and asks, no match ===\n";
    book.addOrder(Order(1, Side::BID, OrderType::LIMIT, 100.0, 10, ++ts));
    book.addOrder(Order(2, Side::BID, OrderType::LIMIT, 99.0,  5,  ++ts));
    book.addOrder(Order(3, Side::ASK, OrderType::LIMIT, 101.0, 8,  ++ts));
    std::cout << "Best bid: " << book.bestBid().value_or(-1)
              << "  Best ask: " << book.bestAsk().value_or(-1)
              << "  Orders on book: " << book.orderCount() << "\n";
 
    std::cout << "\n=== Test 2: Matching ask hits bid ===\n";
    auto trades = book.addOrder(Order(4, Side::ASK, OrderType::LIMIT, 100.0, 7, ++ts));
    printTrades(trades);
    std::cout << "Orders remaining: " << book.orderCount() << "\n";
 
    std::cout << "\n=== Test 3: Market order ===\n";
    book.addOrder(Order(5, Side::BID, OrderType::LIMIT, 102.0, 5, ++ts));
    trades = book.addOrder(Order(6, Side::ASK, OrderType::MARKET, 0.0, 5, ++ts));
    printTrades(trades);
 
    std::cout << "\n=== Test 4: Cancel order ===\n";
    bool cancelled = book.cancelOrder(2);
    std::cout << "Cancelled order 2: " << (cancelled ? "yes" : "no")
              << "  Orders remaining: " << book.orderCount() << "\n";
 
    return 0;
}

