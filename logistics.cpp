#include "logistics.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <istream>
#include <stdexcept>
#include <utility>

namespace {
bool positive(double value) noexcept {
    return std::isfinite(value) && value > 0;
}

bool valid(const Order& order) noexcept {
    return order.id > 0 && !order.customer.empty() && positive(order.weight_kg);
}

bool valid(const Route& route) noexcept {
    return route.id > 0 && !route.origin.empty() && !route.destination.empty()
        && positive(route.distance_km);
}
}

Delivery::Delivery(DeliveryIds ids) noexcept : ids_(ids) {}

const DeliveryIds& Delivery::ids() const noexcept { return ids_; }

std::unique_ptr<Delivery> CourierDelivery::create(DeliveryIds ids, std::istream&) {
    return std::make_unique<CourierDelivery>(ids);
}

std::string_view CourierDelivery::kind() const noexcept { return "courier"; }

double CourierDelivery::cost(const Order& order, const Route& route) const noexcept {
    return 150 + 18 * order.weight_kg + 5 * route.distance_km;
}

double CourierDelivery::transitHours(const Route& route) const noexcept {
    return 2 + route.distance_km / 35;
}

std::unique_ptr<Delivery> ExpressDelivery::create(DeliveryIds ids, std::istream&) {
    return std::make_unique<ExpressDelivery>(ids);
}

std::string_view ExpressDelivery::kind() const noexcept { return "express"; }

double ExpressDelivery::cost(const Order& order, const Route& route) const noexcept {
    return 350 + 30 * order.weight_kg + 8 * route.distance_km;
}

double ExpressDelivery::transitHours(const Route& route) const noexcept {
    return 0.5 + route.distance_km / 60;
}

std::unique_ptr<SearchCriterion> AllDeliveries::read(std::istream&) {
    return std::make_unique<AllDeliveries>();
}

bool AllDeliveries::matches(const Delivery&, const Order&, const Route&) const noexcept {
    return true;
}

WeightRange::WeightRange(double min_kg, double max_kg) : min_kg_(min_kg), max_kg_(max_kg) {
    if (!std::isfinite(min_kg) || !std::isfinite(max_kg) || min_kg < 0 || min_kg > max_kg) {
        throw std::invalid_argument("Expected finite bounds with 0 <= min <= max");
    }
}

std::unique_ptr<SearchCriterion> WeightRange::read(std::istream& input) {
    double min_kg = 0, max_kg = 0;
    if (!(input >> min_kg >> max_kg)) return nullptr;
    return std::make_unique<WeightRange>(min_kg, max_kg);
}

bool WeightRange::matches(const Delivery&, const Order& order, const Route&) const noexcept {
    return min_kg_ <= order.weight_kg && order.weight_kg <= max_kg_;
}

DestinationCity::DestinationCity(std::string city) : city_(std::move(city)) {
    if (city_.empty()) throw std::invalid_argument("Destination city must be nonempty");
}

std::unique_ptr<SearchCriterion> DestinationCity::read(std::istream& input) {
    std::string city;
    if (!(input >> std::quoted(city))) return nullptr;
    return std::make_unique<DestinationCity>(std::move(city));
}

bool DestinationCity::matches(const Delivery&, const Order&, const Route& route) const noexcept {
    return city_ == route.destination;
}

bool LogisticsStore::matches(const Delivery& delivery, const SearchCriterion& criterion) const {
    const auto& ids = delivery.ids();
    return criterion.matches(delivery, orders_.at(ids.order_id), routes_.at(ids.route_id));
}

DeliveryView LogisticsStore::view(const Delivery& delivery) const {
    const auto& ids = delivery.ids();
    const auto& order = orders_.at(ids.order_id);
    const auto& route = routes_.at(ids.route_id);
    return {ids, std::string(delivery.kind()), order.weight_kg, route.destination,
            delivery.cost(order, route), delivery.transitHours(route)};
}

LogisticsCommands::LogisticsCommands(LogisticsStore& store) noexcept : store_(store) {}

bool LogisticsCommands::createOrder(Order order) {
    return valid(order) && store_.orders_.try_emplace(order.id, std::move(order)).second;
}

bool LogisticsCommands::updateOrder(Order order) {
    const auto found = store_.orders_.find(order.id);
    if (!valid(order) || found == store_.orders_.end()) return false;
    found->second = std::move(order);
    return true;
}

bool LogisticsCommands::removeOrder(int id) {
    const auto& deliveries = store_.deliveries_;
    const bool is_used = std::any_of(deliveries.begin(), deliveries.end(), [id](const auto& entry) {
        return entry.second->ids().order_id == id;
    });
    if (is_used) return false;
    return store_.orders_.erase(id) != 0;
}

bool LogisticsCommands::createRoute(Route route) {
    return valid(route) && store_.routes_.try_emplace(route.id, std::move(route)).second;
}

bool LogisticsCommands::updateRoute(Route route) {
    const auto found = store_.routes_.find(route.id);
    if (!valid(route) || found == store_.routes_.end()) return false;
    found->second = std::move(route);
    return true;
}

bool LogisticsCommands::removeRoute(int id) {
    const auto& deliveries = store_.deliveries_;
    const bool is_used = std::any_of(deliveries.begin(), deliveries.end(), [id](const auto& entry) {
        return entry.second->ids().route_id == id;
    });
    if (is_used) return false;
    return store_.routes_.erase(id) != 0;
}

bool LogisticsCommands::validDelivery(const Delivery* delivery) const {
    if (!delivery) return false;
    const auto& ids = delivery->ids();
    return ids.id > 0 && store_.orders_.contains(ids.order_id)
                      && store_.routes_.contains(ids.route_id);
}

bool LogisticsCommands::createDelivery(std::unique_ptr<Delivery> delivery) {
    if (!validDelivery(delivery.get())) return false;
    const int id = delivery->ids().id;
    return store_.deliveries_.try_emplace(id, std::move(delivery)).second;
}

bool LogisticsCommands::updateDelivery(std::unique_ptr<Delivery> delivery) {
    if (!validDelivery(delivery.get())) return false;
    const auto found = store_.deliveries_.find(delivery->ids().id);
    if (found == store_.deliveries_.end()) return false;
    found->second = std::move(delivery);
    return true;
}

bool LogisticsCommands::removeDelivery(int id) {
    return store_.deliveries_.erase(id) != 0;
}

std::size_t LogisticsCommands::removeMatching(const SearchCriterion& criterion) {
    return std::erase_if(store_.deliveries_, [&](const auto& entry) {
        return store_.matches(*entry.second, criterion);
    });
}

LogisticsQueries::LogisticsQueries(const LogisticsStore& store) noexcept : store_(store) {}

std::optional<Order> LogisticsQueries::findOrder(int id) const {
    const auto found = store_.orders_.find(id);
    return found == store_.orders_.end() ? std::nullopt : std::optional(found->second);
}

std::optional<Route> LogisticsQueries::findRoute(int id) const {
    const auto found = store_.routes_.find(id);
    return found == store_.routes_.end() ? std::nullopt : std::optional(found->second);
}

std::optional<DeliveryView> LogisticsQueries::findDelivery(int id) const {
    const auto found = store_.deliveries_.find(id);
    return found == store_.deliveries_.end() ? std::nullopt
                                            : std::optional(store_.view(*found->second));
}

std::vector<Order> LogisticsQueries::orders() const {
    std::vector<Order> result;
    result.reserve(store_.orders_.size());
    for (const auto& entry : store_.orders_) {
        result.push_back(entry.second);
    }
    return result;
}

std::vector<Route> LogisticsQueries::routes() const {
    std::vector<Route> result;
    result.reserve(store_.routes_.size());
    for (const auto& entry : store_.routes_) {
        result.push_back(entry.second);
    }
    return result;
}

std::vector<DeliveryView> LogisticsQueries::select(const SearchCriterion& criterion) const {
    std::vector<DeliveryView> result;
    for (const auto& entry : store_.deliveries_) {
        const Delivery& delivery = *entry.second;
        if (store_.matches(delivery, criterion)) {
            result.push_back(store_.view(delivery));
        }
    }
    return result;
}

std::size_t LogisticsQueries::count(const SearchCriterion& criterion) const {
    const auto& deliveries = store_.deliveries_;
    const auto count = std::count_if(deliveries.begin(), deliveries.end(), [&](const auto& entry) {
        return store_.matches(*entry.second, criterion);
    });
    return static_cast<std::size_t>(count);
}

DeliveryStats LogisticsQueries::stats(const SearchCriterion& criterion) const {
    DeliveryStats stats{};
    for (const auto& entry : store_.deliveries_) {
        const Delivery& delivery = *entry.second;
        if (!store_.matches(delivery, criterion)) continue;

        const auto& ids = delivery.ids();
        stats.total_cost += delivery.cost(store_.orders_.at(ids.order_id),
                                          store_.routes_.at(ids.route_id));
        ++stats.count;
    }
    if (stats.count != 0) stats.average_cost = stats.total_cost / stats.count;
    return stats;
}

std::vector<DeliveryView> LogisticsQueries::top(std::size_t n,
                                                const SearchCriterion& criterion) const {
    if (n == 0) return {};
    auto result = select(criterion);
    n = std::min(n, result.size());
    std::partial_sort(result.begin(), result.begin() + static_cast<std::ptrdiff_t>(n),
                      result.end(), [](const DeliveryView& a, const DeliveryView& b) {
        if (a.cost != b.cost) return a.cost > b.cost;
        return a.ids.id < b.ids.id;
    });
    result.resize(n);
    return result;
}
