#include "core/matching_engine.h"
#include "backtest/backtester.h"
#include "market_data/market_data_generator.h"
#include <iostream>
#include <chrono>
#include <thread>

using namespace matching_engine;

void print_usage() {
    std::cout << "Usage: matching_engine [mode] [options]\n";
    std::cout << "Modes:\n";
    std::cout << "  demo         - Run a simple demonstration\n";
    std::cout << "  benchmark    - Run performance benchmarks\n";
    std::cout << "  interactive  - Interactive trading session\n";
    std::cout << "  help         - Show this help message\n";
    std::cout << std::endl;
}

void run_demo() {
    std::cout << "=== Matching Engine Demo ===" << std::endl;
    
    // Create and start the matching engine
    MatchingEngine engine(4); // 4 worker threads
    
    // Set up event handler to print trades
    engine.set_event_callback([](const Event& event) {
        if (event.type == EventType::TRADE_EXECUTED) {
            std::cout << "TRADE: " << event.symbol 
                      << " Price: $" << price_to_double(event.trade_data.price)
                      << " Qty: " << event.trade_data.quantity
                      << " Buyer: " << event.trade_data.buyer_id
                      << " Seller: " << event.trade_data.seller_id << std::endl;
        }
    });
    
    engine.add_symbol("AAPL");
    engine.start();
    
    std::cout << "Engine started. Submitting sample orders..." << std::endl;
    
    // Submit some sample orders
    Price base_price = double_to_price(150.0); // $150.00
    
    // Buy orders
    engine.submit_order(1, "AAPL", Side::BUY, OrderType::LIMIT, base_price - 50, 1000);
    engine.submit_order(2, "AAPL", Side::BUY, OrderType::LIMIT, base_price - 25, 500);
    engine.submit_order(3, "AAPL", Side::BUY, OrderType::LIMIT, base_price, 200);
    
    // Sell orders
    engine.submit_order(4, "AAPL", Side::SELL, OrderType::LIMIT, base_price + 25, 300);
    engine.submit_order(5, "AAPL", Side::SELL, OrderType::LIMIT, base_price + 50, 800);
    
    // Market order that should match
    engine.submit_order(6, "AAPL", Side::SELL, OrderType::MARKET, 0, 150);
    
    // Wait for processing
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    
    // Show market depth
    auto depth = engine.get_market_depth("AAPL", 5);
    std::cout << "\nMarket Depth for AAPL:" << std::endl;
    std::cout << "Price\t\tQuantity" << std::endl;
    for (const auto& level : depth) {
        std::cout << "$" << price_to_double(level.price) << "\t\t" << level.total_quantity << std::endl;
    }
    
    std::cout << "\nBest Bid: $" << price_to_double(engine.get_best_bid("AAPL")) << std::endl;
    std::cout << "Best Ask: $" << price_to_double(engine.get_best_ask("AAPL")) << std::endl;
    
    // Show statistics
    std::cout << "\nEngine Statistics:" << std::endl;
    std::cout << "Total Orders Processed: " << engine.total_orders_processed() << std::endl;
    std::cout << "Total Trades: " << engine.total_trades() << std::endl;
    std::cout << "Orders/Second: " << engine.orders_per_second() << std::endl;
    
    engine.stop();
    std::cout << "Demo completed." << std::endl;
}

void run_benchmark() {
    std::cout << "=== Performance Benchmark ===" << std::endl;
    
    // Run latency benchmark
    std::cout << "Running latency benchmark..." << std::endl;
    auto latency_result = benchmark::quick_latency_test();
    
    std::cout << "\nLatency Results:" << std::endl;
    std::cout << "Average: " << latency_result.avg_order_latency << " ns" << std::endl;
    std::cout << "P95: " << latency_result.p95_order_latency << " ns" << std::endl;
    std::cout << "P99: " << latency_result.p99_order_latency << " ns" << std::endl;
    
    // Run throughput benchmark
    std::cout << "\nRunning throughput benchmark..." << std::endl;
    BacktestConfig throughput_config = benchmark::create_throughput_benchmark();
    throughput_config.test_duration = std::chrono::seconds(30); // Shorter for demo
    
    Backtester throughput_tester(throughput_config);
    auto throughput_result = throughput_tester.run_backtest();
    
    std::cout << "\nThroughput Results:" << std::endl;
    std::cout << "Orders/Second: " << throughput_result.orders_per_second << std::endl;
    std::cout << "Trades/Second: " << throughput_result.trades_per_second << std::endl;
    std::cout << "Total Orders: " << throughput_result.total_orders_processed << std::endl;
    std::cout << "Total Trades: " << throughput_result.total_trades_executed << std::endl;
}

void run_interactive() {
    std::cout << "=== Interactive Trading Session ===" << std::endl;
    
    MatchingEngine engine(2);
    engine.add_symbol("AAPL");
    
    // Set up event handler
    engine.set_event_callback([](const Event& event) {
        switch (event.type) {
            case EventType::ORDER_ACCEPTED:
                std::cout << "Order " << event.order_id << " accepted" << std::endl;
                break;
            case EventType::ORDER_REJECTED:
                std::cout << "Order " << event.order_id << " rejected" << std::endl;
                break;
            case EventType::TRADE_EXECUTED:
                std::cout << "TRADE: $" << price_to_double(event.trade_data.price)
                          << " x " << event.trade_data.quantity << std::endl;
                break;
            case EventType::ORDER_CANCELLED:
                std::cout << "Order " << event.order_id << " cancelled" << std::endl;
                break;
            default:
                break;
        }
    });
    
    engine.start();
    
    std::cout << "Interactive session started. Commands:" << std::endl;
    std::cout << "  buy <price> <quantity>   - Submit buy limit order" << std::endl;
    std::cout << "  sell <price> <quantity>  - Submit sell limit order" << std::endl;
    std::cout << "  market_buy <quantity>    - Submit market buy order" << std::endl;
    std::cout << "  market_sell <quantity>   - Submit market sell order" << std::endl;
    std::cout << "  cancel <order_id>        - Cancel order" << std::endl;
    std::cout << "  depth                    - Show market depth" << std::endl;
    std::cout << "  stats                    - Show statistics" << std::endl;
    std::cout << "  quit                     - Exit" << std::endl;
    
    std::string command;
    OrderId next_order_id = 1;
    
    while (std::cin >> command && command != "quit") {
        if (command == "buy") {
            double price;
            Quantity quantity;
            if (std::cin >> price >> quantity) {
                engine.submit_order(next_order_id++, "AAPL", Side::BUY, OrderType::LIMIT,
                                  double_to_price(price), quantity);
            }
        } else if (command == "sell") {
            double price;
            Quantity quantity;
            if (std::cin >> price >> quantity) {
                engine.submit_order(next_order_id++, "AAPL", Side::SELL, OrderType::LIMIT,
                                  double_to_price(price), quantity);
            }
        } else if (command == "market_buy") {
            Quantity quantity;
            if (std::cin >> quantity) {
                engine.submit_order(next_order_id++, "AAPL", Side::BUY, OrderType::MARKET,
                                  0, quantity);
            }
        } else if (command == "market_sell") {
            Quantity quantity;
            if (std::cin >> quantity) {
                engine.submit_order(next_order_id++, "AAPL", Side::SELL, OrderType::MARKET,
                                  0, quantity);
            }
        } else if (command == "cancel") {
            OrderId order_id;
            if (std::cin >> order_id) {
                engine.cancel_order(order_id, "AAPL");
            }
        } else if (command == "depth") {
            auto depth = engine.get_market_depth("AAPL", 10);
            std::cout << "\nMarket Depth:" << std::endl;
            for (const auto& level : depth) {
                std::cout << "$" << price_to_double(level.price) 
                          << " x " << level.total_quantity << std::endl;
            }
        } else if (command == "stats") {
            std::cout << "\nStatistics:" << std::endl;
            std::cout << "Orders Processed: " << engine.total_orders_processed() << std::endl;
            std::cout << "Trades Executed: " << engine.total_trades() << std::endl;
            std::cout << "Best Bid: $" << price_to_double(engine.get_best_bid("AAPL")) << std::endl;
            std::cout << "Best Ask: $" << price_to_double(engine.get_best_ask("AAPL")) << std::endl;
        } else {
            std::cout << "Unknown command: " << command << std::endl;
        }
        std::cout << "> ";
    }
    
    engine.stop();
    std::cout << "Interactive session ended." << std::endl;
}

int main(int argc, char* argv[]) {
    std::cout << "High-Performance C++ Matching Engine" << std::endl;
    std::cout << "Features: Nanosecond timestamps, Lock-free queues, Multi-threaded matching" << std::endl;
    std::cout << "=========================================================================\n" << std::endl;
    
    if (argc < 2) {
        run_demo();
        return 0;
    }
    
    std::string mode = argv[1];
    
    if (mode == "demo") {
        run_demo();
    } else if (mode == "benchmark") {
        run_benchmark();
    } else if (mode == "interactive") {
        run_interactive();
    } else if (mode == "help") {
        print_usage();
    } else {
        std::cout << "Unknown mode: " << mode << std::endl;
        print_usage();
        return 1;
    }
    
    return 0;
}
