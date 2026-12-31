#include <catch2/benchmark/catch_benchmark.hpp>
#include <catch2/catch_test_macros.hpp>

#include <entt/entity/registry.hpp>
#include <glm/glm.hpp>

#include <crimson/runtime/game.hpp>
#include <crimson/runtime/query.hpp>
#include <crimson/runtime/scope.hpp>
#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/entity.hpp>
#include <crimson/scene/scene.hpp>
#include <crimson/types/class_builder.hpp>

using namespace crimson;

// How fast a Query goes through many entities, next to loops written by hand. Hidden, as only a Release build says anything:
//
//   crimson_tests "[benchmark]"
namespace
{
    constexpr int kEntities = 100000;

    struct SpeedComponent
    {
        glm::vec3 PerStep{ 0.0f, 0.0f, 0.001f };
    };

    struct PlaceComponent
    {
        glm::vec3 Position{ 0.0f };
    };

    void Describe(ComponentBuilder<SpeedComponent>& speed) { speed.Named("speed", "Speed"); }
    void Describe(ComponentBuilder<PlaceComponent>& place) { place.Named("place", "Place"); }

    using Moving = Query<const SpeedComponent, PlaceComponent>;

    struct Loops : EntryPoint
    {
        Moving* Entities = nullptr;
    };

    void Describe(ClassBuilder<Loops>& loops) { loops.Named("Loops").Inject(&Loops::Entities); }

    class LoopScope : public Scope
    {
    public:
        Loops* Made = nullptr;

        void Configure(ScopeContents& contents) override
        {
            Made = &contents.Add<Loops>();
            contents.Add<Moving>();
        }
    };

    void Describe(ScopeBuilder<LoopScope>& scope) { scope.Named("loopScope", "Loop Scope"); }
}

TEST_CASE("A query over 100,000 moving entities", "[.][benchmark]")
{
    entt::registry registry;
    for (int index = 0; index < kEntities; ++index)
    {
        const entt::entity entity = registry.create();
        registry.emplace<SpeedComponent>(entity);
        registry.emplace<PlaceComponent>(entity);
    }

    Scene world;
    const Entity level = world.CreateEntity("Level");
    const LoopScope& ofLevel = level.Emplace<LoopScope>();
    for (int index = 0; index < kEntities; ++index)
    {
        const Entity entity = world.Entities().Create(EntityID::Generate(), level);
        entity.Emplace<SpeedComponent>();
        entity.Emplace<PlaceComponent>();
    }

    Game game(world);
    Moving& ofAll = game.TopScope().Add<Moving>();
    game.Start();
    game.RunFrame(0.0);

    const auto move = [](Entity, const SpeedComponent& speed, PlaceComponent& place) { place.Position += speed.PerStep; };

    BENCHMARK("EnTT alone, not announced")
    {
        for (const auto [entity, speed, place] : registry.view<const SpeedComponent, PlaceComponent>().each())
            place.Position += speed.PerStep;
    };

    BENCHMARK("EnTT alone, announced")
    {
        for (const auto [entity, speed, place] : registry.view<const SpeedComponent, PlaceComponent>().each())
        {
            place.Position += speed.PerStep;
            registry.patch<PlaceComponent>(entity);
        }
    };

    BENCHMARK("Query of a scope's part") { ofLevel.Made->Entities->Each(move); };
    BENCHMARK("Query of the whole scene") { ofAll.Each(move); };
}
