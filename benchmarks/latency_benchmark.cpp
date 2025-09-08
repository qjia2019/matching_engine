#include "core/matching_engine.h"
#include "backtest/backtester.h"
#include <benchmark/benchmark.h>
#include <random>

using namespace matching_engine;

class LatencyBenchmark : public benchmark::Fixture {
protected:
    void SetUp(const benchmark::State& state) override {
        engine = std::make_unique<MatchingEngine>(state.range(0));
        engine->add_symbol("AAPL");
        engine->start();
        
        // Pre-populate order book with some liquidity
        for (int i = 0; i < 100; ++i) {
            Price bid_price = double_to_price(149.0 + i * 0.01);
            Price ask_price = double_to_price(151.0 + i * 0.01);
            
            engine->submit_order(bid_order_id++, "AAPL", Side::BUY, OrderType::LIMIT, 
                               bid_price, 100, get_current_timestamp());
            engine->submit_order(ask_order_id++, "AAPL", Side::SELL, OrderType::LIMIT, 
                               ask_price, 100, get_current_timestamp());
        }
        
        // Wait for orders to be processed
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    
    void TearDown(const benchmark::State& state) override {
        engine->stop();
        engine.reset();
    }
    
    std::unique_ptr<MatchingEngine> engine;
    std::atomic<OrderId> bid_order_id{1000};
    std::atomic<OrderId> ask_order_id{2000};
    std::atomic<OrderId> test_order_id{10000};
};

BENCHMARK_DEFINE_F(LatencyBenchmark, LimitOrderSubmission)(benchmark::State& state) {
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_real_distribution<double> price_dist(149.5, 150.5);
    std::uniform_int_distribution<int> qty_dist(100, 1000);
    std::uniform_int_distribution<int> side_dist(0, 1);
    
    for (auto _ : state) {
        double price = price_dist(gen);
        int quantity = qty_dist(gen);
        Side side = (side_dist(gen) == 0) ? Side::BUY : Side::SELL;
        
        auto start = std::chrono::high_resolution_clock::now();
        
        engine->submit_order(test_order_id.fetch_add(1), "AAPL", side, OrderType::LIMIT,
                           double_to_price(price), quantity);
        
        auto end = std::chrono::high_resolution_clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start);
        
        state.SetIterationTime(elapsed.count() / 1e9);
    }
    
    state.SetItemsProcessed(state.iterations());
    state.counters["orders_per_second"] = benchmark::Counter(
        state.iterations(), benchmark::Counter::kIsRate);
}

BENCHMARK_DEFINE_F(LatencyBenchmark, MarketOrderSubmission)(benchmark::State& state) {
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<int> qty_dist(50, 500);
    std::uniform_int_distribution<int> side_dist(0, 1);
    
    for (auto _ : state) {
        int quantity = qty_dist(gen);
        Side side = (side_dist(gen) == 0) ? Side::BUY : Side::SELL;
        
        auto start = std::chrono::high_resolution_clock::now();
        
        engine->submit_order(test_order_id.fetch_add(1), "AAPL", side, OrderType::MARKET,
                           0, quantity);
        
        auto end = std::chrono::high_resolution_clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start);
        
        state.SetIterationTime(elapsed.count() / 1e9);
    }
    
    state.SetItemsProcessed(state.iterations());
    state.counters["orders_per_second"] = benchmark::Counter(
        state.iterations(), benchmark::Counter::kIsRate);
}

BENCHMARK_DEFINE_F(LatencyBenchmark, OrderCancellation)(benchmark::State& state) {
    std::vector<OrderId> submitted_orders;
    
    // Submit orders to cancel
    for (int i = 0; i < 1000; ++i) {
        OrderId id = test_order_id.fetch_add(1);
        engine->submit_order(id, "AAPL", Side::BUY, OrderType::LIMIT,
                           double_to_price(149.0), 100);
        submitted_orders.push_back(id);
    }
    
    // Wait for orders to be processed
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    
    size_t order_index = 0;
    for (auto _ : state) {
        if (order_index >= submitted_orders.size()) {
            // Submit more orders if needed
            OrderId id = test_order_id.fetch_add(1);
            engine->submit_order(id, "AAPL", Side::BUY, OrderType::LIMIT,
                               double_to_price(149.0), 100);
            submitted_orders.push_back(id);
        }
        
        OrderId order_to_cancel = submitted_orders[order_index++];
        
        auto start = std::chrono::high_resolution_clock::now();
        
        engine->cancel_order(order_to_cancel, "AAPL");
        
        auto end = std::chrono::high_resolution_clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start);
        
        state.SetIterationTime(elapsed.count() / 1e9);
    }
    
    state.SetItemsProcessed(state.iterations());
    state.counters["cancellations_per_second"] = benchmark::Counter(
        state.iterations(), benchmark::Counter::kIsRate);
}

BENCHMARK_DEFINE_F(LatencyBenchmark, MarketDataQuery)(benchmark::State& state) {
    for (auto _ : state) {
        auto start = std::chrono::high_resolution_clock::now();
        
        Price bid = engine->get_best_bid("AAPL");
        Price ask = engine->get_best_ask("AAPL");
        auto depth = engine->get_market_depth("AAPL", 5);
        
        auto end = std::chrono::high_resolution_clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start);
        
        // Prevent optimization
        benchmark::DoNotOptimize(bid);
        benchmark::DoNotOptimize(ask);
        benchmark::DoNotOptimize(depth);
        
        state.SetIterationTime(elapsed.count() / 1e9);
    }
    
    state.SetItemsProcessed(state.iterations());
    state.counters["queries_per_second"] = benchmark::Counter(
        state.iterations(), benchmark::Counter::kIsRate);
}

// Register benchmarks with different thread counts
BENCHMARK_REGISTER_F(LatencyBenchmark, LimitOrderSubmission)
    ->Arg(1)->Arg(2)->Arg(4)->Arg(8)
    ->UseManualTime()
    ->Unit(benchmark::kNanosecond);

BENCHMARK_REGISTER_F(LatencyBenchmark, MarketOrderSubmission)
    ->Arg(1)->Arg(2)->Arg(4)->Arg(8)
    ->UseManualTime()
    ->Unit(benchmark::kNanosecond);

BENCHMARK_REGISTER_F(LatencyBenchmark, OrderCancellation)
    ->Arg(1)->Arg(2)->Arg(4)->Arg(8)
    ->UseManualTime()
    ->Unit(benchmark::kNanosecond);

BENCHMARK_REGISTER_F(LatencyBenchmark, MarketDataQuery)
    ->Arg(1)->Arg(2)->Arg(4)->Arg(8)
    ->UseManualTime()
    ->Unit(benchmark::kNanosecond);

// Throughput benchmarks
static void BM_ThroughputTest(benchmark::State& state) {
    MatchingEngine engine(state.range(0));
    engine.add_symbol("AAPL");
    engine.start();
    
    std::atomic<OrderId> order_id{1};
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_real_distribution<double> price_dist(149.0, 151.0);
    std::uniform_int_distribution<int> qty_dist(100, 1000);
    std::uniform_int_distribution<int> side_dist(0, 1);
    
    for (auto _ : state) {
        double price = price_dist(gen);
        int quantity = qty_dist(gen);
        Side side = (side_dist(gen) == 0) ? Side::BUY : Side::SELL;
        
        engine.submit_order(order_id.fetch_add(1), "AAPL", side, OrderType::LIMIT,
                          double_to_price(price), quantity);
    }
    
    engine.stop();
    
    state.SetItemsProcessed(state.iterations());
    state.counters["orders_per_second"] = benchmark::Counter(
        state.iterations(), benchmark::Counter::kIsRate);
}

BENCHMARK(BM_ThroughputTest)->Arg(1)->Arg(2)->Arg(4)->Arg(8)->Arg(16);

// Memory allocation benchmark
static void BM_MemoryAllocation(benchmark::State& state) {
    MemoryPool<Order> pool;
    std::vector<Order*> orders;
    orders.reserve(1000);
    
    for (auto _ : state) {
        // Allocate
        Order* order = pool.construct(1, "AAPL", Side::BUY, OrderType::LIMIT,
                                     double_to_price(150.0), 100, get_current_timestamp());
        orders.push_back(order);
        
        // Deallocate periodically to avoid memory exhaustion
        if (orders.size() >= 1000) {
            for (auto* o : orders) {
                pool.destroy(o);
            }
            orders.clear();
        }
    }
    
    // Clean up remaining orders
    for (auto* order : orders) {
        pool.destroy(order);
    }
    
    state.SetItemsProcessed(state.iterations());
}

BENCHMARK(BM_MemoryAllocation);

// Lock-free queue benchmark
static void BM_LockFreeQueue(benchmark::State& state) {
    LockFreeQueue<int> queue;
    std::atomic<int> value{0};
    
    // Producer thread
    std::thread producer([&queue, &value, &state]() {
        while (state.KeepRunning()) {
            queue.enqueue(value.fetch_add(1));
        }
    });
    
    // Consumer (main thread)
    int consumed_value;
    size_t consumed_count = 0;
    
    for (auto _ : state) {
        if (queue.dequeue(consumed_value)) {
            consumed_count++;
        }
    }
    
    producer.join();
    
    state.SetItemsProcessed(consumed_count);
    state.counters["items_per_second"] = benchmark::Counter(
        consumed_count, benchmark::Counter::kIsRate);
}

BENCHMARK(BM_LockFreeQueue)->Threads(2);

BENCHMARK_MAIN();
