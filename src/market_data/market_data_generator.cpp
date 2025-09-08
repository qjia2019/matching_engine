#include "market_data/market_data_generator.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

namespace matching_engine {

MarketDataGenerator::MarketDataGenerator(MarketDataConfig config, uint64_t seed)
    : config_(std::move(config)), rng_(seed == 0 ? std::random_device{}() : seed),
      uniform_dist_(0.0, 1.0), normal_dist_(0.0, 1.0) {
    
    current_price_ = config_.initial_price;
    update_bid_ask_spread();
}

GeneratedOrder MarketDataGenerator::generate_order() {
    GeneratedOrder order;
    order.id = generate_order_id();
    order.symbol = config_.symbol;
    order.side = generate_side();
    order.type = generate_order_type();
    order.price = generate_price(order.side);
    order.quantity = generate_quantity();
    order.timestamp = get_current_timestamp();
    
    // Determine if this order should be cancelled later
    if (bernoulli_trial(config_.cancel_rate)) {
        order.should_cancel = true;
        // Cancel between 1ms and 10s later
        auto cancel_delay = std::chrono::nanoseconds(
            static_cast<int64_t>(uniform_random() * 10000000000)); // 0-10 seconds
        order.cancel_time = order.timestamp + cancel_delay;
    }
    
    total_orders_generated_++;
    return order;
}

std::vector<GeneratedOrder> MarketDataGenerator::generate_orders(size_t count) {
    std::vector<GeneratedOrder> orders;
    orders.reserve(count);
    
    for (size_t i = 0; i < count; ++i) {
        orders.push_back(generate_order());
    }
    
    return orders;
}

std::vector<GeneratedOrder> MarketDataGenerator::generate_orders_for_period(Timestamp duration) {
    std::vector<GeneratedOrder> orders;
    
    // Calculate expected number of orders based on rate
    double duration_seconds = duration.count() / 1e9;
    double expected_orders = config_.order_rate_per_second * duration_seconds;
    
    // Use Poisson distribution for realistic arrival times
    std::poisson_distribution<int> poisson_dist(expected_orders);
    int num_orders = poisson_dist(rng_);
    
    orders.reserve(num_orders);
    
    // Generate orders with exponentially distributed intervals
    std::exponential_distribution<double> exp_dist(config_.order_rate_per_second);
    
    Timestamp current_time{0};
    for (int i = 0; i < num_orders && current_time < duration; ++i) {
        GeneratedOrder order = generate_order();
        order.timestamp = current_time;
        orders.push_back(order);
        
        // Calculate next order time
        double interval_seconds = exp_dist(rng_);
        auto interval_ns = std::chrono::nanoseconds(
            static_cast<int64_t>(interval_seconds * 1e9));
        current_time += interval_ns;
    }
    
    return orders;
}

MarketTick MarketDataGenerator::generate_market_tick() {
    MarketTick tick;
    tick.symbol = config_.symbol;
    tick.bid_price = current_bid_;
    tick.ask_price = current_ask_;
    tick.bid_quantity = generate_quantity();
    tick.ask_quantity = generate_quantity();
    tick.last_trade_price = current_price_;
    tick.last_trade_quantity = generate_quantity();
    tick.timestamp = get_current_timestamp();
    
    return tick;
}

void MarketDataGenerator::on_trade(const Trade& trade) {
    current_price_ = trade.price;
    update_bid_ask_spread();
    total_trades_generated_++;
}

void MarketDataGenerator::reset() {
    current_price_ = config_.initial_price;
    update_bid_ask_spread();
    next_order_id_.store(1);
    total_orders_generated_ = 0;
    total_trades_generated_ = 0;
}

Side MarketDataGenerator::generate_side() {
    return bernoulli_trial(0.5) ? Side::BUY : Side::SELL;
}

OrderType MarketDataGenerator::generate_order_type() {
    return bernoulli_trial(config_.market_order_rate) ? OrderType::MARKET : OrderType::LIMIT;
}

Price MarketDataGenerator::generate_price(Side side) {
    // For market orders, price doesn't matter
    if (generate_order_type() == OrderType::MARKET) {
        return 0;
    }
    
    // Update market price with some randomness
    current_price_ = update_market_price();
    
    // Generate price around current bid/ask
    Price base_price = (side == Side::BUY) ? current_bid_ : current_ask_;
    
    // Add some randomness within a reasonable range
    double price_variation = normal_random() * config_.volatility * base_price;
    Price new_price = base_price + static_cast<Price>(price_variation);
    
    // Clamp to valid range
    new_price = std::max(config_.min_price, std::min(config_.max_price, new_price));
    
    return new_price;
}

Quantity MarketDataGenerator::generate_quantity() {
    // Use log-normal distribution for more realistic quantity distribution
    double log_mean = std::log((config_.min_quantity + config_.max_quantity) / 2.0);
    double log_stddev = 0.5;
    
    std::lognormal_distribution<double> lognormal_dist(log_mean, log_stddev);
    Quantity quantity = static_cast<Quantity>(lognormal_dist(rng_));
    
    // Clamp to valid range
    return std::max(config_.min_quantity, std::min(config_.max_quantity, quantity));
}

Price MarketDataGenerator::update_market_price() {
    // Apply trend and volatility
    double price_change = config_.trend + normal_random() * config_.volatility;
    Price new_price = current_price_ + static_cast<Price>(current_price_ * price_change);
    
    // Clamp to valid range
    new_price = std::max(config_.min_price, std::min(config_.max_price, new_price));
    
    return new_price;
}

void MarketDataGenerator::update_bid_ask_spread() {
    // Generate realistic bid-ask spread
    Price spread = config_.min_spread + 
                  static_cast<Price>(uniform_random() * (config_.max_spread - config_.min_spread));
    
    current_bid_ = current_price_ - spread / 2;
    current_ask_ = current_price_ + spread / 2;
    
    // Ensure bid < ask and within bounds
    current_bid_ = std::max(config_.min_price, current_bid_);
    current_ask_ = std::min(config_.max_price, current_ask_);
    
    if (current_bid_ >= current_ask_) {
        current_ask_ = current_bid_ + config_.min_spread;
    }
}

bool MarketDataGenerator::bernoulli_trial(double probability) {
    return uniform_random() < probability;
}

// TradingScenarioGenerator implementation
TradingScenarioGenerator::TradingScenarioGenerator(const std::vector<Symbol>& symbols) {
    generators_.reserve(symbols.size());
    for (const auto& symbol : symbols) {
        MarketDataConfig config(symbol);
        generators_.push_back(std::make_unique<MarketDataGenerator>(config));
    }
    current_scenario_ = ScenarioType::NORMAL_TRADING;
}

void TradingScenarioGenerator::set_scenario(ScenarioType scenario, Timestamp duration) {
    current_scenario_ = scenario;
    scenario_start_time_ = get_current_timestamp();
    scenario_duration_ = duration;
    
    // Update all generators with scenario-specific configuration
    for (auto& generator : generators_) {
        MarketDataConfig config = get_scenario_config(scenario, generator->config().symbol);
        generator->update_config(config);
    }
}

std::vector<GeneratedOrder> TradingScenarioGenerator::generate_scenario_orders(Timestamp current_time) {
    std::vector<GeneratedOrder> all_orders;
    
    // Calculate time since scenario start
    Timestamp elapsed = current_time - scenario_start_time_;
    
    for (auto& generator : generators_) {
        // Generate orders for a small time slice (e.g., 1ms)
        auto orders = generator->generate_orders_for_period(std::chrono::milliseconds(1));
        all_orders.insert(all_orders.end(), orders.begin(), orders.end());
    }
    
    return all_orders;
}

bool TradingScenarioGenerator::is_scenario_complete(Timestamp current_time) const {
    return (current_time - scenario_start_time_) >= scenario_duration_;
}

MarketDataConfig TradingScenarioGenerator::get_scenario_config(ScenarioType scenario, const Symbol& symbol) {
    MarketDataConfig config(symbol);
    
    switch (scenario) {
        case ScenarioType::NORMAL_TRADING:
            config.order_rate_per_second = 1000.0;
            config.volatility = 0.001;
            config.trend = 0.0;
            break;
            
        case ScenarioType::HIGH_VOLATILITY:
            config.order_rate_per_second = 2000.0;
            config.volatility = 0.005;
            config.trend = 0.0;
            break;
            
        case ScenarioType::TRENDING_UP:
            config.order_rate_per_second = 1500.0;
            config.volatility = 0.002;
            config.trend = 0.001;
            break;
            
        case ScenarioType::TRENDING_DOWN:
            config.order_rate_per_second = 1500.0;
            config.volatility = 0.002;
            config.trend = -0.001;
            break;
            
        case ScenarioType::FLASH_CRASH:
            config.order_rate_per_second = 5000.0;
            config.volatility = 0.01;
            config.trend = -0.005;
            config.market_order_rate = 0.2; // More market orders
            break;
            
        case ScenarioType::MARKET_OPEN:
            config.order_rate_per_second = 3000.0;
            config.volatility = 0.003;
            config.trend = 0.0;
            break;
            
        case ScenarioType::MARKET_CLOSE:
            config.order_rate_per_second = 2500.0;
            config.volatility = 0.002;
            config.trend = 0.0;
            break;
    }
    
    return config;
}

// MarketDataReplayer implementation
bool MarketDataReplayer::load_from_file(const std::string& filename) {
    std::ifstream file(filename);
    if (!file.is_open()) {
        return false;
    }
    
    historical_orders_.clear();
    std::string line;
    
    // Skip header line
    std::getline(file, line);
    
    while (std::getline(file, line)) {
        std::istringstream iss(line);
        std::string token;
        
        GeneratedOrder order;
        
        // Parse CSV format: id,symbol,side,type,price,quantity,timestamp
        if (std::getline(iss, token, ',')) order.id = std::stoull(token);
        if (std::getline(iss, token, ',')) order.symbol = token;
        if (std::getline(iss, token, ',')) order.side = (token == "BUY") ? Side::BUY : Side::SELL;
        if (std::getline(iss, token, ',')) order.type = (token == "MARKET") ? OrderType::MARKET : OrderType::LIMIT;
        if (std::getline(iss, token, ',')) order.price = std::stoll(token);
        if (std::getline(iss, token, ',')) order.quantity = std::stoll(token);
        if (std::getline(iss, token, ',')) order.timestamp = Timestamp{std::stoll(token)};
        
        historical_orders_.push_back(order);
    }
    
    // Sort by timestamp
    std::sort(historical_orders_.begin(), historical_orders_.end(),
              [](const GeneratedOrder& a, const GeneratedOrder& b) {
                  return a.timestamp < b.timestamp;
              });
    
    return true;
}

void MarketDataReplayer::load_from_generator(MarketDataGenerator& generator, Timestamp duration) {
    historical_orders_ = generator.generate_orders_for_period(duration);
    
    // Sort by timestamp
    std::sort(historical_orders_.begin(), historical_orders_.end(),
              [](const GeneratedOrder& a, const GeneratedOrder& b) {
                  return a.timestamp < b.timestamp;
              });
}

void MarketDataReplayer::start_replay(Timestamp start_time) {
    replay_start_time_ = start_time;
    current_index_ = 0;
}

void MarketDataReplayer::reset_replay() {
    current_index_ = 0;
}

std::vector<GeneratedOrder> MarketDataReplayer::get_orders_until(Timestamp target_time) {
    std::vector<GeneratedOrder> orders;
    
    while (current_index_ < historical_orders_.size()) {
        const auto& order = historical_orders_[current_index_];
        
        // Adjust timestamp based on replay start time and acceleration
        Timestamp adjusted_time = replay_start_time_ + 
            Timestamp{static_cast<int64_t>(order.timestamp.count() / time_acceleration_)};
        
        if (adjusted_time > target_time) {
            break;
        }
        
        GeneratedOrder replay_order = order;
        replay_order.timestamp = adjusted_time;
        orders.push_back(replay_order);
        current_index_++;
    }
    
    return orders;
}

double MarketDataReplayer::progress() const {
    if (historical_orders_.empty()) return 1.0;
    return static_cast<double>(current_index_) / historical_orders_.size();
}

Timestamp MarketDataReplayer::total_duration() const {
    if (historical_orders_.empty()) return Timestamp{0};
    return historical_orders_.back().timestamp - historical_orders_.front().timestamp;
}

} // namespace matching_engine
