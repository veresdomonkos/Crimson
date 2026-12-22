#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <string>
#include <vector>

#include <crimson/types/type_builder.hpp>
#include <crimson/types/type_registry.hpp>
#include <crimson/types/value_types.hpp>

#include "support/log_counter.hpp"

namespace
{
    struct Ledger
    {
        std::vector<int> Entries;

        bool operator==(const Ledger&) const = default;
    };

    // Can't be copied, so a value of it can't either
    struct Vault
    {
        std::unique_ptr<int> Key = std::make_unique<int>(7);
    };

    struct Coin
    {
        int Worth = 1;
    };
}

namespace crimson
{
    template <>
    struct TypeDescription<Ledger>
    {
        static constexpr std::string_view kId = "test.ledger";
        static constexpr std::string_view kName = "Ledger";

        static void Describe(TypeBuilder<Ledger>& type) { type.Field("entries", "Entries", &Ledger::Entries); }
    };

    template <>
    struct TypeDescription<Vault>
    {
        static constexpr std::string_view kId = "test.vault";
        static constexpr std::string_view kName = "Vault";
    };

    template <>
    struct TypeDescription<Coin>
    {
        static constexpr std::string_view kId = "test.coin";
        static constexpr std::string_view kName = "Coin";
    };
}

using namespace crimson;
using crimson::tests::LogCounter;

TEST_CASE("A value is made from a known type, and gives it back as that type only", "[any value]")
{
    AnyValue value = AnyValue::Of(Ledger{ { 1, 2 } });

    REQUIRE(value);
    CHECK(value.Type() == &TypeOf<Ledger>());
    REQUIRE(value.TryAs<Ledger>());
    CHECK(value.TryAs<Ledger>()->Entries == std::vector<int>{ 1, 2 });
    CHECK_FALSE(value.TryAs<Coin>());

    const AnyValue& constant = value;
    CHECK(constant.TryAs<Ledger>() == value.TryAs<Ledger>());
}

TEST_CASE("An empty value has no type", "[any value]")
{
    const AnyValue none;
    CHECK_FALSE(none);
    CHECK_FALSE(none.Type());
    CHECK_FALSE(none.View());
    CHECK_FALSE(none.TryAs<Ledger>());
}

TEST_CASE("A copy of a value is a deep one", "[any value]")
{
    AnyValue first = AnyValue::Of(Ledger{ { 1 } });
    AnyValue second = first;

    REQUIRE(second.TryAs<Ledger>());
    second.TryAs<Ledger>()->Entries.push_back(2);

    CHECK(first.TryAs<Ledger>()->Entries.size() == 1);
    CHECK(second.TryAs<Ledger>()->Entries.size() == 2);
    CHECK(first.TryAs<Ledger>() != second.TryAs<Ledger>());
}

TEST_CASE("A value is changed through a pointer that checks its type", "[any value]")
{
    AnyValue value = AnyValue::Of(Ledger{});

    value.Patch([](MutAnyPtr target)
    {
        CHECK(target.Type() == &TypeOf<Ledger>());
        target.As<Ledger>().Entries.push_back(5);
    });

    CHECK(value.TryAs<Ledger>()->Entries == std::vector<int>{ 5 });
    CHECK(value.View().TryAs<Ledger>() == value.TryAs<Ledger>());

    // Nothing to change in an empty one
    AnyValue none;
    bool ran = false;
    none.Patch([&](MutAnyPtr) { ran = true; });
    CHECK_FALSE(ran);
}

TEST_CASE("A value that can't be copied logs, and its copy is empty", "[any value]")
{
    AnyValue vault = AnyValue::Of(Vault{});
    REQUIRE(vault.TryAs<Vault>());

    const LogCounter errors(LogLevel::Error, "can't be copied");

    const AnyValue copy = vault;
    CHECK(errors.Count() == 1);
    CHECK_FALSE(copy);
    CHECK_FALSE(copy.Type());

    // It can still be moved
    const AnyValue moved = std::move(vault);
    REQUIRE(moved.TryAs<Vault>());
    CHECK(*moved.TryAs<Vault>()->Key == 7);
    CHECK(errors.Count() == 1);

    // Copying an empty one is nothing to log
    const AnyValue none;
    const AnyValue copyOfNone = none;
    CHECK(errors.Count() == 1);
}

TEST_CASE("A type's value hooks make, copy and assign its values", "[any value]")
{
    TypeRegistry types;
    types.Register<Ledger>();

    const ValueHooks& hooks = *TypeOf<Ledger>().Value;

    AnyValue made = hooks.Construct();
    REQUIRE(made.TryAs<Ledger>());
    made.TryAs<Ledger>()->Entries = { 3 };

    AnyValue copy = hooks.Copy(made.View());
    CHECK(Equal(made.View(), copy.View()));

    copy.TryAs<Ledger>()->Entries.push_back(4);
    CHECK_FALSE(Equal(made.View(), copy.View()));

    copy.Patch([&](MutAnyPtr target) { hooks.Assign(target, made.View()); });
    CHECK(Equal(made.View(), copy.View()));

    // A type that can't be copied has none
    CHECK_FALSE(TypeOf<Vault>().Value);
}
