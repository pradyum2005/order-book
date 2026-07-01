#include "order_book.h"
#include <vector>
#include <mutex>
#include <algorithm>
 
std::vector<Trade> OrderBook::addOrder(Order order) {
    std::unique_lock<std::shared_mutex> lock(mutex_);
    std::vector<Trade> trades = matchOrder(order);
 
     // Fire onTrade callback for every trade that happened.
    if (callbacks_.onTrade) {
        for (const auto& t : trades)
            callbacks_.onTrade(t);
    }

    // If still has remaining quantity and it's a LIMIT order, rest it on the book
    if (!order.isFilled() && order.type == OrderType::LIMIT) {
        insertOrder(order);
        if (callbacks_.onOrderAdded)
            callbacks_.onOrderAdded(order);
    }
    // MARKET orders that can't be fully filled are simply dropped (no resting)
 
    return trades;
}
 
bool OrderBook::cancelOrder(OrderId id) {
    std::unique_lock<std::shared_mutex> lock(mutex_);

    auto it = orderIndex_.find(id);
    if (it == orderIndex_.end()) return false;
 
    Side side = it->second.side;
    Price price = it->second.price;
 
    auto removeFromLevel = [&](auto& book) {
        auto levelIt = book.find(price);
        if (levelIt == book.end()) return;
 
        auto& level = levelIt->second;
        for (auto orderIt = level.begin(); orderIt != level.end(); ++orderIt) {
            if (orderIt->id == id) {
                level.erase(orderIt);
                break;
            }
        }
        if (level.empty()) book.erase(levelIt);
    };
 
    if (side == Side::BID) removeFromLevel(bids_);
    else                   removeFromLevel(asks_);
 
    orderIndex_.erase(it);

    if (callbacks_.onOrderCancelled)
        callbacks_.onOrderCancelled(id);

    return true;
}

const BidMap OrderBook::bidsSnapshot() const {
    std::shared_lock<std::shared_mutex> lock(mutex_);
    return bids_;
}
 
const AskMap OrderBook::asksSnapshot() const {
    std::shared_lock<std::shared_mutex> lock(mutex_);
    return asks_;
}

std::optional<Price> OrderBook::bestBid() const {
    std::shared_lock<std::shared_mutex> lock(mutex_);
    if (bids_.empty()) return std::nullopt;
    return bids_.begin()->first;
}

std::optional<Price> OrderBook::bestAsk() const {
    std::shared_lock<std::shared_mutex> lock(mutex_);
    if (asks_.empty()) return std::nullopt;
    return asks_.begin()->first;
}

size_t OrderBook::orderCount() const {
    std::shared_lock<std::shared_mutex> lock(mutex_);
    return orderIndex_.size();
}

// --- Private ---
std::vector<Trade> OrderBook::matchOrder(Order& incoming) {
    if (incoming.side == Side::BID)
        return matchAgainst(incoming, asks_, incoming.timestamp);
    else
        return matchAgainst(incoming, bids_, incoming.timestamp);
}
 
void OrderBook::insertOrder(const Order& order) {
    if (order.side == Side::BID)
        bids_[order.price].push_back(order);
    else
        asks_[order.price].push_back(order);
 
    orderIndex_[order.id] = { order.side, order.price };
}
 
template <typename MapType>
std::vector<Trade> OrderBook::matchAgainst(Order& incoming, MapType& oppositeBook, Timestamp ts) {
    std::vector<Trade> trades;
 
    auto levelIt = oppositeBook.begin();
    while (levelIt != oppositeBook.end() && !incoming.isFilled()) {
        Price levelPrice = levelIt->first;
 
        // Price check: BID incoming matches if levelPrice <= incoming.price (for LIMIT)
        // MARKET orders match at any price
        bool priceMatches = (incoming.type == OrderType::MARKET) ||
                            (incoming.side == Side::BID ? levelPrice <= incoming.price
                                                        : levelPrice >= incoming.price);
        if (!priceMatches) break;
 
        auto& level = levelIt->second;
        while (!level.empty() && !incoming.isFilled()) {
            Order& resting = level.front();
            Quantity fillQty = std::min(incoming.remainingQty(), resting.remainingQty());
 
            trades.push_back({
                incoming.side == Side::BID ? incoming.id : resting.id,
                incoming.side == Side::BID ? resting.id  : incoming.id,
                levelPrice,
                fillQty,
                ts
            });
 
            incoming.filledQty += fillQty;
            resting.filledQty  += fillQty;
 
            if (resting.isFilled()) {
                orderIndex_.erase(resting.id);
                level.pop_front();
            }
        }
 
        if (level.empty()) levelIt = oppositeBook.erase(levelIt);
        else               ++levelIt;
    }
 
    if (incoming.isFilled())
        incoming.status = OrderStatus::FILLED;
    else if (incoming.filledQty > 0)
        incoming.status = OrderStatus::PARTIALLY_FILLED;
 
    return trades;
}
 