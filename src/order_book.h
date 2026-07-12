#pragma once
#include "order.h"
#include <deque>
#include <unordered_map>
#include <functional>
#include <optional>
#include <vector>

// Forward declaration for friend class
class MatchingEngine;

using PriceLevel = std::deque<Order>;
 
struct Trade {
    OrderId buyOrderId;
    OrderId sellOrderId;
    Price price;
    Quantity quantity;
    Timestamp timestamp;
};
 

struct OrderBookCallbacks {
    std::function<void(const Trade&)>  onTrade;
    std::function<void(const Order&)>  onOrderAdded;
    std::function<void(OrderId)>       onOrderCancelled;
};
 
class OrderBook {
    friend class MatchingEngine;  // Allow MatchingEngine to access internals

public:
    
    OrderBook(Price minPrice, Price maxPrice, Price tickSize);
 
    void setCallbacks(OrderBookCallbacks cbs) { callbacks_ = std::move(cbs); }
 
    std::vector<Trade> addOrder(Order order);
    bool cancelOrder(OrderId id);
 
    std::optional<Price> bestBid() const;
    std::optional<Price> bestAsk() const;
    size_t orderCount() const;
 
private:
    Price minPrice_, maxPrice_, tickSize_;
    int numTicks_;
 

    std::vector<PriceLevel> bids_;
    std::vector<PriceLevel> asks_;
 
    int bestBidIdx_ = -1;
    int bestAskIdx_ = -1;
 
    struct OrderLocation {
        Side side;
        int index;   
    };
    std::unordered_map<OrderId, OrderLocation> orderIndex_;
 
    OrderBookCallbacks callbacks_;
 
    int priceToIndex(Price p) const;
    Price indexToPrice(int idx) const;
    bool isValidPrice(Price p) const;
 
    std::vector<Trade> matchOrder(Order& incoming);
    void insertOrder(const Order& order);
    void refreshBestAfterEmpty(Side side);
 
    std::vector<Trade> matchAgainst(Order& incoming, std::vector<PriceLevel>& oppositeBook,
                                     int& bestIdx, int step, Timestamp ts);
};