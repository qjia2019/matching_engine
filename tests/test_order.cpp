#include "core/order.h"
#include <gtest/gtest.h>
#include <thread>
#include <vector>

using namespace matching_engine;

class OrderTest : public ::testing::Test {
protected:
    void SetUp() override {
        timestamp = get_current_timestamp();
    }
    
    Timestamp timestamp;
};

TEST_F(OrderTest, BasicOrderCreation) {
    Order order(1, "AAPL", Side::BUY, OrderType::LIMIT, 
                double_to_price(150.0), 1000, timestamp);
    
    EXPECT_EQ(order.id(), 1);
    EXPECT_EQ(order.symbol(), "AAPL");
    EXPECT_EQ(order.side(), Side::BUY);
    EXPECT_EQ(order.type(), OrderType::LIMIT);
    EXPECT_EQ(order.price(), double_to_price(150.0));
    EXPECT_EQ(order.original_quantity(), 1000);
    EXPECT_EQ(order.remaining_quantity(), 1000);
    EXPECT_EQ(order.filled_quantity(), 0);
    EXPECT_EQ(order.status(), OrderStatus::PENDING);
    EXPECT_TRUE(order.is_active());
    EXPECT_TRUE(order.is_buy());
    EXPECT_FALSE(order.is_sell());
    EXPECT_FALSE(order.is_market_order());
}

TEST_F(OrderTest, MarketOrderCreation) {
    Order order(2, "MSFT", Side::SELL, OrderType::MARKET, 
                0, 500, timestamp);
    
    EXPECT_EQ(order.type(), OrderType::MARKET);
    EXPECT_EQ(order.price(), 0);
    EXPECT_TRUE(order.is_market_order());
    EXPECT_TRUE(order.is_sell());
    EXPECT_FALSE(order.is_buy());
}

TEST_F(OrderTest, OrderFilling) {
    Order order(3, "GOOGL", Side::BUY, OrderType::LIMIT,
                double_to_price(2500.0), 1000, timestamp);
    
    // Partial fill
    EXPECT_TRUE(order.fill(300));
    EXPECT_EQ(order.remaining_quantity(), 700);
    EXPECT_EQ(order.filled_quantity(), 300);
    EXPECT_EQ(order.status(), OrderStatus::PARTIALLY_FILLED);
    EXPECT_TRUE(order.is_active());
    
    // Another partial fill
    EXPECT_TRUE(order.fill(200));
    EXPECT_EQ(order.remaining_quantity(), 500);
    EXPECT_EQ(order.filled_quantity(), 500);
    EXPECT_EQ(order.status(), OrderStatus::PARTIALLY_FILLED);
    
    // Complete fill
    EXPECT_TRUE(order.fill(500));
    EXPECT_EQ(order.remaining_quantity(), 0);
    EXPECT_EQ(order.filled_quantity(), 1000);
    EXPECT_EQ(order.status(), OrderStatus::FILLED);
    EXPECT_FALSE(order.is_active());
}

TEST_F(OrderTest, OverfillPrevention) {
    Order order(4, "AMZN", Side::SELL, OrderType::LIMIT,
                double_to_price(3000.0), 100, timestamp);
    
    // Try to fill more than available
    EXPECT_FALSE(order.fill(150));
    EXPECT_EQ(order.remaining_quantity(), 100);
    EXPECT_EQ(order.filled_quantity(), 0);
    EXPECT_EQ(order.status(), OrderStatus::PENDING);
}

TEST_F(OrderTest, OrderCancellation) {
    Order order(5, "TSLA", Side::BUY, OrderType::LIMIT,
                double_to_price(800.0), 200, timestamp);
    
    order.cancel();
    EXPECT_EQ(order.status(), OrderStatus::CANCELLED);
    EXPECT_FALSE(order.is_active());
    
    // Cannot fill cancelled order
    EXPECT_FALSE(order.fill(100));
    EXPECT_EQ(order.remaining_quantity(), 200);
}

TEST_F(OrderTest, OrderRejection) {
    Order order(6, "META", Side::SELL, OrderType::LIMIT,
                double_to_price(300.0), 150, timestamp);
    
    order.reject();
    EXPECT_EQ(order.status(), OrderStatus::REJECTED);
    EXPECT_FALSE(order.is_active());
}

TEST_F(OrderTest, ThreadSafetyFilling) {
    Order order(7, "NVDA", Side::BUY, OrderType::LIMIT,
                double_to_price(500.0), 10000, timestamp);
    
    const int num_threads = 10;
    const int fill_per_thread = 100;
    std::vector<std::thread> threads;
    std::vector<bool> results(num_threads);
    
    // Launch threads to fill the order concurrently
    for (int i = 0; i < num_threads; ++i) {
        threads.emplace_back([&order, &results, i, fill_per_thread]() {
            results[i] = order.fill(fill_per_thread);
        });
    }
    
    // Wait for all threads to complete
    for (auto& thread : threads) {
        thread.join();
    }
    
    // Check that exactly the right number of fills succeeded
    int successful_fills = 0;
    for (bool result : results) {
        if (result) successful_fills++;
    }
    
    // Should have filled completely (10000 / 100 = 100 fills possible, but only 10 threads)
    EXPECT_EQ(successful_fills, num_threads);
    EXPECT_EQ(order.remaining_quantity(), 10000 - (num_threads * fill_per_thread));
    EXPECT_EQ(order.filled_quantity(), num_threads * fill_per_thread);
}

TEST_F(OrderTest, ThreadSafetyRaceCondition) {
    Order order(8, "NFLX", Side::SELL, OrderType::LIMIT,
                double_to_price(400.0), 1000, timestamp);
    
    const int num_threads = 20;
    const int fill_per_thread = 100; // Total would be 2000, but only 1000 available
    std::vector<std::thread> threads;
    std::vector<bool> results(num_threads);
    
    // Launch threads to fill the order concurrently
    for (int i = 0; i < num_threads; ++i) {
        threads.emplace_back([&order, &results, i, fill_per_thread]() {
            results[i] = order.fill(fill_per_thread);
        });
    }
    
    // Wait for all threads to complete
    for (auto& thread : threads) {
        thread.join();
    }
    
    // Count successful fills
    int successful_fills = 0;
    for (bool result : results) {
        if (result) successful_fills++;
    }
    
    // Should have exactly 10 successful fills (1000 / 100 = 10)
    EXPECT_EQ(successful_fills, 10);
    EXPECT_EQ(order.remaining_quantity(), 0);
    EXPECT_EQ(order.filled_quantity(), 1000);
    EXPECT_EQ(order.status(), OrderStatus::FILLED);
}

TEST_F(OrderTest, OrderComparator) {
    Timestamp early_time = timestamp;
    Timestamp late_time = timestamp + std::chrono::nanoseconds(1000);
    
    // Buy orders (higher price has priority)
    Order buy1(1, "AAPL", Side::BUY, OrderType::LIMIT, double_to_price(150.0), 100, early_time);
    Order buy2(2, "AAPL", Side::BUY, OrderType::LIMIT, double_to_price(151.0), 100, late_time);
    Order buy3(3, "AAPL", Side::BUY, OrderType::LIMIT, double_to_price(150.0), 100, late_time);
    
    OrderComparator comp;
    
    // Higher price should have priority
    EXPECT_TRUE(comp(&buy1, &buy2)); // buy1 has lower price, so buy2 has priority
    
    // Same price, earlier time should have priority
    EXPECT_FALSE(comp(&buy1, &buy3)); // buy1 has earlier time, so it has priority
    
    // Sell orders (lower price has priority)
    Order sell1(4, "AAPL", Side::SELL, OrderType::LIMIT, double_to_price(152.0), 100, early_time);
    Order sell2(5, "AAPL", Side::SELL, OrderType::LIMIT, double_to_price(151.0), 100, late_time);
    Order sell3(6, "AAPL", Side::SELL, OrderType::LIMIT, double_to_price(152.0), 100, late_time);
    
    // Lower price should have priority
    EXPECT_FALSE(comp(&sell1, &sell2)); // sell2 has lower price, so it has priority
    
    // Same price, earlier time should have priority
    EXPECT_FALSE(comp(&sell1, &sell3)); // sell1 has earlier time, so it has priority
}
