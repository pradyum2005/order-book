#pragma once
#include "order_book.h"
#include <array>
#include <atomic>
#include <thread>
#include <vector>
#include <optional>

// --- Simple SPSC (Single Producer Single Consumer) Ring Buffer ---
// Lock-free queue for moving orders from intake thread to matching thread.

struct OrderRequest {
        enum Type { ADD, CANCEL, STOP } type;
    Order order;
    OrderId cancelId;
    
    OrderRequest() 
        : type(STOP), order(0, Side::BID, OrderType::LIMIT, 0.0, 0, 0), 
                    cancelId(0) {}
    
    OrderRequest(Type t, const Order& o) 
                : type(t), order(o), cancelId(0) {}
    
    OrderRequest(Type t, OrderId id) 
        : type(t), order(0, Side::BID, OrderType::LIMIT, 0.0, 0, 0), 
                    cancelId(id) {}
};

class SPSCOrderQueue {
public:
    static constexpr size_t CAPACITY = 65536;

    SPSCOrderQueue() : head_(0), tail_(0) {}

    // Producer side: enqueue an order (non-blocking)
    bool enqueue(const OrderRequest& req) {
        const size_t tail = tail_.load(std::memory_order_relaxed);
        const size_t nextTail = (tail + 1) % CAPACITY;

        if (nextTail == head_.load(std::memory_order_acquire))
            return false;  // queue full

        buffer_[tail] = req;
        tail_.store(nextTail, std::memory_order_release);
        return true;
    }

    // Consumer side: dequeue an order (non-blocking)
    std::optional<OrderRequest> dequeue() {
        const size_t head = head_.load(std::memory_order_relaxed);

        if (head == tail_.load(std::memory_order_acquire))
            return std::nullopt;  // queue empty

        auto req = buffer_[head];
        head_.store((head + 1) % CAPACITY, std::memory_order_release);
        return req;
    }

private:
    std::array<OrderRequest, CAPACITY> buffer_;
    std::atomic<size_t> head_;
    std::atomic<size_t> tail_;
};

// --- Matching Engine with Queue Boundary ---
// Separates order intake from matching. The caller owns the matching thread:
// it must stop() the engine and join the thread before destroying the engine.

class MatchingEngine {
public:
    MatchingEngine(Price minPrice, Price maxPrice, Price tickSize);
    ~MatchingEngine();  // best-effort shutdown signal only; caller still joins thread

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
    std::atomic<bool> accepting_;

    std::vector<Trade> processAddOrder(Order& order);
    bool processCancelOrder(OrderId id);
};
