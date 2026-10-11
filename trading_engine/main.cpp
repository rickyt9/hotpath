#include <cstdint>
#include <iostream>
#include <memory>
#include <unordered_map>

using OrderId = std::uint64_t;

struct Order {
  OrderId order_id;
};

struct PriceLevel {};

struct OrderBook {
  std::unique_ptr<PriceLevel> bids;
  std::unique_ptr<PriceLevel> asks;
  std::unordered_map<OrderId, std::unique_ptr<Order>> orders;
};

int main() {
  while (true) {
  }

  return 0;
}
