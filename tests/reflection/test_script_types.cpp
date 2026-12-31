#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/assets/material.hpp>
#include <crimson/assets/mesh.hpp>
#include <crimson/assets/value_json.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/bootstrap/engine.hpp>
#include <crimson/scene/component_types.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/entity_copy.hpp>
#include <crimson/scene/entity_fields.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/scene/scene_asset.hpp>

#include "support/log_counter.hpp"
#include "support/script_types.hpp"
#include "support/temp_folder.hpp"
#include "support/under_root.hpp"

using namespace crimson;
using namespace crimson::tests;

namespace
{
    // A quest a script would define: a text, another script class, and the script's own list of that class
    struct Fixture
    {
        TempFolder Temp;
        ProjectRuntime Runtime{ GetEngineResources(), RegisterEngineTypes, Temp.Path() };
        AssetManager& Assets = Runtime.Assets();
        TypeRegistry& Types = Runtime.Types();

        MaterialID Gold = Assets.Database().Find<Material>("engine/materials/M_Default.mat");

        const TypeInfo& Reward = *RegisterScriptStruct(Types, "reward", "Reward", {
            { "look", "Look", MaterialID{} },
            { "amount", "Amount", int32_t{ 1 } },
            { "giver", "Giver", EntityID{} } });

        const TypeInfo& Rewards = *RegisterScriptList(Types, "rewards", "Rewards", Reward);

        const TypeInfo& Quest = *RegisterScriptComponent(Types, "quest", "Quest", {
            { "title", "Title", std::string("untitled") },
            { "main", "Main", AnyValue::New(Reward) },
            { "extra", "Extra", AnyValue::New(Rewards) } });

        // The value under the fields in the object
        static MutAnyPtr In(MutAnyPtr object, std::initializer_list<std::string_view> keys)
        {
            for (const std::string_view key : keys)
                object = object.Type()->FindField(key)->In(object);

            return object;
        }

        // Fills the quest's every value, with the giver in each place an entity can be
        void Fill(MutAnyPtr quest, EntityID giver) const
        {
            In(quest, { "title" }).As<std::string>() = "Dig";
            In(quest, { "main", "look" }).As<MaterialID>() = Gold;
            In(quest, { "main", "giver" }).As<EntityID>() = giver;

            const MutAnyPtr extra = In(quest, { "extra" });
            Rewards.List.Resize(extra, 2);
            In(Rewards.List.MutableAt(extra, 1), { "amount" }).As<int32_t>() = 9;
            In(Rewards.List.MutableAt(extra, 1), { "giver" }).As<EntityID>() = giver;
        }

        [[nodiscard]] AnyValue Filled(EntityID giver) const
        {
            AnyValue quest = AnyValue::New(Quest);
            quest.Patch([&](MutAnyPtr object) { Fill(object, giver); });
            return quest;
        }
    };
}

TEST_CASE_METHOD(Fixture, "A script type is written and read by the same functions as a C++ one", "[script types]")
{
    const EntityID giver = EntityID::Generate();
    const AnyValue quest = Filled(giver);

    const std::optional<Json> written = WriteValue(quest.View(), Assets.Database());
    REQUIRE(written);
    CHECK(written->at("title") == "Dig");
    CHECK(written->at("main").at("look") == asset_references::Write(Assets.Database(), Gold));
    CHECK(written->at("main").at("giver") == giver.ToString());
    REQUIRE(written->at("extra").size() == 2);
    CHECK(written->at("extra")[0].at("amount") == 1);
    CHECK(written->at("extra")[1].at("amount") == 9);

    AnyValue read = AnyValue::New(Quest);
    read.Patch([&](MutAnyPtr object) { CHECK(ReadValue(*written, object, { Assets.Database(), "test", "quest" })); });
    CHECK(Equal(read.View(), quest.View()));

    // What it refers to is found in the JSON too, without making one
    Json walked = *written;
    int references = 0;
    WalkValueReferences(Quest, walked, [&](Json&, const TypeInfo& type, std::string_view) { references += &type == &TypeOf<Material>(); return false; });
    CHECK(references == 3);
}

TEST_CASE_METHOD(Fixture, "A script value is copied and compared whole, down to what is nested", "[script types]")
{
    const AnyValue quest = Filled(EntityID::Generate());
    AnyValue copy = quest;
    CHECK(Equal(copy.View(), quest.View()));

    // The copy has values of its own
    copy.Patch([&](MutAnyPtr object) { In(Rewards.List.MutableAt(In(object, { "extra" }), 1), { "amount" }).As<int32_t>() = 10; });
    CHECK_FALSE(Equal(copy.View(), quest.View()));

    copy.Patch([&](MutAnyPtr object) { Quest.Object.Assign(object, quest.View()); });
    CHECK(Equal(copy.View(), quest.View()));
}

TEST_CASE_METHOD(Fixture, "The assets and entities in a script value are found, however deep", "[script types]")
{
    const EntityID before = EntityID::Generate();
    const EntityID after = EntityID::Generate();
    AnyValue quest = Filled(before);

    std::vector<AssetID> assets;
    ForEachReference(quest.View(), Types, [&](AssetID id) { assets.push_back(id); });
    CHECK(assets == std::vector{ AssetID(Gold) });

    quest.Patch([&](MutAnyPtr object) { RetargetEntities(object, [&](EntityID id) { return id == before ? after : id; }); });
    CHECK(Equal(quest.View(), Filled(after).View()));
}

TEST_CASE_METHOD(Fixture, "A script component is saved, loaded and copied like a C++ one", "[script types]")
{
    SceneAsset scene;
    const Entity entity = scene.Entities.Create("Board", EntityID::Generate(), scene.Entities.GetRoot());
    entity.Emplace(Quest);
    entity.Patch(Quest, [&](MutAnyPtr quest) { Fill(quest, EntityID::Generate()); });

    const std::string text = Assets.WriteAsset<SceneAsset>(scene);
    const auto loaded = Assets.ParseAsset<SceneAsset>(text, "test");
    REQUIRE(loaded);
    CHECK(Assets.WriteAsset<SceneAsset>(*loaded) == text);
    CHECK(Equal(loaded->Entities.Find(UnderRoot(loaded->Entities)[0], Quest), entity.Find(Quest)));

    const Entity other = scene.Entities.Create("Other", EntityID::Generate(), scene.Entities.GetRoot());
    scene.Entities.CopyComponent(Quest, scene.Entities, entity.GetRaw(), other.GetRaw());
    CHECK(Equal(other.Find(Quest), entity.Find(Quest)));
}

TEST_CASE_METHOD(Fixture, "A field of a script type can't be a component, an asset or an importer, which is logged", "[script types]")
{
    const LogCounter errors(LogLevel::Error, "which isn't a value");
    TypeInfo* bag = Types.RegisterRuntimeType("bag", "Bag");
    REQUIRE(bag);

    // Nothing is read from it, as only what it says it is matters
    const auto add = [&](std::string key, const TypeInfo& type) { RuntimeStructBuilder(*bag).Export(std::move(key), type, [](void* owner) { return owner; }); };

    add("light", TypeOf<LightComponent>());
    add("quest", Quest);
    add("material", TypeOf<Material>());
    add("importer", TypeOf<ObjImporter>());
    CHECK(errors.Count() == 4);
    CHECK(bag->Fields.empty());

    // Nor a list of one
    const TypeInfo& quests = *RegisterScriptList(Types, "quests", "Quests", Quest);
    add("quests", quests);
    CHECK(errors.Count() == 5);

    add("reward", Reward);
    add("rewards", Rewards);
    add("material", TypeOf<MaterialID>());
    CHECK(errors.Count() == 5);
    CHECK(bag->Fields.size() == 3);
}

TEST_CASE_METHOD(Fixture, "A script's reference to a component works like a C++ one, and says which component it is to", "[script types]")
{
    const TypeInfo& health = *RegisterScriptComponent(Types, "health", "Health", { { "max", "Max", int32_t{ 3 } } });
    const TypeInfo& toHealth = *RegisterScriptReference(Types, "healthRef", "Health Reference", health);
    const TypeInfo& toHealths = *RegisterScriptList(Types, "healthRefs", "Health References", toHealth);
    const TypeInfo& bar = *RegisterScriptComponent(Types, "healthBar", "Health Bar", {
        { "shows", "Shows", AnyValue::New(toHealth) },
        { "others", "Others", AnyValue::New(toHealths) } });

    // What a script engine reads of a field to give it the right object
    const FieldInfo& shows = *bar.FindField("shows");
    CHECK(shows.Type->Kind == ValueKind::Entity);
    CHECK(shows.Type->EntityId.Refers == &health);

    SceneEntities entities;
    const Entity guard = entities.Create("Guard", EntityID::Generate(), entities.GetRoot());
    guard.Emplace(health);
    const EntityID guardId = guard.Get<IdComponent>().Id;

    const Entity shown = entities.Create("Bar", EntityID::Generate(), entities.GetRoot());
    shown.Emplace(bar);
    CHECK_FALSE(WriteValue(shown.Find(bar), Assets.Database())->contains("shows"));

    shown.Patch(bar, [&](MutAnyPtr component)
    {
        shows.Type->EntityId.Set(shows.In(component), guardId);
        toHealths.List.Resize(In(component, { "others" }), 2);
        toHealth.EntityId.Set(toHealths.List.MutableAt(In(component, { "others" }), 1), guardId);
    });

    const auto named = [&](Entity entity) { return shows.Type->EntityId.Get(shows.In(entity.Find(bar))); };
    CHECK(entities.FindEntity(named(shown)).Has(*shows.Type->EntityId.Refers));

    const std::optional<Json> written = WriteValue(shown.Find(bar), Assets.Database());
    REQUIRE(written);
    CHECK(*written == Json{ { "shows", guardId.ToString() }, { "others", { nullptr, guardId.ToString() } } });

    AnyValue read = AnyValue::New(bar);
    CHECK_FALSE(Equal(read.View(), shown.Find(bar)));
    read.Patch([&](MutAnyPtr object) { CHECK(ReadValue(*written, object, { Assets.Database(), "test", "healthBar" })); });
    CHECK(Equal(read.View(), shown.Find(bar)));

    // A copy of its entity can be pointed at another one, which leaves the original alone
    const Entity copy = CopyEntityAlone(shown, EntityID::Generate(), entities, entities.GetRoot(), Types);
    const EntityID after = EntityID::Generate();
    RetargetOwnComponents(std::vector<Entity>{ copy }, Types, [&](EntityID id) { return id == guardId ? after : id; });
    CHECK(named(copy) == after);
    CHECK(toHealth.EntityId.Get(toHealths.List.At(bar.FindField("others")->In(copy.Find(bar)), 1)) == after);
    CHECK(named(shown) == guardId);
}
