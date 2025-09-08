#include "market_data/market_data_generator.h"
#include <iostream>
#include <fstream>
#include <iomanip>

using namespace matching_engine;

void print_usage() {
    std::cout << "Usage: market_data_generator [options]\n";
    std::cout << "Options:\n";
    std::cout << "  --symbol <symbol>        Symbol to generate data for (default: AAPL)\n";
    std::cout << "  --duration <seconds>     Duration in seconds (default: 60)\n";
    std::cout << "  --rate <orders/sec>      Order rate per second (default: 1000)\n";
    std::cout << "  --output <filename>      Output file (default: market_data.csv)\n";
    std::cout << "  --scenario <type>        Scenario type (0-6, default: 0)\n";
    std::cout << "  --seed <number>          Random seed (default: random)\n";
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

bool save_orders_to_csv(const std::vector<GeneratedOrder>& orders, const std::string& filename) {
    std::ofstream file(filename);
    if (!file.is_open()) {
        std::cerr << "Failed to open output file: " << filename << std::endl;
        return false;
    }
    
    // Write header
    file << "id,symbol,side,type,price,quantity,timestamp\n";
    
    // Write orders
    for (const auto& order : orders) {
        file << order.id << ","
             << order.symbol << ","
             << (order.side == Side::BUY ? "BUY" : "SELL") << ","
             << (order.type == OrderType::LIMIT ? "LIMIT" : "MARKET") << ","
             << order.price << ","
             << order.quantity << ","
             << order.timestamp.count() << "\n";
    }
    
    return true;
}

int main(int argc, char* argv[]) {
    // Default parameters
    std::string symbol = "AAPL";
    int duration_seconds = 60;
    double order_rate = 1000.0;
    std::string output_file = "market_data.csv";
    int scenario_type = 0;
    uint64_t seed = 0;
    
    // Parse command line arguments
    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        
        if (arg == "--help") {
            print_usage();
            return 0;
        } else if (arg == "--symbol" && i + 1 < argc) {
            symbol = argv[++i];
        } else if (arg == "--duration" && i + 1 < argc) {
            duration_seconds = std::stoi(argv[++i]);
        } else if (arg == "--rate" && i + 1 < argc) {
            order_rate = std::stod(argv[++i]);
        } else if (arg == "--output" && i + 1 < argc) {
            output_file = argv[++i];
        } else if (arg == "--scenario" && i + 1 < argc) {
            scenario_type = std::stoi(argv[++i]);
        } else if (arg == "--seed" && i + 1 < argc) {
            seed = std::stoull(argv[++i]);
        } else {
            std::cerr << "Unknown argument: " << arg << std::endl;
            print_usage();
            return 1;
        }
    }
    
    std::cout << "Generating market data..." << std::endl;
    std::cout << "Symbol: " << symbol << std::endl;
    std::cout << "Duration: " << duration_seconds << " seconds" << std::endl;
    std::cout << "Order Rate: " << order_rate << " orders/second" << std::endl;
    std::cout << "Scenario: " << scenario_type << std::endl;
    std::cout << "Output: " << output_file << std::endl;
    
    // Create market data generator
    MarketDataConfig config = TradingScenarioGenerator::get_scenario_config(
        parse_scenario_type(scenario_type), symbol);
    config.order_rate_per_second = order_rate;
    
    MarketDataGenerator generator(config, seed);
    
    // Generate orders
    auto duration = std::chrono::seconds(duration_seconds);
    auto orders = generator.generate_orders_for_period(duration);
    
    std::cout << "Generated " << orders.size() << " orders" << std::endl;
    
    // Save to file
    if (save_orders_to_csv(orders, output_file)) {
        std::cout << "Data saved to: " << output_file << std::endl;
    } else {
        std::cerr << "Failed to save data" << std::endl;
        return 1;
    }
    
    // Print some statistics
    size_t buy_orders = 0, sell_orders = 0;
    size_t limit_orders = 0, market_orders = 0;
    Price min_price = std::numeric_limits<Price>::max();
    Price max_price = 0;
    Quantity total_quantity = 0;
    
    for (const auto& order : orders) {
        if (order.side == Side::BUY) buy_orders++;
        else sell_orders++;
        
        if (order.type == OrderType::LIMIT) limit_orders++;
        else market_orders++;
        
        if (order.price > 0) {
            min_price = std::min(min_price, order.price);
            max_price = std::max(max_price, order.price);
        }
        
        total_quantity += order.quantity;
    }
    
    std::cout << "\nStatistics:" << std::endl;
    std::cout << "Buy Orders: " << buy_orders << " (" 
              << std::fixed << std::setprecision(1) 
              << (100.0 * buy_orders / orders.size()) << "%)" << std::endl;
    std::cout << "Sell Orders: " << sell_orders << " (" 
              << (100.0 * sell_orders / orders.size()) << "%)" << std::endl;
    std::cout << "Limit Orders: " << limit_orders << " (" 
              << (100.0 * limit_orders / orders.size()) << "%)" << std::endl;
    std::cout << "Market Orders: " << market_orders << " (" 
              << (100.0 * market_orders / orders.size()) << "%)" << std::endl;
    
    if (min_price != std::numeric_limits<Price>::max()) {
        std::cout << "Price Range: $" << std::setprecision(2)
                  << price_to_double(min_price) << " - $" 
                  << price_to_double(max_price) << std::endl;
    }
    
    std::cout << "Total Quantity: " << total_quantity << std::endl;
    std::cout << "Average Quantity: " << (total_quantity / orders.size()) << std::endl;
    
    return 0;
}
