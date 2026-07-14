#include "order_book.h"
#include <algorithm>
#include <cmath>

OrderBook::OrderBook(Price minPrice, Price maxPrice, Price tickSize)
    : minPrice_(minPrice), maxPrice_(maxPrice), tickSize_(tickSize) {
    numTicks_ = (int)std::llround((maxPrice - minPrice) / tickSize) + 1;
    bids_.resize(numTicks_);
    asks_.resize(numTicks_);
}

int OrderBook::priceToIndex(Price p) const {
    return (int)((p - minPrice_) / tickSize_ + 0.5); 
}

bool OrderBook::isValidPrice(Price p) const {
    if (p < minPrice_ || p > maxPrice_) return false;

    double ticks = (p - minPrice_) / tickSize_;
    double rounded = std::round(ticks);
    return std::abs(ticks - rounded) < 1e-9;
}

Price OrderBook::indexToPrice(int idx) const {
    return minPrice_ + idx * tickSize_;
}

std::optional<OrderRejectReason> OrderBook::validateOrder(const Order& order) const {
    if (order.quantity == 0)
        return OrderRejectReason::INVALID_QUANTITY;

    if (order.status != OrderStatus::OPEN)
        return OrderRejectReason::INVALID_STATUS;

    if (order.filledQty > order.quantity)
        return OrderRejectReason::INVALID_FILLED_QTY;

    if (order.type == OrderType::LIMIT && !isValidPrice(order.price))
        return OrderRejectReason::INVALID_PRICE;

    if (order.type == OrderType::MARKET && order.price != 0.0)
        return OrderRejectReason::INVALID_MARKET_ORDER;

    return std::nullopt;
}

OrderResult OrderBook::addOrderDetailed(Order order) {
    if (auto rejectReason = validateOrder(order); rejectReason.has_value())
        return { false, order.status, rejectReason, {} };

    if (orderIndex_.find(order.id) != orderIndex_.end()) {
        return { false, order.status, OrderRejectReason::DUPLICATE_ORDER_ID, {} };
    }

    OrderResult result{ true, order.status, std::nullopt, {} };

    std::vector<Trade> trades = matchOrder(order);
    result.trades = trades;

    if (callbacks_.onTrade)
        for (const auto& t : trades)
            callbacks_.onTrade(t);

    if (!order.isFilled() && order.type == OrderType::LIMIT) {
        insertOrder(order);
        if (callbacks_.onOrderAdded)
            callbacks_.onOrderAdded(order);
    }

    result.status = order.status;
    return result;
}

std::vector<Trade> OrderBook::addOrder(Order order) {
    return addOrderDetailed(std::move(order)).trades;
}

void OrderBook::insertOrder(const Order& order) {
    int idx = priceToIndex(order.price);

    if (order.side == Side::BID) {
        bids_[idx].push_back(order);
        auto insertedIt = std::prev(bids_[idx].end());
        if (bestBidIdx_ == -1 || idx > bestBidIdx_) bestBidIdx_ = idx;
        orderIndex_[order.id] = { order.side, idx, insertedIt };
    } else {
        asks_[idx].push_back(order);
        auto insertedIt = std::prev(asks_[idx].end());
        if (bestAskIdx_ == -1 || idx < bestAskIdx_) bestAskIdx_ = idx;
        orderIndex_[order.id] = { order.side, idx, insertedIt };
    }
}

bool OrderBook::cancelOrder(OrderId id) {
    auto it = orderIndex_.find(id);
    if (it == orderIndex_.end()) return false;

    Side side = it->second.side;
    int idx = it->second.index;

    auto& level = (side == Side::BID) ? bids_[idx] : asks_[idx];
    auto orderIt = it->second.iterator;

    if (orderIt == level.end() || orderIt->id != id) {
        orderIndex_.erase(it);
        return false;
    }

    level.erase(orderIt);

    orderIndex_.erase(it);

    // If we just emptied out the best level, walk to the next best one.
    if (level.empty())
        refreshBestAfterEmpty(side);

    if (callbacks_.onOrderCancelled)
        callbacks_.onOrderCancelled(id);

    return true;
}


void OrderBook::refreshBestAfterEmpty(Side side) {
    if (side == Side::BID) {
        while (bestBidIdx_ >= 0 && bids_[bestBidIdx_].empty()) bestBidIdx_--;
    } else {
        while (bestAskIdx_ < numTicks_ && asks_[bestAskIdx_].empty()) bestAskIdx_++;
        if (bestAskIdx_ == numTicks_) bestAskIdx_ = -1;
    }
}

std::optional<Price> OrderBook::bestBid() const {
    if (bestBidIdx_ == -1) return std::nullopt;
    return indexToPrice(bestBidIdx_);
}

std::optional<Price> OrderBook::bestAsk() const {
    if (bestAskIdx_ == -1) return std::nullopt;
    return indexToPrice(bestAskIdx_);
}

size_t OrderBook::orderCount() const {
    return orderIndex_.size();
}


std::vector<Trade> OrderBook::matchOrder(Order& incoming) {
    // BID incoming eats into asks_ starting from bestAskIdx_, moving up (step +1)
    // ASK incoming eats into bids_ starting from bestBidIdx_, moving down (step -1)
    if (incoming.side == Side::BID)
        return matchAgainst(incoming, asks_, bestAskIdx_, +1, incoming.timestamp);
    else
        return matchAgainst(incoming, bids_, bestBidIdx_, -1, incoming.timestamp);
}

std::vector<Trade> OrderBook::matchAgainst(Order& incoming, std::vector<PriceLevel>& oppositeBook,
                                            int& bestIdx, int step, Timestamp ts) {
    std::vector<Trade> trades;
    trades.reserve(4);

    while (bestIdx >= 0 && bestIdx < numTicks_ && !incoming.isFilled()) {
        Price levelPrice = indexToPrice(bestIdx);

        bool priceMatches = (incoming.type == OrderType::MARKET) ||
                            (incoming.side == Side::BID ? levelPrice <= incoming.price
                                                        : levelPrice >= incoming.price);
        if (!priceMatches) break;

        auto& level = oppositeBook[bestIdx];

        // level can be empty here if everything on it got cancelled earlier —
        // just skip past it instead of stopping the match
        if (level.empty()) {
            bestIdx += step;
            continue;
        }

        while (!level.empty() && !incoming.isFilled()) {
            auto restingIt = level.begin();
            Order& resting = *restingIt;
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
                level.erase(restingIt);
            }
        }

        if (level.empty()) bestIdx += step;
    }
    if (bestIdx < 0 || bestIdx >= numTicks_){
          bestIdx = -1;
    }

    if (incoming.isFilled())
        incoming.status = OrderStatus::FILLED;
    else if (incoming.filledQty > 0)
        incoming.status = OrderStatus::PARTIALLY_FILLED;

    return trades;
}