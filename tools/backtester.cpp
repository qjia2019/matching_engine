#include "backtest/backtester.h"
#include <iostream>
#include <vector>
#include <string>

using namespace matching_engine;

void print_usage() {
    std::cout << "Usage: backtester [options]\n";
    std::cout << "Options:\n";
    std::cout << "  --data <filename>        Input data file (CSV format)\n";
    std::cout << "  --duration <seconds>     Test duration in seconds (default: 60)\n";
    std::cout << "  --threads <count>        Number of worker threads (default: auto)\n";
    std::cout << "  --symbols <list>         Comma-separated symbol list (default: AAPL,MSFT,GOOGL)\n";
    std::cout << "  --scenario <type>        Scenario type (0-6, default: 0)\n";
    std::cout << "  --acceleration <factor>  Time acceleration factor (default: 1.0)\n";
    std::cout << "  --output <filename>      Output results file (default: results.csv)\n";
    std::cout << "  --benchmark <type>       Run predefined benchmark (latency|throughput|stress)\n";
    std::cout << "  --verbose                Verbose output\n";
    std::cout << "  --help                   Show this help\n";
    std::cout << "\nScenario types:\n";
    std::cout << "  0 - Normal Trading\n";
    std::cout << "  1 - High Volatility\n";
    std::cout << "  2 - Trending Up\n";
    std::cout << "  3 - Trending Down\n";
    std::cout << "  4 - Flash Crash\n";
    std::cout << "  5 - Market Open\n";
    std::cout << "  6 - Market Close\n";
}

TradingScenarioGenerator::ScenarioType parse_scenario_type(int type) {
    switch (type) {
        case 0: return TradingScenarioGenerator::ScenarioType::NORMAL_TRADING;
        case 1: return TradingScenarioGenerator::ScenarioType::HIGH_VOLATILITY;
        case 2: return TradingScenarioGenerator::ScenarioType::TRENDING_UP;
        case 3: return TradingScenarioGenerator::ScenarioType::TRENDING_DOWN;
        case 4: return TradingScenarioGenerator::ScenarioType::FLASH_CRASH;
        case 5: return TradingScenarioGenerator::ScenarioType::MARKET_OPEN;
        case 6: return TradingScenarioGenerator::ScenarioType::MARKET_CLOSE;
        default: return TradingScenarioGenerator::ScenarioType::NORMAL_TRADING;
    }
}

std::vector<std::string> split_string(const std::string& str, char delimiter) {
    std::vector<std::string> result;
    std::stringstream ss(str);
    std::string item;
    
    while (std::getline(ss, item, delimiter)) {
        result.push_back(item);
    }
    
    return result;
}

void run_benchmark_suite() {
    std::cout << "=== Comprehensive Benchmark Suite ===" << std::endl;
    
    BacktestSuite suite;
    
    // Add latency tests with different thread counts
    std::cout << "Adding latency benchmark configurations..." << std::endl;
    for (size_t threads : {1, 2, 4, 8}) {
        BacktestConfig config = benchmark::create_latency_benchmark();
        config.num_worker_threads = threads;
        config.results_filename = "latency_" + std::to_string(threads) + "threads.csv";
        suite.add_configuration(config);
    }
    
    // Add throughput tests with different symbol counts
    std::cout << "Adding throughput benchmark configurations..." << std::endl;
    std::vector<std::vector<std::string>> symbol_sets = {
        {"AAPL"},
        {"AAPL", "MSFT"},
        {"AAPL", "MSFT", "GOOGL", "AMZN"},
        {"AAPL", "MSFT", "GOOGL", "AMZN", "TSLA", "META", "NVDA", "NFLX"}
    };
    
    for (const auto& symbols : symbol_sets) {
        BacktestConfig config = benchmark::create_throughput_benchmark();
        config.symbols = symbols;
        config.results_filename = "throughput_" + std::to_string(symbols.size()) + "symbols.csv";
        suite.add_configuration(config);
    }
    
    std::cout << "Running all benchmark configurations..." << std::endl;
    suite.run_all_tests();
    
    std::cout << "Generating comparison report..." << std::endl;
    suite.print_comparison_report();
    suite.save_comparison_report("benchmark_comparison.csv");
}

int main(int argc, char* argv[]) {
    // Default parameters
    std::string data_file;
    int duration_seconds = 60;
    size_t num_threads = 0; // 0 means auto-detect
    std::vector<std::string> symbols = {"AAPL", "MSFT", "GOOGL"};
    int scenario_type = 0;
    double time_acceleration = 1.0;
    std::string output_file = "results.csv";
    std::string benchmark_type;
    bool verbose = false;
    bool run_full_suite = false;
    
    // Parse command line arguments
    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        
        if (arg == "--help") {
            print_usage();
            return 0;
        } else if (arg == "--data" && i + 1 < argc) {
            data_file = argv[++i];
        } else if (arg == "--duration" && i + 1 < argc) {
            duration_seconds = std::stoi(argv[++i]);
        } else if (arg == "--threads" && i + 1 < argc) {
            num_threads = std::stoul(argv[++i]);
        } else if (arg == "--symbols" && i + 1 < argc) {
            std::string symbols_str = argv[++i];
            symbols = split_string(symbols_str, ',');
        } else if (arg == "--scenario" && i + 1 < argc) {
            scenario_type = std::stoi(argv[++i]);
        } else if (arg == "--acceleration" && i + 1 < argc) {
            time_acceleration = std::stod(argv[++i]);
        } else if (arg == "--output" && i + 1 < argc) {
            output_file = argv[++i];
        } else if (arg == "--benchmark" && i + 1 < argc) {
            benchmark_type = argv[++i];
        } else if (arg == "--verbose") {
            verbose = true;
        } else if (arg == "--suite") {
            run_full_suite = true;
        } else {
            std::cerr << "Unknown argument: " << arg << std::endl;
            print_usage();
            return 1;
        }
    }
    
    if (run_full_suite) {
        run_benchmark_suite();
        return 0;
    }
    
    // Create backtest configuration
    BacktestConfig config;
    config.test_duration = std::chrono::seconds(duration_seconds);
    config.symbols = symbols;
    config.scenario = parse_scenario_type(scenario_type);
    config.time_acceleration = time_acceleration;
    config.results_filename = output_file;
    config.verbose_output = verbose;
    
    if (num_threads > 0) {
        config.num_worker_threads = num_threads;
    }
    
    // Handle predefined benchmarks
    if (!benchmark_type.empty()) {
        if (benchmark_type == "latency") {
            config = benchmark::create_latency_benchmark();
        } else if (benchmark_type == "throughput") {
            config = benchmark::create_throughput_benchmark();
        } else if (benchmark_type == "stress") {
            config = benchmark::create_stress_test_benchmark();
        } else {
            std::cerr << "Unknown benchmark type: " << benchmark_type << std::endl;
            return 1;
        }
        config.verbose_output = verbose;
        config.results_filename = output_file;
    }
    
    std::cout << "Starting backtest..." << std::endl;
    std::cout << "Configuration:" << std::endl;
    std::cout << "  Duration: " << duration_seconds << " seconds" << std::endl;
    std::cout << "  Threads: " << (num_threads == 0 ? std::thread::hardware_concurrency() : num_threads) << std::endl;
    std::cout << "  Symbols: ";
    for (size_t i = 0; i < symbols.size(); ++i) {
        std::cout << symbols[i];
        if (i < symbols.size() - 1) std::cout << ", ";
    }
    std::cout << std::endl;
    std::cout << "  Scenario: " << scenario_type << std::endl;
    std::cout << "  Time Acceleration: " << time_acceleration << "x" << std::endl;
    
    // Create and run backtester
    Backtester backtester(config);
    
    BacktestMetrics results;
    if (!data_file.empty()) {
        std::cout << "  Data File: " << data_file << std::endl;
        results = backtester.run_backtest_from_file(data_file);
    } else {
        results = backtester.run_backtest();
    }
    
    std::cout << "\nBacktest completed successfully!" << std::endl;
    
    // Print summary
    std::cout << "\n=== Summary ===" << std::endl;
    std::cout << "Orders Processed: " << results.total_orders_processed << std::endl;
    std::cout << "Trades Executed: " << results.total_trades_executed << std::endl;
    std::cout << "Orders/Second: " << results.orders_per_second << std::endl;
    std::cout << "Trades/Second: " << results.trades_per_second << std::endl;
    
    if (results.avg_order_latency > 0) {
        std::cout << "Average Latency: " << results.avg_order_latency << " ns" << std::endl;
        std::cout << "P95 Latency: " << results.p95_order_latency << " ns" << std::endl;
        std::cout << "P99 Latency: " << results.p99_order_latency << " ns" << std::endl;
    }
    
    std::cout << "Results saved to: " << output_file << std::endl;
    
    return 0;
}
