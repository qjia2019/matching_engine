#pragma once

#include "core/types.h"
#include <random>
#include <vector>
#include <functional>

namespace matching_engine {

// Configuration for market data generation
struct MarketDataConfig {
    Symbol symbol;
    Price initial_price{100000}; // $10.00 in fixed-point
    Price min_price{10000};      // $1.00
    Price max_price{1000000};    // $100.00
    
    // Order generation parameters
    double order_rate_per_second{1000.0};
    double cancel_rate{0.1};  // 10% of orders get cancelled
    double market_order_rate{0.05}; // 5% market orders
    
    // Price movement parameters
    double volatility{0.001}; // 0.1% volatility per tick
    double trend{0.0};        // No trend by default
    
    // Quantity parameters
    Quantity min_quantity{100};
    Quantity max_quantity{10000};
    
    // Spread parameters
    Price min_spread{10}; // $0.001
    Price max_spread{100}; // $0.01
    
    MarketDataConfig(Symbol sym) : symbol(std::move(sym)) {}
};

// Generated order data
struct GeneratedOrder {
    OrderId id;
    Symbol symbol;
    Side side;
    OrderType type;
    Price price;
    Quantity quantity;
    Timestamp timestamp;
    
    // Additional metadata for simulation
    bool should_cancel{false};
    Timestamp cancel_time{Timestamp{0}};
};

class MarketDataGenerator {
private:
    MarketDataConfig config_;
    std::mt19937_64 rng_;
    std::uniform_real_distribution<double> uniform_dist_;
    std::normal_distribution<double> normal_dist_;
    
    // Current market state
    Price current_price_;
    Price current_bid_;
    Price current_ask_;
    
    // Order ID generation
    std::atomic<OrderId> next_order_id_{1};
    
    // Statistics
    uint64_t total_orders_generated_{0};
    uint64_t total_trades_generated_{0};

public:
    explicit MarketDataGenerator(MarketDataConfig config, uint64_t seed = 0);
    
    // Non-copyable and non-movable to avoid issues with random number generator
    MarketDataGenerator(const MarketDataGenerator&) = delete;
    MarketDataGenerator& operator=(const MarketDataGenerator&) = delete;
    MarketDataGenerator(MarketDataGenerator&&) = delete;
    MarketDataGenerator& operator=(MarketDataGenerator&&) = delete;
    
    // Generate a single order
    GeneratedOrder generate_order();
    
    // Generate a batch of orders
    std::vector<GeneratedOrder> generate_orders(size_t count);
    
    // Generate orders for a specific time period (in nanoseconds)
    std::vector<GeneratedOrder> generate_orders_for_period(Timestamp duration);
    
    // Generate realistic market tick data
    MarketTick generate_market_tick();
    
    // Update market state based on a trade
    void on_trade(const Trade& trade);
    
    // Configuration
    const MarketDataConfig& config() const { return config_; }
    void update_config(const MarketDataConfig& new_config) { config_ = new_config; }
    
    // Current market state
    Price current_price() const { return current_price_; }
    Price current_bid() const { return current_bid_; }
    Price current_ask() const { return current_ask_; }
    
    // Statistics
    uint64_t total_orders_generated() const { return total_orders_generated_; }
    uint64_t total_trades_generated() const { return total_trades_generated_; }
    
    // Reset generator state
    void reset();

private:
    // Helper methods
    OrderId generate_order_id() { return next_order_id_.fetch_add(1); }
    Side generate_side();
    OrderType generate_order_type();
    Price generate_price(Side side);
    Quantity generate_quantity();
    Price update_market_price();
    void update_bid_ask_spread();
    
    // Random number generation helpers
    double uniform_random() { return uniform_dist_(rng_); }
    double normal_random() { return normal_dist_(rng_); }
    bool bernoulli_trial(double probability);
};

// Utility class for generating realistic trading scenarios
class TradingScenarioGenerator {
public:
    enum class ScenarioType {
        NORMAL_TRADING,
        HIGH_VOLATILITY,
        TRENDING_UP,
        TRENDING_DOWN,
        FLASH_CRASH,
        MARKET_OPEN,
        MARKET_CLOSE
    };
    
private:
    std::vector<std::unique_ptr<MarketDataGenerator>> generators_;
    ScenarioType current_scenario_;
    Timestamp scenario_start_time_;
    Timestamp scenario_duration_;

public:
    explicit TradingScenarioGenerator(const std::vector<Symbol>& symbols);
    
    // Set current trading scenario
    void set_scenario(ScenarioType scenario, Timestamp duration);
    
    // Generate orders for all symbols based on current scenario
    std::vector<GeneratedOrder> generate_scenario_orders(Timestamp current_time);
    
    // Check if scenario is complete
    bool is_scenario_complete(Timestamp current_time) const;
    
    // Get scenario-specific configuration
    static MarketDataConfig get_scenario_config(ScenarioType scenario, const Symbol& symbol);
};

// Market replay functionality for backtesting
class MarketDataReplayer {
private:
    std::vector<GeneratedOrder> historical_orders_;
    size_t current_index_{0};
    Timestamp replay_start_time_;
    double time_acceleration_{1.0}; // 1x = real-time, 2x = double speed, etc.

public:
    MarketDataReplayer() = default;
    
    // Load historical data
    bool load_from_file(const std::string& filename);
    void load_from_generator(MarketDataGenerator& generator, Timestamp duration);
    
    // Replay control
    void start_replay(Timestamp start_time = Timestamp{0});
    void reset_replay();
    void set_time_acceleration(double acceleration) { time_acceleration_ = acceleration; }
    
    // Get next orders up to specified time
    std::vector<GeneratedOrder> get_orders_until(Timestamp target_time);
    
    // Status
    bool has_more_data() const { return current_index_ < historical_orders_.size(); }
    size_t remaining_orders() const { return historical_orders_.size() - current_index_; }
    double progress() const;
    
    // Statistics
    Timestamp total_duration() const;
    size_t total_orders() const { return historical_orders_.size(); }
};

} // namespace matching_engine
