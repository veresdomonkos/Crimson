#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/scene/entity.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/scene/scene_fragment.hpp>
#include <crimson/scene/scene_instances.hpp>

#include "support/health_components.hpp"
#include "support/scene_files.hpp"
#include "support/temp_folder.hpp"
#include "support/under_root.hpp"

using namespace crimson;
using crimson::tests::HealthBarComponent;
using crimson::tests::HealthComponent;
using crimson::tests::SaveScene;
using crimson::tests::SceneOf;
using crimson::tests::SceneWith;
using crimson::tests::TempFolder;
using crimson::tests::UnderRoot;
using crimson::tests::WrittenScene;

using HealthID = ComponentID<HealthComponent>;

static EntityID IdOf(ConstEntity entity) { return entity.Get<IdComponent>().Id; }

TEST_CASE("A component's id is its entity's, and isn't mixed up with another component's", "[component id]")
{
    // An entity's id is only one of a component when that is said
    static_assert(std::is_convertible_v<HealthID, EntityID>);
    static_assert(!std::is_convertible_v<EntityID, HealthID> && std::is_constructible_v<HealthID, EntityID>);

    constexpr auto comparable = []<typename A, typename B>(A*, B*) { return requires(A a, B b) { a == b; }; };
    static_assert(comparable(static_cast<HealthID*>(nullptr), static_cast<HealthID*>(nullptr)));
    static_assert(comparable(static_cast<HealthID*>(nullptr), static_cast<EntityID*>(nullptr)));
    static_assert(!comparable(static_cast<HealthID*>(nullptr), static_cast<ComponentID<LightComponent>*>(nullptr)));

    const EntityID entity = EntityID::Generate();
    CHECK(HealthID(entity) == entity);
    CHECK(HealthID(entity));
    CHECK_FALSE(HealthID());
}

TEST_CASE("An entity is found by a component's id while it has the component", "[component id]")
{
    static_assert(std::is_same_v<decltype(std::declval<const Scene&>().FindEntity(HealthID{})), ConstEntity>);
    static_assert(std::is_same_v<decltype(std::declval<Scene&>().FindEntity(HealthID{})), Entity>);

    Scene scene;
    const Entity player = scene.CreateEntity("Player");
    const HealthID health(IdOf(player));

    // As the scene and its entities give it, to be changed and to be read
    const auto found = [&](HealthID id)
    {
        const Entity entity = scene.FindEntity(id);
        CHECK(std::as_const(scene).FindEntity(id) == entity);
        CHECK(scene.Entities().FindEntity(id) == entity);
        CHECK(std::as_const(scene).Entities().FindEntity(id) == entity);
        return entity;
    };

    CHECK_FALSE(found({}));
    CHECK_FALSE(found(HealthID(EntityID::Generate())));

    // It is there, but has no health yet
    REQUIRE(scene.FindEntity(EntityID(health)));
    CHECK_FALSE(found(health));

    player.Emplace<HealthComponent>();
    REQUIRE(found(health) == player);
    found(health).Patch<HealthComponent>([](HealthComponent& component) { component.Max = 7; });
    CHECK(player.Get<HealthComponent>().Max == 7);

    player.Remove<HealthComponent>();
    CHECK_FALSE(found(health));
    player.Emplace<HealthComponent>();
    CHECK(found(health) == player);

    scene.DestroyEntity(player);
    CHECK_FALSE(found(health));
}

namespace
{
    // A project whose player has a health itself and one on its head, and a bar for each of them
    struct Players
    {
        TempFolder Temp;
        ProjectRuntime Runtime{ GetEngineResources(), Temp.Path() };
        AssetManager& Assets = Runtime.Assets();
        Scene Level;
        Entity First;
        Entity Second;

        Players()
        {
            RegisterIn(Runtime);

            Temp.Write("player.scene", SceneOf(R"({ "id": "00000000-0000-4000-8000-0000000000a0", "health": { "max": 5 }, "children": [
                { "id": "00000000-0000-4000-8000-0000000000a1", "name": "Head", "health": { "max": 2 } },
                { "id": "00000000-0000-4000-8000-0000000000a2", "name": "Bar", "healthBar": { "shows": "00000000-0000-4000-8000-0000000000a0" } },
                { "id": "00000000-0000-4000-8000-0000000000a3", "name": "Head Bar", "healthBar": { "shows": "00000000-0000-4000-8000-0000000000a1" } } ] })"));
            Temp.Write("level.scene", SceneWith(R"(
                { "id": "00000000-0000-4000-8000-0000000000c1", "name": "First", "instance": "player.scene" },
                { "id": "00000000-0000-4000-8000-0000000000c2", "name": "Second", "instance": "player.scene" })"));
            Assets.Refresh();

            Open(Level, Assets);
            First = Level.GetEntity(UnderRoot(Level).at(0));
            Second = Level.GetEntity(UnderRoot(Level).at(1));
        }

        static void RegisterIn(ProjectRuntime& runtime)
        {
            runtime.Types().Register<HealthComponent>();
            runtime.Types().Register<HealthBarComponent>();
        }

        static SceneID Open(Scene& scene, AssetManager& assets)
        {
            const SceneID id = assets.Load<SceneAsset>("level.scene");
            REQUIRE(id);
            scene.Open(assets.Get(id), assets, id);
            return id;
        }

        static Entity Child(Entity parent, size_t index) { return parent.GetEntities()->GetEntity(parent.Get<RelationshipComponent>().Children.at(index)); }

        // The placed player itself, or the head in it
        static Entity Part(Entity player, bool itself) { return itself ? player : Child(player, 0); }

        Entity BarFor(Entity shown)
        {
            const Entity bar = Level.CreateEntity("Level Bar");
            bar.Emplace<HealthBarComponent>(HealthID(IdOf(shown)));
            return bar;
        }

        // What a bar shows, in the scene it is in
        static Entity ShownBy(Entity bar) { return bar.GetEntities()->FindEntity(bar.Get<HealthBarComponent>().Shows); }
    };
}

TEST_CASE_METHOD(Players, "A component of a placed scene, or of what is in it, is still named after saving and opening", "[component id]")
{
    const bool itself = GENERATE(true, false);
    const Entity bar = BarFor(Part(Second, itself));
    REQUIRE(ShownBy(bar) == Part(Second, itself));

    // Only the entity's id is in the file
    const nlohmann::json saved = nlohmann::json::parse(WrittenScene(Assets, Level)).at("root").at("children").at(2);
    CHECK(saved.at("healthBar") == nlohmann::json{ { "shows", IdOf(Part(Second, itself)).ToString() } });

    REQUIRE(SaveScene(Assets, Assets.Database().Find<SceneAsset>("level.scene"), Level));

    // As the project is the next time, with nothing kept from this one
    ProjectRuntime later(GetEngineResources(), Temp.Path());
    RegisterIn(later);
    Scene scene;
    Open(scene, later.Assets());

    const Entity shown = ShownBy(scene.GetEntity(UnderRoot(scene).at(2)));
    REQUIRE(shown);
    CHECK(shown == Part(scene.GetEntity(UnderRoot(scene).at(1)), itself));
    CHECK(shown.Get<HealthComponent>().Max == (itself ? 5 : 2));
}

TEST_CASE_METHOD(Players, "A bar inside a placed scene shows the health of its own copy", "[component id]")
{
    for (const Entity player : { First, Second })
    {
        CHECK(ShownBy(Child(player, 1)) == player);
        CHECK(ShownBy(Child(player, 2)) == Child(player, 0));
    }
}

TEST_CASE_METHOD(Players, "A copied bar shows what was copied with it, and else what it showed", "[component id]")
{
    const bool itself = GENERATE(true, false);
    const Entity bar = BarFor(Part(First, itself));

    SECTION("With the player")
    {
        const std::vector<Entity> made = scene_fragments::Duplicate(Level, std::vector<ConstEntity>{ bar, First }, Assets, SceneID{});
        REQUIRE(made.size() == 2);
        CHECK(ShownBy(made[0]) == Part(made[1], itself));
        CHECK(ShownBy(bar) == Part(First, itself));
    }

    SECTION("On its own")
    {
        const std::vector<Entity> made = scene_fragments::Duplicate(Level, std::vector<ConstEntity>{ bar }, Assets, SceneID{});
        REQUIRE(made.size() == 1);
        CHECK(ShownBy(made[0]) == Part(First, itself));
    }

    SECTION("Pasted with the player in another scene, and without it")
    {
        Scene other;
        const std::string both = scene_fragments::Write(std::vector<ConstEntity>{ bar, First }, Assets);
        const std::vector<Entity> made = scene_fragments::Paste(both, other, other.GetRoot(), 0, Assets, SceneID{});
        REQUIRE(made.size() == 2);
        CHECK(ShownBy(made[0]) == Part(made[1], itself));

        const std::string alone = scene_fragments::Write(std::vector<ConstEntity>{ bar }, Assets);
        const std::vector<Entity> lost = scene_fragments::Paste(alone, other, other.GetRoot(), 0, Assets, SceneID{});
        REQUIRE(lost.size() == 1);
        CHECK_FALSE(lost[0].Get<HealthBarComponent>().Shows);
    }
}

TEST_CASE_METHOD(Players, "A copied bar keeps naming an entity whose health is gone for now", "[component id]")
{
    const Entity rock = Level.CreateEntity("Rock");
    const Entity bar = BarFor(rock);

    const std::vector<Entity> made = scene_fragments::Duplicate(Level, std::vector<ConstEntity>{ bar }, Assets, SceneID{});
    REQUIRE(made.size() == 1);
    CHECK_FALSE(ShownBy(made[0]));

    rock.Emplace<HealthComponent>();
    CHECK(ShownBy(made[0]) == rock);
}
