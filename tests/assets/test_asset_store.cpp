#include <catch2/catch_test_macros.hpp>

#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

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
    TypedAssetStore<Stone> store;
    AssetStore& erased = store;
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

namespace
{
    AssetChanges<Stone> Taken(AssetChangeReader<Stone>& reader) { return reader.Take(); }

    // The ids as they are, as a typed one can only be made by the code that knows the type it is
    std::vector<AssetID> Plain(const std::vector<TypedAssetID<Stone>>& ids)
    {
        return std::vector<AssetID>(ids.begin(), ids.end());
    }
}

TEST_CASE("A reader's first take gives every asset that is stored as added", "[asset store]")
{
    TypedAssetStore<Stone> store;
    const AssetID a = AssetID::Generate();
    const AssetID b = AssetID::Generate();

    // Before there is a reader, nothing is logged
    store.Put(a, { "a" });
    store.Put(b, { "b" });
    CHECK(store.PendingChanges() == 0);

    AssetChangeReader<Stone> reader = store.Follow();
    store.Patch(b, [](Stone& stone) { stone.Name = "bee"; });

    const AssetChanges<Stone> first = reader.Take();
    CHECK(first.Added.size() == 2);
    CHECK(first.Changed.empty());
    CHECK(first.Removed.empty());

    const AssetChanges<Stone> second = reader.Take();
    CHECK(second.Added.empty());
    CHECK(second.Changed.empty());
    CHECK(second.Removed.empty());

    static_assert(!std::is_copy_constructible_v<AssetChangeReader<Stone>>);
    static_assert(std::is_nothrow_move_constructible_v<AssetChangeReader<Stone>>);
}

TEST_CASE("What is stored after a reader is made and before its first take is added", "[asset store]")
{
    TypedAssetStore<Stone> store;
    AssetChangeReader<Stone> reader = store.Follow();

    const AssetID id = AssetID::Generate();
    store.Put(id, { "one" });

    const AssetChanges<Stone> first = reader.Take();
    CHECK(Plain(first.Added) == std::vector{ id });
    CHECK(first.Changed.empty());
    CHECK(first.Removed.empty());
}

TEST_CASE("Each operation of a store is logged as what it did", "[asset store]")
{
    TypedAssetStore<Stone> store;
    AssetStore& erased = store;
    AssetChangeReader<Stone> reader = store.Follow();
    std::ignore = Taken(reader);

    const AssetID id = AssetID::Generate();

    SECTION("Putting a new asset is an add, and putting over one a change")
    {
        store.Put(id, { "one" });
        CHECK(Plain(Taken(reader).Added) == std::vector{ id });

        store.Put(id, { "two" });
        const AssetChanges<Stone> again = Taken(reader);
        CHECK(again.Added.empty());
        CHECK(Plain(again.Changed) == std::vector{ id });
    }

    SECTION("Inserting through the erased store logs the same")
    {
        REQUIRE(erased.Insert(id, AnyValue::Of(Stone{ "one" })));
        CHECK(Plain(Taken(reader).Added) == std::vector{ id });

        REQUIRE(erased.Insert(id, AnyValue::Of(Stone{ "two" })));
        CHECK(Plain(Taken(reader).Changed) == std::vector{ id });
    }

    SECTION("Patching is a change, through either side, and only when there is something to patch")
    {
        store.Put(id, { "one" });
        std::ignore = Taken(reader);

        CHECK(store.Patch(id, [](Stone& stone) { stone.Name = "two"; }));
        CHECK(Plain(Taken(reader).Changed) == std::vector{ id });

        erased.Patch(id, [](MutAnyPtr stone) { stone.As<Stone>().Name = "three"; });
        CHECK(Plain(Taken(reader).Changed) == std::vector{ id });

        CHECK_FALSE(store.Patch(AssetID::Generate(), [](Stone&) {}));
        erased.Patch(AssetID::Generate(), [](MutAnyPtr) {});

        const AssetChanges<Stone> none = Taken(reader);
        CHECK(none.Changed.empty());
    }

    SECTION("Erasing is a removal, and erasing what isn't there is nothing")
    {
        store.Put(id, { "one" });
        std::ignore = Taken(reader);

        CHECK(erased.Erase(id));
        CHECK_FALSE(erased.Erase(id));
        CHECK(Plain(Taken(reader).Removed) == std::vector{ id });
    }

    SECTION("Taking an add and a removal together is only the removal")
    {
        store.Put(id, { "one" });
        erased.Erase(id);

        const AssetChanges<Stone> changes = Taken(reader);
        CHECK(changes.Added.empty());
        CHECK(changes.Changed.empty());
        CHECK(Plain(changes.Removed) == std::vector{ id });
    }

    SECTION("An asset removed and back before anyone looked is a change, not a new one")
    {
        store.Put(id, { "one" });
        std::ignore = Taken(reader);

        erased.Erase(id);
        store.Put(id, { "two" });

        const AssetChanges<Stone> changes = Taken(reader);
        CHECK(changes.Added.empty());
        CHECK(Plain(changes.Changed) == std::vector{ id });
        CHECK(changes.Removed.empty());
    }

    SECTION("A change to what was added in the same take stays an add")
    {
        store.Put(id, { "one" });
        store.Patch(id, [](Stone& stone) { stone.Name = "two"; });

        const AssetChanges<Stone> changes = Taken(reader);
        CHECK(Plain(changes.Added) == std::vector{ id });
        CHECK(changes.Changed.empty());
    }
}

TEST_CASE("Readers advance on their own, and the log keeps only what a reader hasn't passed", "[asset store]")
{
    TypedAssetStore<Stone> store;
    const AssetID id = AssetID::Generate();

    // Nothing follows it, so nothing is kept
    store.Put(id, { "one" });
    CHECK(store.PendingChanges() == 0);

    AssetChangeReader<Stone> early = store.Follow();
    std::ignore = Taken(early);

    store.Patch(id, [](Stone& stone) { stone.Name = "two"; });
    CHECK(store.PendingChanges() == 1);

    // Made after the change, it starts with what is stored and has no change to take after that
    AssetChangeReader<Stone> late = store.Follow();
    CHECK(Plain(Taken(late).Added) == std::vector{ id });
    CHECK(Taken(late).Changed.empty());

    store.Patch(id, [](Stone& stone) { stone.Name = "three"; });
    CHECK(store.PendingChanges() == 2);

    CHECK(Plain(Taken(early).Changed) == std::vector{ id });
    CHECK(store.PendingChanges() == 1);

    // One reader taking doesn't take it from the other
    CHECK(Plain(Taken(late).Changed) == std::vector{ id });
    CHECK(store.PendingChanges() == 0);

    SECTION("A reader that is gone no longer holds the log")
    {
        {
            AssetChangeReader<Stone> gone = store.Follow();
            std::ignore = Taken(gone);
            store.Patch(id, [](Stone& stone) { stone.Name = "four"; });
            CHECK(store.PendingChanges() == 1);
        }

        std::ignore = Taken(early);
        std::ignore = Taken(late);
        CHECK(store.PendingChanges() == 0);
    }

    SECTION("A moved reader goes on from where it was")
    {
        store.Patch(id, [](Stone& stone) { stone.Name = "four"; });

        AssetChangeReader<Stone> moved = std::move(early);
        CHECK(Plain(Taken(moved).Changed) == std::vector{ id });
    }
}
