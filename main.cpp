#include "logistics.h"

#include <algorithm>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace {
struct CriterionEntry {
    std::string_view arguments;
    CriterionFactory read;
};

using DeliveryTypes = std::map<std::string, DeliveryFactory>;
using Criteria = std::map<std::string, CriterionEntry>;

void print(const Order& order) {
    std::cout << order.id << ' ' << std::quoted(order.customer) << ' '
              << order.weight_kg << " kg\n";
}

void print(const Route& route) {
    std::cout << route.id << ' ' << std::quoted(route.origin) << " -> "
              << std::quoted(route.destination) << ' ' << route.distance_km << " km\n";
}

void print(const DeliveryView& delivery) {
    std::cout << delivery.ids.id << ' ' << delivery.kind << " order=" << delivery.ids.order_id
              << " route=" << delivery.ids.route_id << ' ' << std::quoted(delivery.destination)
              << ' ' << delivery.weight_kg << " kg, cost=" << delivery.cost
              << ", ETA=" << delivery.transit_hours << " h\n";
}

bool atEnd(std::istream& input) {
    if (input.fail()) return false;
    if (!input.eof()) input >> std::ws;
    return input.eof();
}

void status(bool ok) {
    std::cout << (ok ? "OK\n" : "Rejected: invalid fields, duplicate/missing ID, or linked record.\n");
}

void help(const DeliveryTypes& types, const Criteria& criteria) {
    std::cout << "Commands\n"
                 "  order    add|edit ID CUSTOMER WEIGHT_KG\n"
                 "  route    add|edit ID ORIGIN DESTINATION DISTANCE_KM\n"
                 "  delivery add|edit ID ORDER_ID ROUTE_ID TYPE\n"
                 "  order|route|delivery find|remove ID\n"
                 "  order|route|delivery list\n"
                 "  deliveries select|count|stats|purge CRITERION\n"
                 "  deliveries top N CRITERION\n"
                 "  help | exit\n"
                 "Use double quotes around names with spaces.\nDelivery types:";
    for (const auto& type : types) {
        std::cout << ' ' << type.first;
    }
    std::cout << "\nCriteria:\n";
    for (const auto& [name, entry] : criteria) {
        std::cout << "  " << name << entry.arguments << '\n';
    }
}

class Menu {
public:
    Menu(LogisticsCommands& commands, const LogisticsQueries& queries,
         const DeliveryTypes& types, const Criteria& criteria,
         const SearchCriterion& list_criterion)
        : commands_(commands), queries_(queries), types_(types), criteria_(criteria),
          list_criterion_(list_criterion) {}

    void run() {
        help(types_, criteria_);
        std::string line;
        while (std::cout << "> " && std::getline(std::cin, line)) {
            std::istringstream input(line);
            std::string table;
            if (!(input >> table)) continue;
            if (table == "exit") break;
            try {
                if (table == "help") {
                    help(types_, criteria_);
                } else if (table == "deliveries") {
                    batch(input);
                } else {
                    record(table, input);
                }
            } catch (const std::invalid_argument& error) {
                std::cout << error.what() << '\n';
            }
        }
    }

private:
    void record(const std::string& table, std::istream& input) {
        std::string action;
        if (!(input >> action)) {
            std::cout << "Enter an operation. See help.\n";
            return;
        }
        int id = 0;
        if (action == "list") {
            if (!atEnd(input)) return status(false);
        } else if (action == "find" || action == "remove") {
            if (!(input >> id) || !atEnd(input)) return status(false);
        } else if (action == "add" || action == "edit") {
            if (!(input >> id)) return status(false);
        } else {
            std::cout << "Unknown operation. See help.\n";
            return;
        }

        if (table == "order") {
            orders(action, id, input);
        } else if (table == "route") {
            routes(action, id, input);
        } else if (table == "delivery") {
            deliveries(action, id, input);
        } else {
            std::cout << "Unknown table. See help.\n";
        }
    }

    void orders(const std::string& action, int id, std::istream& input) {
        if (action == "list") {
            std::ranges::for_each(queries_.orders(), [](const Order& value) { print(value); });
        } else if (action == "find") {
            if (const auto found = queries_.findOrder(id)) print(*found);
            else std::cout << "Order not found.\n";
        } else if (action == "remove") {
            status(commands_.removeOrder(id));
        } else {
            Order order{id, {}, 0};
            if (!(input >> std::quoted(order.customer) >> order.weight_kg) || !atEnd(input)) {
                return status(false);
            }
            status(action == "add" ? commands_.createOrder(std::move(order))
                                   : commands_.updateOrder(std::move(order)));
        }
    }

    void routes(const std::string& action, int id, std::istream& input) {
        if (action == "list") {
            std::ranges::for_each(queries_.routes(), [](const Route& value) { print(value); });
        } else if (action == "find") {
            if (const auto found = queries_.findRoute(id)) print(*found);
            else std::cout << "Route not found.\n";
        } else if (action == "remove") {
            status(commands_.removeRoute(id));
        } else {
            Route route{id, {}, {}, 0};
            if (!(input >> std::quoted(route.origin) >> std::quoted(route.destination)
                        >> route.distance_km) || !atEnd(input)) {
                return status(false);
            }
            status(action == "add" ? commands_.createRoute(std::move(route))
                                   : commands_.updateRoute(std::move(route)));
        }
    }

    void deliveries(const std::string& action, int id, std::istream& input) {
        if (action == "list") {
            show(queries_.select(list_criterion_));
        } else if (action == "find") {
            if (const auto found = queries_.findDelivery(id)) print(*found);
            else std::cout << "Delivery not found.\n";
        } else if (action == "remove") {
            status(commands_.removeDelivery(id));
        } else {
            DeliveryIds ids{id, 0, 0};
            std::string type;
            if (!(input >> ids.order_id >> ids.route_id >> type)) return status(false);
            const auto factory = types_.find(type);
            if (factory == types_.end()) {
                std::cout << "Unknown delivery type. See help.\n";
                return;
            }
            auto delivery = factory->second(ids, input);
            if (!delivery || !atEnd(input)) return status(false);
            status(action == "add" ? commands_.createDelivery(std::move(delivery))
                                   : commands_.updateDelivery(std::move(delivery)));
        }
    }

    void batch(std::istream& input) {
        std::string action;
        if (!(input >> action)) {
            std::cout << "Enter an operation. See help.\n";
            return;
        }
        long long limit = 0;
        if (action == "top" && (!(input >> limit) || !std::in_range<std::size_t>(limit))) {
            std::cout << "Invalid top limit. See help.\n";
            return;
        }
        std::string criterion_name;
        if (!(input >> criterion_name)) {
            std::cout << "Enter a criterion. See help.\n";
            return;
        }
        const auto definition = criteria_.find(criterion_name);
        if (definition == criteria_.end()) {
            std::cout << "Unknown criterion. See help.\n";
            return;
        }
        const auto criterion = definition->second.read(input);
        if (!criterion || !atEnd(input)) {
            std::cout << "Invalid criterion arguments. See help.\n";
            return;
        }

        if (action == "select") {
            show(queries_.select(*criterion));
        } else if (action == "count") {
            std::cout << "Count: " << queries_.count(*criterion) << '\n';
        } else if (action == "stats") {
            const auto stats = queries_.stats(*criterion);
            std::cout << "Count: " << stats.count << ", total cost: " << stats.total_cost
                      << ", average cost: " << stats.average_cost << '\n';
        } else if (action == "top") {
            show(queries_.top(static_cast<std::size_t>(limit), *criterion));
        } else if (action == "purge") {
            std::cout << "Removed: " << commands_.removeMatching(*criterion) << '\n';
        } else {
            std::cout << "Unknown operation. See help.\n";
        }
    }

    static void show(const std::vector<DeliveryView>& records) {
        if (records.empty()) std::cout << "No deliveries.\n";
        std::ranges::for_each(records, [](const DeliveryView& value) { print(value); });
    }

    LogisticsCommands& commands_;
    const LogisticsQueries& queries_;
    const DeliveryTypes& types_;
    const Criteria& criteria_;
    const SearchCriterion& list_criterion_;
};
}

int main() {
    const DeliveryTypes types{
        {"courier", CourierDelivery::create},
        {"express", ExpressDelivery::create},
    };
    const Criteria criteria{
        {"all", {"", AllDeliveries::read}},
        {"weight", {" MIN_KG MAX_KG", WeightRange::read}},
        {"city", {" DESTINATION", DestinationCity::read}},
    };

    LogisticsStore store;
    LogisticsCommands commands(store);
    const LogisticsQueries queries(store);
    const AllDeliveries all_deliveries;
    Menu(commands, queries, types, criteria, all_deliveries).run();
}
