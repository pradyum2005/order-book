#include "matching_engine.h"
#include <chrono>

MatchingEngine::MatchingEngine(Price minPrice, Price maxPrice, Price tickSize)
    : book_(minPrice, maxPrice, tickSize), accepting_(true) {}

MatchingEngine::~MatchingEngine() {
    stop();
}

bool MatchingEngine::submitOrder(const Order& order) {
    if (!accepting_.load(std::memory_order_acquire))
        return false;

    OrderRequest req(OrderRequest::ADD, order);
    return queue_.enqueue(req);
}

bool MatchingEngine::submitCancel(OrderId id) {
    if (!accepting_.load(std::memory_order_acquire))
        return false;

    OrderRequest req(OrderRequest::CANCEL, id);
    return queue_.enqueue(req);
}

void MatchingEngine::setCallbacks(OrderBookCallbacks cbs) {
    book_.setCallbacks(std::move(cbs));
}

std::vector<Trade> MatchingEngine::processAddOrder(Order& order) {
    return book_.addOrderDetailed(order).trades;
}

bool MatchingEngine::processCancelOrder(OrderId id) {
    return book_.cancelOrder(id);
}

void MatchingEngine::runMatchingLoop() {
    while (true) {
        auto req = queue_.dequeue();

        if (!req) {
            // Queue is empty — yield briefly
            std::this_thread::yield();
            continue;
        }

        switch (req->type) {
            case OrderRequest::ADD: {
                Order order = req->order;
                processAddOrder(order);
                break;
            }

            case OrderRequest::CANCEL: {
                processCancelOrder(req->cancelId);
                break;
            }

            case OrderRequest::STOP: {
                return;
            }

            default:
                break;
        }
    }
}

void MatchingEngine::stop() {
    accepting_.store(false, std::memory_order_release);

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
