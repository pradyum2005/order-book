#include "matching_engine.h"
#include <chrono>

MatchingEngine::MatchingEngine(Price minPrice, Price maxPrice, Price tickSize)
    : book_(minPrice, maxPrice, tickSize), running_(false) {}

MatchingEngine::~MatchingEngine() {
    running_ = false;
}

bool MatchingEngine::submitOrder(const Order& order) {
    OrderRequest req(OrderRequest::ADD, order);
    return queue_.enqueue(req);
}

bool MatchingEngine::submitCancel(OrderId id) {
    OrderRequest req(OrderRequest::CANCEL, id);
    return queue_.enqueue(req);
}

void MatchingEngine::setCallbacks(OrderBookCallbacks cbs) {
    book_.setCallbacks(std::move(cbs));
}

std::vector<Trade> MatchingEngine::processAddOrder(Order& order) {
    // No lock — we own the book in this thread
    if (order.type == OrderType::LIMIT && !book_.isValidPrice(order.price)) {
        return {};
    }

    std::vector<Trade> trades = book_.matchOrder(order);

    if (!order.isFilled() && order.type == OrderType::LIMIT) {
        book_.insertOrder(order);
    }

    return trades;
}

bool MatchingEngine::processCancelOrder(OrderId id) {
    // No lock — we own the book in this thread
    auto it = book_.orderIndex_.find(id);
    if (it == book_.orderIndex_.end()) return false;

    Side side = it->second.side;
    int idx = it->second.index;

    auto& level = (side == Side::BID) ? book_.bids_[idx] : book_.asks_[idx];
    for (auto orderIt = level.begin(); orderIt != level.end(); ++orderIt) {
        if (orderIt->id == id) {
            level.erase(orderIt);
            break;
        }
    }

    book_.orderIndex_.erase(it);

    if (level.empty())
        book_.refreshBestAfterEmpty(side);

    return true;
}

void MatchingEngine::runMatchingLoop() {
    running_ = true;

    while (running_) {
        auto req = queue_.dequeue();

        if (!req) {
            // Queue is empty — yield briefly
            std::this_thread::yield();
            continue;
        }

        switch (req->type) {
            case OrderRequest::ADD: {
                Order order = req->order;
                auto trades = processAddOrder(order);

                // Fire callbacks if provided
                if (req->callback) {
                    (*req->callback)(trades);
                }
                break;
            }

            case OrderRequest::CANCEL: {
                processCancelOrder(req->cancelId);
                break;
            }

            case OrderRequest::STOP: {
                running_ = false;
                break;
            }

            default:
                break;
        }
    }
}

void MatchingEngine::stop() {
    OrderRequest stopReq(OrderRequest::STOP, OrderId(0));
    while (!queue_.enqueue(stopReq)) {
        std::this_thread::yield();
    }
}

std::optional<Price> MatchingEngine::bestBid() const {
    if (book_.bestBidIdx_ == -1) return std::nullopt;
    return book_.indexToPrice(book_.bestBidIdx_);
}

std::optional<Price> MatchingEngine::bestAsk() const {
    if (book_.bestAskIdx_ == -1) return std::nullopt;
    return book_.indexToPrice(book_.bestAskIdx_);
}

size_t MatchingEngine::orderCount() const {
    return book_.orderIndex_.size();
}
