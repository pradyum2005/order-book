#pragma once
#include "order_book.h"
#include <atomic>
#include <thread>
#include <vector>
#include <optional>
#include <functional>

// --- Simple SPSC (Single Producer Single Consumer) Ring Buffer ---
// Lock-free queue for moving orders from intake thread to matching thread.

struct OrderRequest {
    enum Type { ADD, CANCEL, QUERY_BEST, STOP } type;
    Order order;
    OrderId cancelId;
    std::function<void(const std::vector<Trade>&)>* callback;
    
    OrderRequest() 
        : type(STOP), order(0, Side::BID, OrderType::LIMIT, 0.0, 0, 0), 
          cancelId(0), callback(nullptr) {}
    
    OrderRequest(Type t, const Order& o) 
        : type(t), order(o), cancelId(0), callback(nullptr) {}
    
    OrderRequest(Type t, OrderId id) 
        : type(t), order(0, Side::BID, OrderType::LIMIT, 0.0, 0, 0), 
          cancelId(id), callback(nullptr) {}
};

class SPSCOrderQueue {
public:
    static constexpr size_t CAPACITY = 65536;

    SPSCOrderQueue() : head_(0), tail_(0) {}

    // Producer side: enqueue an order (non-blocking)
    bool enqueue(const OrderRequest& req) {
        size_t nextTail = (tail_ + 1) % CAPACITY;
        if (nextTail == head_) return false;  // queue full
        buffer_[tail_] = req;
        tail_ = nextTail;
        return true;
    }

    // Consumer side: dequeue an order (non-blocking)
    std::optional<OrderRequest> dequeue() {
        if (head_ == tail_) return std::nullopt;  // queue empty
        auto req = buffer_[head_];
        head_ = (head_ + 1) % CAPACITY;
        return req;
    }

private:
    std::array<OrderRequest, CAPACITY> buffer_;
    std::atomic<size_t> head_;
    std::atomic<size_t> tail_;
};

// --- Matching Engine with Queue Boundary ---
// Separates order intake from matching. Matching thread owns the OrderBook,
// producers submit orders via a lock-free queue.

class MatchingEngine {
public:
    MatchingEngine(Price minPrice, Price maxPrice, Price tickSize);
    ~MatchingEngine();

    // Producer side: submit an order (async)
    bool submitOrder(const Order& order);

    // Producer side: request cancel (async)
    bool submitCancel(OrderId id);

    // Consumer side: run the matching loop (blocking, call in matching thread)
    void runMatchingLoop();

    // Stop the matching loop
    void stop();

    // Query the order book (call after stop)
    std::optional<Price> bestBid() const;
    std::optional<Price> bestAsk() const;
    size_t orderCount() const;

    // Set callbacks (call before running matching loop)
    void setCallbacks(OrderBookCallbacks cbs);

private:
    OrderBook book_;
    SPSCOrderQueue queue_;
    std::atomic<bool> running_;

    std::vector<Trade> processAddOrder(Order& order);
    bool processCancelOrder(OrderId id);
};
