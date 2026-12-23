#pragma once

#include <cstddef>
#include <iosfwd>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

struct Order {
    int id;
    std::string customer;
    double weight_kg;
};

struct Route {
    int id;
    std::string origin;
    std::string destination;
    double distance_km;
};

struct DeliveryIds {
    int id;
    int order_id;
    int route_id;
};

class Delivery {
public:
    explicit Delivery(DeliveryIds ids) noexcept;
    virtual ~Delivery() = default;
    const DeliveryIds& ids() const noexcept;

    virtual std::string_view kind() const noexcept = 0;
    virtual double cost(const Order& order, const Route& route) const noexcept = 0;
    virtual double transitHours(const Route& route) const noexcept = 0;

private:
    DeliveryIds ids_;
};

class CourierDelivery final : public Delivery {
public:
    using Delivery::Delivery;
    static std::unique_ptr<Delivery> create(DeliveryIds ids, std::istream& input);
    std::string_view kind() const noexcept override;
    double cost(const Order& order, const Route& route) const noexcept override;
    double transitHours(const Route& route) const noexcept override;
};

class ExpressDelivery final : public Delivery {
public:
    using Delivery::Delivery;
    static std::unique_ptr<Delivery> create(DeliveryIds ids, std::istream& input);
    std::string_view kind() const noexcept override;
    double cost(const Order& order, const Route& route) const noexcept override;
    double transitHours(const Route& route) const noexcept override;
};

class SearchCriterion {
public:
    virtual ~SearchCriterion() = default;
    virtual bool matches(const Delivery& delivery, const Order& order,
                         const Route& route) const noexcept = 0;
};

class AllDeliveries final : public SearchCriterion {
public:
    static std::unique_ptr<SearchCriterion> read(std::istream& input);
    bool matches(const Delivery&, const Order&, const Route&) const noexcept override;
};

class WeightRange final : public SearchCriterion {
public:
    WeightRange(double min_kg, double max_kg);
    static std::unique_ptr<SearchCriterion> read(std::istream& input);
    bool matches(const Delivery&, const Order& order, const Route&) const noexcept override;

private:
    double min_kg_;
    double max_kg_;
};

class DestinationCity final : public SearchCriterion {
public:
    explicit DestinationCity(std::string city);
    static std::unique_ptr<SearchCriterion> read(std::istream& input);
    bool matches(const Delivery&, const Order&, const Route& route) const noexcept override;

private:
    std::string city_;
};

struct DeliveryView {
    DeliveryIds ids;
    std::string kind;
    double weight_kg;
    std::string destination;
    double cost;
    double transit_hours;
};

struct DeliveryStats {
    std::size_t count;
    double total_cost;
    double average_cost;
};

class LogisticsStore {
    friend class LogisticsCommands;
    friend class LogisticsQueries;

    bool matches(const Delivery& delivery, const SearchCriterion& criterion) const;
    DeliveryView view(const Delivery& delivery) const;

    std::map<int, Order> orders_;
    std::map<int, Route> routes_;
    std::map<int, std::unique_ptr<Delivery>> deliveries_;
};

class LogisticsCommands {
public:
    explicit LogisticsCommands(LogisticsStore& store) noexcept;

    bool createOrder(Order order);
    bool updateOrder(Order order);
    bool removeOrder(int id);
    bool createRoute(Route route);
    bool updateRoute(Route route);
    bool removeRoute(int id);
    bool createDelivery(std::unique_ptr<Delivery> delivery);
    bool updateDelivery(std::unique_ptr<Delivery> delivery);
    bool removeDelivery(int id);
    std::size_t removeMatching(const SearchCriterion& criterion);

private:
    bool validDelivery(const Delivery* delivery) const;
    LogisticsStore& store_;
};

class LogisticsQueries {
public:
    explicit LogisticsQueries(const LogisticsStore& store) noexcept;

    std::optional<Order> findOrder(int id) const;
    std::optional<Route> findRoute(int id) const;
    std::optional<DeliveryView> findDelivery(int id) const;
    std::vector<Order> orders() const;
    std::vector<Route> routes() const;
    std::vector<DeliveryView> select(const SearchCriterion& criterion) const;
    std::size_t count(const SearchCriterion& criterion) const;
    DeliveryStats stats(const SearchCriterion& criterion) const;
    std::vector<DeliveryView> top(std::size_t n, const SearchCriterion& criterion) const;

private:
    const LogisticsStore& store_;
};

using DeliveryFactory = std::unique_ptr<Delivery> (*)(DeliveryIds, std::istream&);
using CriterionFactory = std::unique_ptr<SearchCriterion> (*)(std::istream&);
