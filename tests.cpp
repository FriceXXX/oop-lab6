#include "logistics.h"

#include <gtest/gtest.h>
#include <limits>
#include <sstream>
#include <stdexcept>

class LogisticsTest : public ::testing::Test {
protected:
    LogisticsStore store;
    LogisticsCommands commands{store};
    LogisticsQueries queries{store};

    void SetUp() override {
        ASSERT_TRUE(commands.createOrder({1, "Alice", 2}));
        ASSERT_TRUE(commands.createOrder({2, "Bob", 10}));
        ASSERT_TRUE(commands.createRoute({1, "Moscow", "Tver", 100}));
        ASSERT_TRUE(commands.createRoute({2, "Tver", "Veliky Novgorod", 200}));
    }

    void addDeliveries() {
        ASSERT_TRUE(commands.createDelivery(std::make_unique<CourierDelivery>(DeliveryIds{1, 1, 1})));
        ASSERT_TRUE(commands.createDelivery(std::make_unique<ExpressDelivery>(DeliveryIds{2, 1, 1})));
        ASSERT_TRUE(commands.createDelivery(std::make_unique<CourierDelivery>(DeliveryIds{3, 2, 2})));
    }
};

TEST_F(LogisticsTest, OrderCrudAndDuplicatePreserveExistingRecord) {
    EXPECT_TRUE(commands.createOrder({3, "Carol", 4}));
    EXPECT_FALSE(commands.createOrder({3, "Duplicate", 6}));
    ASSERT_TRUE(queries.findOrder(3));
    EXPECT_EQ(queries.findOrder(3)->customer, "Carol");
    EXPECT_TRUE(commands.updateOrder({3, "Carol", 7}));
    EXPECT_DOUBLE_EQ(queries.findOrder(3)->weight_kg, 7);
    EXPECT_TRUE(commands.removeOrder(3));
    EXPECT_FALSE(queries.findOrder(3));
    EXPECT_FALSE(commands.updateOrder({3, "Missing", 4}));
}

TEST_F(LogisticsTest, RouteCrudAndDuplicatePreserveExistingRecord) {
    EXPECT_TRUE(commands.createRoute({3, "Tver", "Rzhev", 90}));
    EXPECT_FALSE(commands.createRoute({3, "Tver", "Different", 50}));
    ASSERT_TRUE(queries.findRoute(3));
    EXPECT_EQ(queries.findRoute(3)->destination, "Rzhev");
    EXPECT_TRUE(commands.updateRoute({3, "Tver", "Rzhev", 100}));
    EXPECT_DOUBLE_EQ(queries.findRoute(3)->distance_km, 100);
    EXPECT_TRUE(commands.removeRoute(3));
    EXPECT_FALSE(queries.findRoute(3));
    EXPECT_FALSE(commands.removeRoute(3));
}

TEST_F(LogisticsTest, DeliveryCrudChangesKind) {
    addDeliveries();
    EXPECT_FALSE(commands.createDelivery(std::make_unique<CourierDelivery>(DeliveryIds{1, 2, 2})));
    ASSERT_TRUE(queries.findDelivery(1));
    EXPECT_EQ(queries.findDelivery(1)->kind, "courier");
    EXPECT_TRUE(commands.updateDelivery(std::make_unique<ExpressDelivery>(DeliveryIds{1, 2, 2})));
    EXPECT_EQ(queries.findDelivery(1)->kind, "express");
    EXPECT_EQ(queries.findDelivery(1)->destination, "Veliky Novgorod");
    EXPECT_TRUE(commands.removeDelivery(1));
    EXPECT_FALSE(queries.findDelivery(1));
}

TEST_F(LogisticsTest, MissingForeignKeysRejectChanges) {
    addDeliveries();
    EXPECT_FALSE(commands.createDelivery(std::make_unique<ExpressDelivery>(DeliveryIds{4, 99, 1})));
    EXPECT_FALSE(commands.updateDelivery(std::make_unique<ExpressDelivery>(DeliveryIds{1, 1, 99})));
    EXPECT_FALSE(commands.updateDelivery(std::make_unique<ExpressDelivery>(DeliveryIds{4, 1, 1})));
    EXPECT_FALSE(commands.createDelivery(nullptr));
    EXPECT_EQ(queries.findDelivery(1)->kind, "courier");
    EXPECT_FALSE(queries.findDelivery(4));
}

TEST_F(LogisticsTest, ReferencedParentsCannotBeRemoved) {
    addDeliveries();
    EXPECT_FALSE(commands.removeOrder(2));
    EXPECT_FALSE(commands.removeRoute(2));
    EXPECT_TRUE(commands.removeDelivery(3));
    EXPECT_TRUE(commands.removeOrder(2));
    EXPECT_TRUE(commands.removeRoute(2));
}

TEST_F(LogisticsTest, InvalidDataIsRejected) {
    EXPECT_FALSE(commands.createOrder({0, "Customer", 8}));
    EXPECT_FALSE(commands.updateOrder({1, "Alice", -1}));
    EXPECT_FALSE(commands.createOrder({3, "Customer", std::numeric_limits<double>::infinity()}));
    EXPECT_FALSE(commands.createRoute({3, "Origin", "", 100}));
    EXPECT_FALSE(commands.createRoute({3, "Origin", "Destination", 0}));
    EXPECT_THROW(WeightRange(10, 2), std::invalid_argument);
    EXPECT_THROW(DestinationCity(""), std::invalid_argument);
}

TEST_F(LogisticsTest, CourierAndExpressDifferInCostAndTime) {
    addDeliveries();
    const auto courier = queries.findDelivery(1);
    const auto express = queries.findDelivery(2);
    ASSERT_TRUE(courier && express);
    EXPECT_DOUBLE_EQ(courier->cost, 686);
    EXPECT_DOUBLE_EQ(express->cost, 1210);
    EXPECT_LT(express->transit_hours, courier->transit_hours);
}

TEST_F(LogisticsTest, WeightSelectionIncludesEndpoints) {
    addDeliveries();
    const auto selected = queries.select(WeightRange(2, 2));
    ASSERT_EQ(selected.size(), 2u);
    EXPECT_EQ(selected[0].ids.id, 1);
    EXPECT_EQ(selected[1].ids.id, 2);
    EXPECT_EQ(queries.count(WeightRange(10, 10)), 1u);
    EXPECT_EQ(queries.count(WeightRange(3, 9)), 0u);
}

TEST_F(LogisticsTest, CitySelectionMatchesDestinationAndReadsQuoting) {
    addDeliveries();
    std::istringstream input("\"Veliky Novgorod\"");
    const auto criterion = DestinationCity::read(input);
    ASSERT_TRUE(criterion);
    const auto selected = queries.select(*criterion);
    ASSERT_EQ(selected.size(), 1u);
    EXPECT_EQ(selected[0].ids.id, 3);
    EXPECT_EQ(queries.count(DestinationCity("Moscow")), 0u);
}

TEST_F(LogisticsTest, StatisticsAndEmptyAverage) {
    addDeliveries();
    const auto stats = queries.stats(DestinationCity("Tver"));
    EXPECT_EQ(stats.count, 2u);
    EXPECT_DOUBLE_EQ(stats.total_cost, 1896);
    EXPECT_DOUBLE_EQ(stats.average_cost, 948);
    const auto empty = queries.stats(DestinationCity("Omsk"));
    EXPECT_EQ(empty.count, 0u);
    EXPECT_DOUBLE_EQ(empty.total_cost, 0);
    EXPECT_DOUBLE_EQ(empty.average_cost, 0);
}

TEST_F(LogisticsTest, TopLimitsAndBreaksPriceTiesById) {
    addDeliveries();
    ASSERT_TRUE(commands.createDelivery(std::make_unique<CourierDelivery>(DeliveryIds{8, 2, 2})));
    const auto top = queries.top(2, AllDeliveries{});
    ASSERT_EQ(top.size(), 2u);
    EXPECT_EQ(top[0].ids.id, 3);
    EXPECT_EQ(top[1].ids.id, 8);
    EXPECT_TRUE(queries.top(0, AllDeliveries{}).empty());
    EXPECT_EQ(queries.top(99, WeightRange(2, 2)).size(), 2u);
}

TEST_F(LogisticsTest, ConditionalDeletionPreservesUnmatchedRecordsAndParents) {
    addDeliveries();
    EXPECT_EQ(commands.removeMatching(DestinationCity("Tver")), 2u);
    EXPECT_EQ(queries.count(AllDeliveries{}), 1u);
    EXPECT_FALSE(queries.findDelivery(1));
    EXPECT_TRUE(queries.findDelivery(3));
    EXPECT_TRUE(queries.findOrder(1));
    EXPECT_TRUE(queries.findRoute(1));
}

TEST_F(LogisticsTest, QueriesReadUpdatedParentRecords) {
    addDeliveries();
    ASSERT_TRUE(commands.updateOrder({1, "Alice", 4}));
    ASSERT_TRUE(commands.updateRoute({1, "Moscow", "Klin", 80}));
    EXPECT_EQ(queries.count(WeightRange(4, 4)), 2u);
    EXPECT_EQ(queries.count(DestinationCity("Tver")), 0u);
    EXPECT_EQ(queries.count(DestinationCity("Klin")), 2u);
    EXPECT_DOUBLE_EQ(queries.findDelivery(1)->cost, 622);
}

TEST_F(LogisticsTest, QueriesAcceptAdditionalDeliveryAndCriterion) {
    class Pickup final : public Delivery {
    public:
        using Delivery::Delivery;
        std::string_view kind() const noexcept override { return "pickup"; }
        double cost(const Order&, const Route&) const noexcept override { return 25; }
        double transitHours(const Route&) const noexcept override { return 12; }
    };
    class PickupOnly final : public SearchCriterion {
    public:
        bool matches(const Delivery& delivery, const Order&, const Route&) const noexcept override {
            return delivery.kind() == "pickup";
        }
    };
    addDeliveries();
    ASSERT_TRUE(commands.createDelivery(std::make_unique<Pickup>(DeliveryIds{4, 1, 1})));
    const auto results = queries.select(PickupOnly{});
    ASSERT_EQ(results.size(), 1u);
    EXPECT_EQ(results[0].ids.id, 4);
    EXPECT_DOUBLE_EQ(results[0].cost, 25);
}
