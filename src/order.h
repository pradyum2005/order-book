#pragma once
#include <cstdint>
#include <string>

enum class Side { BID, ASK };
enum class OrderType { LIMIT, MARKET };
enum class OrderStatus { OPEN, PARTIALLY_FILLED, FILLED, CANCELLED };

using OrderId = uint64_t;
using Price = double;
using Quantity = uint64_t;
using Timestamp = uint64_t;

struct Order {
    OrderId id;
    Side side;
    OrderType type;
    OrderStatus status;
    Price price;        // ignored for MARKET orders
    Quantity quantity;
    Quantity filledQty;
    Timestamp timestamp;

    Order(OrderId id, Side side, OrderType type, Price price, Quantity qty, Timestamp ts)
        : id(id), side(side), type(type), status(OrderStatus::OPEN),
          price(price), quantity(qty), filledQty(0), timestamp(ts) {}

    Quantity remainingQty() const { return quantity - filledQty; }
    bool isFilled() const { return filledQty >= quantity; }
};