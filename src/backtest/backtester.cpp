#include "backtest/backtester.h"
#include <algorithm>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <thread>

#ifdef __linux__
#include <sys/resource.h>
#include <sys/time.h>
#elif defined(__APPLE__)
#include <mach/mach.h>
#include <sys/resource.h>
#endif

namespace matching_engine {

Backtester::Backtester(BacktestConfig config) : config_(std::move(config)) {
    initialize_engine();
}

BacktestMetrics Backtester::run_backtest() {
    if (config_.verbose_output) {
        std::cout << "Starting backtest with scenario: " 
                  << static_cast<int>(config_.scenario) << std::endl;
    }
    
    // Reset metrics
    metrics_.reset();
    order_latencies_.clear();
    order_trackers_.clear();
    
    // Initialize scenario generator
    scenario_generator_ = std::make_unique<TradingScenarioGenerator>(config_.symbols);
    scenario_generator_->set_scenario(config_.scenario, config_.test_duration);
    
    // Start the matching engine
    test_start_time_ = get_current_timestamp();
    engine_->start();
    
    // Generate and process orders
    Timestamp current_time = test_start_time_;
    Timestamp end_time = test_start_time_ + config_.test_duration;
    
    while (current_time < end_time) {
        // Generate orders for current time slice
        auto orders = scenario_generator_->generate_scenario_orders(current_time);
        process_generated_orders(orders);
        
        // Advance time
        auto time_slice = std::chrono::microseconds(100); // 100μs time slices
        current_time += time_slice;
        
        // Update metrics periodically
        if ((current_time - test_start_time_).count() % 1000000000 == 0) { // Every second
            update_metrics();
        }
        
        // Small delay to prevent overwhelming the system
        if (config_.time_acceleration <= 1.0) {
            std::this_thread::sleep_for(std::chrono::microseconds(
                static_cast<long>(100 / config_.time_acceleration)));
        }
    }
    
    test_end_time_ = get_current_timestamp();
    
    // Stop the engine and calculate final metrics
    engine_->stop();
    calculate_final_metrics();
    
    if (config_.verbose_output) {
        print_results(metrics_);
    }
    
    if (config_.save_results) {
        save_results_to_file(metrics_, config_.results_filename);
    }
    
    return metrics_;
}

BacktestMetrics Backtester::run_backtest_with_data(const std::vector<GeneratedOrder>& orders) {
    metrics_.reset();
    order_latencies_.clear();
    order_trackers_.clear();
    
    test_start_time_ = get_current_timestamp();
    engine_->start();
    
    process_generated_orders(orders);
    
    // Wait a bit for all orders to be processed
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    
    test_end_time_ = get_current_timestamp();
    engine_->stop();
    calculate_final_metrics();
    
    return metrics_;
}

BacktestMetrics Backtester::run_backtest_from_file(const std::string& data_file) {
    replayer_ = std::make_unique<MarketDataReplayer>();
    if (!replayer_->load_from_file(data_file)) {
        std::cerr << "Failed to load data from file: " << data_file << std::endl;
        return metrics_;
    }
    
    metrics_.reset();
    order_latencies_.clear();
    order_trackers_.clear();
    
    test_start_time_ = get_current_timestamp();
    engine_->start();
    
    replayer_->start_replay(test_start_time_);
    replayer_->set_time_acceleration(config_.time_acceleration);
    
    Timestamp current_time = test_start_time_;
    while (replayer_->has_more_data()) {
        auto orders = replayer_->get_orders_until(current_time);
        process_generated_orders(orders);
        
        current_time += std::chrono::milliseconds(10); // 10ms time slices
        std::this_thread::sleep_for(std::chrono::microseconds(
            static_cast<long>(10000 / config_.time_acceleration)));
    }
    
    test_end_time_ = get_current_timestamp();
    engine_->stop();
    calculate_final_metrics();
    
    return metrics_;
}

void Backtester::initialize_engine() {
    engine_ = std::make_unique<MatchingEngine>(config_.num_worker_threads);
    setup_event_handlers();
    
    // Add symbols to the engine
    for (const auto& symbol : config_.symbols) {
        engine_->add_symbol(symbol);
    }
}

void Backtester::setup_event_handlers() {
    engine_->set_event_callback([this](const Event& event) {
        handle_engine_event(event);
        if (custom_event_handler_) {
            custom_event_handler_(event);
        }
    });
}

void Backtester::process_generated_orders(const std::vector<GeneratedOrder>& orders) {
    for (const auto& order : orders) {
        // Track order for latency measurement
        if (config_.measure_latency) {
            OrderTracker tracker;
            tracker.id = order.id;
            tracker.submit_time = get_current_timestamp();
            order_trackers_[order.id] = tracker;
        }
        
        // Submit order to engine
        bool submitted = false;
        if (order.type == OrderType::MARKET) {
            submitted = engine_->submit_order(order.id, order.symbol, order.side, 
                                            order.type, 0, order.quantity);
        } else {
            submitted = engine_->submit_order(order.id, order.symbol, order.side, 
                                            order.type, order.price, order.quantity);
        }
        
        if (!submitted) {
            metrics_.rejected_orders++;
        }
        
        // Handle cancellations
        if (order.should_cancel && order.cancel_time > order.timestamp) {
            // Schedule cancellation (simplified - in real implementation, 
            // you'd use a timer or scheduler)
            if (get_current_timestamp() >= order.cancel_time) {
                engine_->cancel_order(order.id, order.symbol);
            }
        }
    }
}

void Backtester::handle_engine_event(const Event& event) {
    if (config_.measure_latency) {
        track_order_latency(event);
    }
    
    if (config_.measure_market_quality) {
        update_market_quality_metrics(event);
    }
    
    // Update basic counters
    switch (event.type) {
        case EventType::TRADE_EXECUTED:
            metrics_.total_trades_executed++;
            metrics_.total_volume += event.trade_data.quantity;
            break;
        case EventType::ORDER_ACCEPTED:
            metrics_.total_orders_processed++;
            break;
        case EventType::ORDER_REJECTED:
            metrics_.rejected_orders++;
            break;
        case EventType::ORDER_CANCELLED:
            // Track successful cancellations
            break;
        default:
            break;
    }
}

void Backtester::track_order_latency(const Event& event) {
    auto it = order_trackers_.find(event.order_id);
    if (it == order_trackers_.end()) {
        return;
    }
    
    OrderTracker& tracker = it->second;
    Timestamp current_time = get_current_timestamp();
    
    switch (event.type) {
        case EventType::ORDER_ACCEPTED:
            tracker.accept_time = current_time;
            break;
        case EventType::TRADE_EXECUTED:
            if (!tracker.is_filled) {
                tracker.fill_time = current_time;
                tracker.is_filled = true;
                
                // Calculate end-to-end latency
                uint64_t latency = (tracker.fill_time - tracker.submit_time).count();
                order_latencies_.push_back(latency);
            }
            break;
        case EventType::ORDER_CANCELLED:
            tracker.is_cancelled = true;
            order_trackers_.erase(it);
            break;
        default:
            break;
    }
}

void Backtester::update_market_quality_metrics(const Event& event) {
    if (event.type == EventType::TRADE_EXECUTED) {
        // Calculate spread at time of trade
        Price best_bid = engine_->get_best_bid(event.symbol);
        Price best_ask = engine_->get_best_ask(event.symbol);
        
        if (best_bid > 0 && best_ask > 0) {
            double spread = price_to_double(best_ask - best_bid);
            metrics_.average_spread = (metrics_.average_spread * metrics_.total_trades_executed + spread) 
                                    / (metrics_.total_trades_executed + 1);
        }
    }
}

void Backtester::update_metrics() {
    if (engine_) {
        metrics_.total_orders_processed = engine_->total_orders_processed();
        metrics_.total_trades_executed = engine_->total_trades();
        metrics_.orders_per_second = engine_->orders_per_second();
    }
}

void Backtester::calculate_final_metrics() {
    metrics_.total_test_duration = test_end_time_ - test_start_time_;
    
    // Calculate latency percentiles
    if (!order_latencies_.empty()) {
        std::sort(order_latencies_.begin(), order_latencies_.end());
        
        metrics_.avg_order_latency = std::accumulate(order_latencies_.begin(), 
                                                   order_latencies_.end(), 0ULL) / order_latencies_.size();
        metrics_.p50_order_latency = calculate_percentile(order_latencies_, 0.5);
        metrics_.p95_order_latency = calculate_percentile(order_latencies_, 0.95);
        metrics_.p99_order_latency = calculate_percentile(order_latencies_, 0.99);
        metrics_.max_order_latency = order_latencies_.back();
    }
    
    // Calculate throughput
    double duration_seconds = metrics_.total_test_duration.count() / 1e9;
    if (duration_seconds > 0) {
        metrics_.orders_per_second = static_cast<uint64_t>(metrics_.total_orders_processed / duration_seconds);
        metrics_.trades_per_second = static_cast<uint64_t>(metrics_.total_trades_executed / duration_seconds);
    }
    
    // Calculate system metrics
    metrics_.cpu_utilization = calculate_cpu_utilization();
    metrics_.memory_usage_mb = calculate_memory_usage();
}

uint64_t Backtester::calculate_percentile(const std::vector<uint64_t>& values, double percentile) const {
    if (values.empty()) return 0;
    
    size_t index = static_cast<size_t>(percentile * (values.size() - 1));
    return values[index];
}

double Backtester::calculate_cpu_utilization() const {
    // Simplified CPU utilization calculation
    // In a real implementation, you'd track CPU usage during the test
    return 0.0; // Placeholder
}

uint64_t Backtester::calculate_memory_usage() const {
#ifdef __linux__
    struct rusage usage;
    if (getrusage(RUSAGE_SELF, &usage) == 0) {
        return usage.ru_maxrss; // KB on Linux
    }
#elif defined(__APPLE__)
    struct rusage usage;
    if (getrusage(RUSAGE_SELF, &usage) == 0) {
        return usage.ru_maxrss / 1024; // Convert bytes to KB
    }
#endif
    return 0;
}

void Backtester::print_results(const BacktestMetrics& metrics) const {
    std::cout << "\n=== Backtest Results ===" << std::endl;
    std::cout << "Test Duration: " << metrics.total_test_duration.count() / 1e6 << " ms" << std::endl;
    std::cout << "Total Orders: " << metrics.total_orders_processed << std::endl;
    std::cout << "Total Trades: " << metrics.total_trades_executed << std::endl;
    std::cout << "Rejected Orders: " << metrics.rejected_orders << std::endl;
    std::cout << "\nThroughput:" << std::endl;
    std::cout << "  Orders/sec: " << metrics.orders_per_second << std::endl;
    std::cout << "  Trades/sec: " << metrics.trades_per_second << std::endl;
    
    if (config_.measure_latency && metrics.avg_order_latency > 0) {
        std::cout << "\nLatency (nanoseconds):" << std::endl;
        std::cout << "  Average: " << metrics.avg_order_latency << std::endl;
        std::cout << "  P50: " << metrics.p50_order_latency << std::endl;
        std::cout << "  P95: " << metrics.p95_order_latency << std::endl;
        std::cout << "  P99: " << metrics.p99_order_latency << std::endl;
        std::cout << "  Max: " << metrics.max_order_latency << std::endl;
    }
    
    if (config_.measure_market_quality) {
        std::cout << "\nMarket Quality:" << std::endl;
        std::cout << "  Average Spread: $" << std::fixed << std::setprecision(4) 
                  << metrics.average_spread << std::endl;
        std::cout << "  Total Volume: " << metrics.total_volume << std::endl;
    }
    
    std::cout << "\nSystem Resources:" << std::endl;
    std::cout << "  Memory Usage: " << metrics.memory_usage_mb << " MB" << std::endl;
    std::cout << "========================\n" << std::endl;
}

bool Backtester::save_results_to_file(const BacktestMetrics& metrics, const std::string& filename) const {
    std::ofstream file(filename);
    if (!file.is_open()) {
        return false;
    }
    
    // Write CSV header
    file << "metric,value\n";
    file << "test_duration_ns," << metrics.total_test_duration.count() << "\n";
    file << "total_orders," << metrics.total_orders_processed << "\n";
    file << "total_trades," << metrics.total_trades_executed << "\n";
    file << "rejected_orders," << metrics.rejected_orders << "\n";
    file << "orders_per_second," << metrics.orders_per_second << "\n";
    file << "trades_per_second," << metrics.trades_per_second << "\n";
    file << "avg_latency_ns," << metrics.avg_order_latency << "\n";
    file << "p50_latency_ns," << metrics.p50_order_latency << "\n";
    file << "p95_latency_ns," << metrics.p95_order_latency << "\n";
    file << "p99_latency_ns," << metrics.p99_order_latency << "\n";
    file << "max_latency_ns," << metrics.max_order_latency << "\n";
    file << "average_spread," << metrics.average_spread << "\n";
    file << "total_volume," << metrics.total_volume << "\n";
    file << "memory_usage_mb," << metrics.memory_usage_mb << "\n";
    
    return true;
}

// BacktestSuite implementation
void BacktestSuite::add_configuration(const BacktestConfig& config) {
    configurations_.push_back(config);
}

void BacktestSuite::add_throughput_test(const std::vector<Symbol>& symbols, 
                                       const std::vector<double>& order_rates) {
    for (double rate : order_rates) {
        BacktestConfig config;
        config.symbols = symbols;
        config.test_duration = std::chrono::seconds(60);
        config.scenario = TradingScenarioGenerator::ScenarioType::NORMAL_TRADING;
        config.measure_throughput = true;
        config.measure_latency = false;
        config.results_filename = "throughput_" + std::to_string(static_cast<int>(rate)) + ".csv";
        configurations_.push_back(config);
    }
}

void BacktestSuite::add_latency_test(const std::vector<size_t>& thread_counts) {
    for (size_t threads : thread_counts) {
        BacktestConfig config;
        config.num_worker_threads = threads;
        config.test_duration = std::chrono::seconds(30);
        config.scenario = TradingScenarioGenerator::ScenarioType::NORMAL_TRADING;
        config.measure_latency = true;
        config.measure_throughput = false;
        config.results_filename = "latency_" + std::to_string(threads) + "threads.csv";
        configurations_.push_back(config);
    }
}

void BacktestSuite::add_scenario_test(const std::vector<TradingScenarioGenerator::ScenarioType>& scenarios) {
    for (auto scenario : scenarios) {
        BacktestConfig config;
        config.scenario = scenario;
        config.test_duration = std::chrono::seconds(60);
        config.measure_latency = true;
        config.measure_throughput = true;
        config.measure_market_quality = true;
        config.results_filename = "scenario_" + std::to_string(static_cast<int>(scenario)) + ".csv";
        configurations_.push_back(config);
    }
}

void BacktestSuite::run_all_tests() {
    results_.clear();
    results_.reserve(configurations_.size());
    
    for (const auto& config : configurations_) {
        std::cout << "Running test configuration..." << std::endl;
        Backtester backtester(config);
        BacktestMetrics result = backtester.run_backtest();
        results_.push_back(result);
    }
}

void BacktestSuite::run_parallel_tests() {
    results_.clear();
    results_.resize(configurations_.size());
    
    std::vector<std::thread> threads;
    
    for (size_t i = 0; i < configurations_.size(); ++i) {
        threads.emplace_back([this, i]() {
            Backtester backtester(configurations_[i]);
            results_[i] = backtester.run_backtest();
        });
    }
    
    for (auto& thread : threads) {
        thread.join();
    }
}

void BacktestSuite::print_comparison_report() const {
    std::cout << "\n=== Benchmark Comparison Report ===" << std::endl;
    std::cout << std::setw(20) << "Configuration" 
              << std::setw(15) << "Orders/sec"
              << std::setw(15) << "Trades/sec"
              << std::setw(15) << "Avg Latency"
              << std::setw(15) << "P99 Latency" << std::endl;
    std::cout << std::string(80, '-') << std::endl;
    
    for (size_t i = 0; i < results_.size(); ++i) {
        const auto& result = results_[i];
        std::cout << std::setw(20) << ("Config " + std::to_string(i))
                  << std::setw(15) << result.orders_per_second
                  << std::setw(15) << result.trades_per_second
                  << std::setw(15) << result.avg_order_latency
                  << std::setw(15) << result.p99_order_latency << std::endl;
    }
    std::cout << std::string(80, '=') << std::endl;
}

bool BacktestSuite::save_comparison_report(const std::string& filename) const {
    std::ofstream file(filename);
    if (!file.is_open()) {
        return false;
    }
    
    // Write CSV header
    file << "config_id,orders_per_second,trades_per_second,avg_latency_ns,p99_latency_ns,total_orders,total_trades\n";
    
    for (size_t i = 0; i < results_.size(); ++i) {
        const auto& result = results_[i];
        file << i << ","
             << result.orders_per_second << ","
             << result.trades_per_second << ","
             << result.avg_order_latency << ","
             << result.p99_order_latency << ","
             << result.total_orders_processed << ","
             << result.total_trades_executed << "\n";
    }
    
    return true;
}

BacktestMetrics BacktestSuite::find_best_configuration_for_latency() const {
    if (results_.empty()) {
        return BacktestMetrics{};
    }
    
    auto best = std::min_element(results_.begin(), results_.end(),
        [](const BacktestMetrics& a, const BacktestMetrics& b) {
            return a.avg_order_latency < b.avg_order_latency;
        });
    
    return *best;
}

BacktestMetrics BacktestSuite::find_best_configuration_for_throughput() const {
    if (results_.empty()) {
        return BacktestMetrics{};
    }
    
    auto best = std::max_element(results_.begin(), results_.end(),
        [](const BacktestMetrics& a, const BacktestMetrics& b) {
            return a.orders_per_second < b.orders_per_second;
        });
    
    return *best;
}

// Benchmark utility functions
namespace benchmark {

BacktestConfig create_latency_benchmark() {
    BacktestConfig config;
    config.test_duration = std::chrono::seconds(30);
    config.symbols = {"AAPL"};
    config.scenario = TradingScenarioGenerator::ScenarioType::NORMAL_TRADING;
    config.measure_latency = true;
    config.measure_throughput = false;
    config.measure_market_quality = false;
    config.verbose_output = true;
    return config;
}

BacktestConfig create_throughput_benchmark() {
    BacktestConfig config;
    config.test_duration = std::chrono::minutes(2);
    config.symbols = {"AAPL", "MSFT", "GOOGL", "AMZN", "TSLA"};
    config.scenario = TradingScenarioGenerator::ScenarioType::HIGH_VOLATILITY;
    config.measure_latency = false;
    config.measure_throughput = true;
    config.measure_market_quality = false;
    config.verbose_output = true;
    return config;
}

BacktestConfig create_stress_test_benchmark() {
    BacktestConfig config;
    config.test_duration = std::chrono::minutes(5);
    config.symbols = {"AAPL", "MSFT", "GOOGL", "AMZN", "TSLA", "META", "NVDA", "NFLX"};
    config.scenario = TradingScenarioGenerator::ScenarioType::FLASH_CRASH;
    config.measure_latency = true;
    config.measure_throughput = true;
    config.measure_market_quality = true;
    config.verbose_output = true;
    return config;
}

BacktestConfig create_market_quality_benchmark() {
    BacktestConfig config;
    config.test_duration = std::chrono::minutes(3);
    config.symbols = {"AAPL", "MSFT", "GOOGL"};
    config.scenario = TradingScenarioGenerator::ScenarioType::NORMAL_TRADING;
    config.measure_latency = false;
    config.measure_throughput = false;
    config.measure_market_quality = true;
    config.verbose_output = true;
    return config;
}

BacktestMetrics quick_latency_test(size_t num_threads) {
    BacktestConfig config = create_latency_benchmark();
    if (num_threads > 0) {
        config.num_worker_threads = num_threads;
    }
    
    Backtester backtester(config);
    return backtester.run_backtest();
}

BacktestMetrics quick_throughput_test(const std::vector<Symbol>& symbols) {
    BacktestConfig config = create_throughput_benchmark();
    config.symbols = symbols;
    config.test_duration = std::chrono::seconds(60); // Shorter for quick test
    
    Backtester backtester(config);
    return backtester.run_backtest();
}

BacktestMetrics stress_test(Timestamp duration) {
    BacktestConfig config = create_stress_test_benchmark();
    config.test_duration = duration;
    
    Backtester backtester(config);
    return backtester.run_backtest();
}

std::vector<BenchmarkComparison> compare_with_reference(const std::vector<std::string>& reference_names) {
    std::vector<BenchmarkComparison> comparisons;
    
    // Run our implementation
    BacktestMetrics our_result = quick_latency_test();
    
    for (const auto& ref_name : reference_names) {
        BenchmarkComparison comparison;
        comparison.implementation_name = ref_name;
        
        // In a real implementation, you'd run the reference implementation here
        // For now, we'll use placeholder values
        comparison.metrics = our_result; // Placeholder
        comparison.relative_performance = 1.0; // Baseline
        
        comparisons.push_back(comparison);
    }
    
    return comparisons;
}

} // namespace benchmark

} // namespace matching_engine
