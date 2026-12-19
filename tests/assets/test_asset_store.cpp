#include <catch2/catch_test_macros.hpp>

#include <string>
#include <utility>

#include <crimson/assets/asset_store.hpp>

#include "support/log_counter.hpp"

namespace
{
    struct Stone
    {
        std::string Name;
    };

    struct Wood {};
}

namespace crimson
{
    template <>
    struct TypeDescription<Stone>
    {
        static constexpr std::string_view kId = "test.stone";
        static constexpr std::string_view kName = "Stone";
    };

    template <>
    struct TypeDescription<Wood>
    {
        static constexpr std::string_view kId = "test.wood";
        static constexpr std::string_view kName = "Wood";
    };
}

using namespace crimson;
using crimson::tests::LogCounter;

TEST_CASE("A store finds its assets by reference, and takes only values of its type", "[asset store]")
{
    AssetStore<Stone> store;
    IAssetStore& erased = store;
    const AssetID id = AssetID::Generate();

    CHECK(&erased.Type() == &TypeOf<Stone>());
    CHECK_FALSE(erased.Find(id));

    {
        const LogCounter errors(LogLevel::Error, "can't be put in the assets of type Stone");

        CHECK_FALSE(erased.Insert(id, AnyValue::Of(Wood{})));
        CHECK_FALSE(erased.Insert(id, AnyValue()));
        CHECK(errors.Count() == 2);
    }

    CHECK_FALSE(erased.Contains(id));

    REQUIRE(erased.Insert(id, AnyValue::Of(Stone{ "stone" })));

    // The same object, not a copy, so a change through one shows in the other
    const ConstAnyPtr found = std::as_const(erased).Find(id);
    REQUIRE(found);
    CHECK(found.TryAs<Stone>() == store.Get(id));

    erased.Patch(id, [](MutAnyPtr asset) { asset.As<Stone>().Name = "wood"; });
    CHECK(store.Get(id)->Name == "wood");

    CHECK(erased.Erase(id));
    CHECK_FALSE(erased.Find(id));
    CHECK_FALSE(erased.Erase(id));
}
