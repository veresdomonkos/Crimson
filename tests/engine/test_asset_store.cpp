#include <catch2/catch_test_macros.hpp>

#include <string>
#include <utility>

#include <entt/core/any.hpp>

#include <crimson/asset_manager/asset_store.hpp>

using namespace crimson;

TEST_CASE("A store finds its assets by reference, and takes only values of its type", "[asset store]")
{
    AssetStore<std::string> store;
    IAssetStore& erased = store;
    const AssetID id = AssetID::Generate();

    CHECK_FALSE(erased.Find(id));

    CHECK_FALSE(erased.Insert(id, entt::any(42)));
    CHECK_FALSE(erased.Contains(id));

    REQUIRE(erased.Insert(id, entt::any(std::string("stone"))));

    // The same object, not a copy, so a change through one shows in the other
    entt::any found = erased.Find(id);
    REQUIRE(found);
    CHECK(found.data() == store.Get(id));
    *static_cast<std::string*>(found.data()) = "wood";
    CHECK(*store.Get(id) == "wood");

    const entt::any constFound = std::as_const(erased).Find(id);
    CHECK(constFound.data() == store.Get(id));

    CHECK(erased.Erase(id));
    CHECK_FALSE(erased.Find(id));
    CHECK_FALSE(erased.Erase(id));
}
