#pragma once

#include "core/types.h"
#include "core/matching_engine.h"
#include "market_data/market_data_generator.h"
#include <vector>
#include <memory>
#include <functional>
#include <chrono>
#include <unordered_map>

namespace matching_engine {

// Performance metrics for backtesting
struct BacktestMetrics {
    // Latency metrics (in nanoseconds)
    uint64_t avg_order_latency{0};
    uint64_t p50_order_latency{0};
    uint64_t p95_order_latency{0};
    uint64_t p99_order_latency{0};
    uint64_t max_order_latency{0};
    
    // Throughput metrics
    uint64_t total_orders_processed{0};
    uint64_t total_trades_executed{0};
    uint64_t orders_per_second{0};
    uint64_t trades_per_second{0};
    
    // Market quality metrics
    double average_spread{0.0};
    double market_impact{0.0};
    uint64_t total_volume{0};
    
    // System metrics
    Timestamp total_test_duration{0};
    double cpu_utilization{0.0};
    uint64_t memory_usage_mb{0};
    
    // Error metrics
    uint64_t rejected_orders{0};
    uint64_t failed_cancellations{0};
    uint64_t timeout_errors{0};
    
    void reset() {
        *this = BacktestMetrics{};
    }
};

// Configuration for backtesting
struct BacktestConfig {
    // Test duration and data
    Timestamp test_duration{std::chrono::seconds(60)};
    std::vector<Symbol> symbols{"AAPL", "MSFT", "GOOGL"};
    
    // Engine configuration
    size_t num_worker_threads{std::thread::hardware_concurrency()};
    
    // Market data configuration
    TradingScenarioGenerator::ScenarioType scenario{TradingScenarioGenerator::ScenarioType::NORMAL_TRADING};
    double time_acceleration{1.0}; // 1x = real-time
    
    // Performance testing
    bool measure_latency{true};
    bool measure_throughput{true};
    bool measure_market_quality{true};
    
    // Output configuration
    bool save_results{true};
    std::string results_filename{"backtest_results.csv"};
    bool verbose_output{false};
};

// Individual order tracking for latency measurement
struct OrderTracker {
    OrderId id;
    Timestamp submit_time;
    Timestamp accept_time{Timestamp{0}};
    Timestamp fill_time{Timestamp{0}};
    bool is_filled{false};
    bool is_cancelled{false};
};

class Backtester {
private:
    BacktestConfig config_;
    std::unique_ptr<MatchingEngine> engine_;
    std::unique_ptr<TradingScenarioGenerator> scenario_generator_;
    std::unique_ptr<MarketDataReplayer> replayer_;
    
    // Metrics collection
    BacktestMetrics metrics_;
    std::vector<uint64_t> order_latencies_;
    std::unordered_map<OrderId, OrderTracker> order_trackers_;
    
    // Timing
    Timestamp test_start_time_;
    Timestamp test_end_time_;
    
    // Event handlers
    std::function<void(const Event&)> custom_event_handler_;

public:
    explicit Backtester(BacktestConfig config);
    ~Backtester() = default;
    
    // Non-copyable and non-movable
    Backtester(const Backtester&) = delete;
    Backtester& operator=(const Backtester&) = delete;
    Backtester(Backtester&&) = delete;
    Backtester& operator=(Backtester&&) = delete;
    
    // Main backtesting methods
    BacktestMetrics run_backtest();
    BacktestMetrics run_backtest_with_data(const std::vector<GeneratedOrder>& orders);
    BacktestMetrics run_backtest_from_file(const std::string& data_file);
    
    // Configuration
    void set_config(const BacktestConfig& config) { config_ = config; }
    const BacktestConfig& get_config() const { return config_; }
    
    // Custom event handling
    void set_event_handler(std::function<void(const Event&)> handler) {
        custom_event_handler_ = std::move(handler);
    }
    
    // Results analysis
    void print_results(const BacktestMetrics& metrics) const;
    bool save_results_to_file(const BacktestMetrics& metrics, const std::string& filename) const;
    
    // Performance analysis
    std::vector<uint64_t> get_latency_distribution() const { return order_latencies_; }
    BacktestMetrics get_current_metrics() const { return metrics_; }

private:
    // Internal methods
    void initialize_engine();
    void setup_event_handlers();
    void process_generated_orders(const std::vector<GeneratedOrder>& orders);
    void update_metrics();
    void calculate_final_metrics();
    
    // Event processing
    void handle_engine_event(const Event& event);
    void track_order_latency(const Event& event);
    void update_market_quality_metrics(const Event& event);
    
    // Utility methods
    uint64_t calculate_percentile(const std::vector<uint64_t>& values, double percentile) const;
    double calculate_cpu_utilization() const;
    uint64_t calculate_memory_usage() const;
};

// Utility class for running multiple backtests with different configurations
class BacktestSuite {
private:
    std::vector<BacktestConfig> configurations_;
    std::vector<BacktestMetrics> results_;

public:
    BacktestSuite() = default;
    
    // Configuration management
    void add_configuration(const BacktestConfig& config);
    void add_throughput_test(const std::vector<Symbol>& symbols, 
                           const std::vector<double>& order_rates);
    void add_latency_test(const std::vector<size_t>& thread_counts);
    void add_scenario_test(const std::vector<TradingScenarioGenerator::ScenarioType>& scenarios);
    
    // Run tests
    void run_all_tests();
    void run_parallel_tests();
    
    // Results
    const std::vector<BacktestMetrics>& get_results() const { return results_; }
    void print_comparison_report() const;
    bool save_comparison_report(const std::string& filename) const;
    
    // Analysis
    BacktestMetrics find_best_configuration_for_latency() const;
    BacktestMetrics find_best_configuration_for_throughput() const;
};

// Performance benchmark utilities
namespace benchmark {

// Standard benchmark configurations
BacktestConfig create_latency_benchmark();
BacktestConfig create_throughput_benchmark();
BacktestConfig create_stress_test_benchmark();
BacktestConfig create_market_quality_benchmark();

// Quick benchmark functions
BacktestMetrics quick_latency_test(size_t num_threads = 0);
BacktestMetrics quick_throughput_test(const std::vector<Symbol>& symbols);
BacktestMetrics stress_test(Timestamp duration = std::chrono::minutes(5));

// Comparison with reference implementations
struct BenchmarkComparison {
    std::string implementation_name;
    BacktestMetrics metrics;
    double relative_performance; // Compared to baseline
};

std::vector<BenchmarkComparison> compare_with_reference(
    const std::vector<std::string>& reference_names = {"baseline"});

} // namespace benchmark

} // namespace matching_engine
