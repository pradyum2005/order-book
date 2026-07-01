#pragma once
#include "order.h"
#include <map>
#include <deque>
#include <unordered_map>
#include <functional>
#include <optional>
#include <shared_mutex>
#include <vector>
 
using PriceLevel = std::deque<Order>;
 
using BidMap = std::map<Price, PriceLevel, std::greater<Price>>;
using AskMap = std::map<Price, PriceLevel, std::less<Price>>;
 
struct Trade {
    OrderId buyOrderId;
    OrderId sellOrderId;
    Price price;
    Quantity quantity;
    Timestamp timestamp;
};
 
// --- Event Callbacks ---
// These are fired after each operation completes, still under the write lock.
// Callbacks should be fast (e.g. push to a queue) — never block inside them.
struct OrderBookCallbacks {
    std::function<void(const Trade&)>  onTrade;
    std::function<void(const Order&)>  onOrderAdded;
    std::function<void(OrderId)>       onOrderCancelled;
};
 
class OrderBook {
public:
    // Register callbacks before submitting orders.
    void setCallbacks(OrderBookCallbacks cbs) { callbacks_ = std::move(cbs); }
 
    // Write operations — take exclusive lock internally.
    std::vector<Trade> addOrder(Order order);
    bool cancelOrder(OrderId id);
 
    // Read operations — take shared lock internally.
    const BidMap  bidsSnapshot() const;
    const AskMap  asksSnapshot() const;
    std::optional<Price> bestBid() const;
    std::optional<Price> bestAsk() const;
    size_t orderCount() const;
 
private:
    BidMap bids_;
    AskMap asks_;
 
    struct OrderLocation {
        Side side;
        Price price;
    };
    std::unordered_map<OrderId, OrderLocation> orderIndex_;
 
    OrderBookCallbacks callbacks_;
 
    // The mutex: shared_lock for reads, unique_lock for writes.
    mutable std::shared_mutex mutex_;
 
    // Internal helpers — called while write lock is already held, no locking inside.
    std::vector<Trade> matchOrder(Order& incoming);
    void insertOrder(const Order& order);
 
    template <typename MapType>
    std::vector<Trade> matchAgainst(Order& incoming, MapType& oppositeBook, Timestamp ts);
};