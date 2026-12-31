#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <vector>

#include <glm/gtc/quaternion.hpp>
#include <nlohmann/json.hpp>

#include <crimson/assets/asset_fields.hpp>
#include <crimson/assets/asset_manager.hpp>
#include <crimson/assets/material.hpp>
#include <crimson/assets/mesh.hpp>
#include <crimson/assets/texture.hpp>
#include <crimson/assets/value_json.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/bootstrap/engine.hpp>
#include <crimson/renderer/light.hpp>
#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/entity_fields.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/reflection/type_builder.hpp>

#include "support/health_components.hpp"
#include "support/log_counter.hpp"
#include "support/script_types.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::tests::LogCounter;
using crimson::tests::TempFolder;

namespace
{
    // One member of every value type a field can be
    struct Sample
    {
        bool Flag = false;
        int32_t Count = 0;
        float Amount = 0.0f;
        glm::vec3 Offset{ 0.0f };
        glm::quat Turn{ 1.0f, 0.0f, 0.0f, 0.0f };
        std::string Title;
        Color Tint{ glm::vec3(0.0f) };
        LightType Kind = LightType::Point;
        TextureID Image;
        std::vector<MaterialID> Materials;
        std::map<std::string, TextureID> Textures;
        std::map<std::string, glm::vec4> Values;
        EntityID Owner;
        InputButton Fire;
        CollisionLayerID Layer;
    };

    void Describe(TypeBuilder<Sample>& sample)
    {
        sample.Named("test.sample", "Sample")
            .Export("flag", &Sample::Flag)
            .Export("count", &Sample::Count).Range(0.0f, 9.0f).Speed(1.0f)
            .Export("amount", &Sample::Amount)
            .Export("offset", &Sample::Offset).Uniform()
            .Export("turn", &Sample::Turn).Speed(0.5f)
            .Export("title", &Sample::Title)
            .Export("tint", &Sample::Tint)
            .Export("kind", &Sample::Kind)
            .Export("image", &Sample::Image)
            .Export("materials", &Sample::Materials)
            .Export("textures", &Sample::Textures)
            .Export("values", &Sample::Values)
            .Export("owner", &Sample::Owner)
            .Export("fire", &Sample::Fire)
            .Export("layer", &Sample::Layer);
    }

    struct Links
    {
        EntityID Target;
        std::vector<EntityID> Targets;
        std::map<std::string, EntityID> Named;
    };

    void Describe(TypeBuilder<Links>& links)
    {
        links.Export("target", &Links::Target).Export("targets", &Links::Targets).Export("named", &Links::Named);
    }

    // References to a component, in each place a value can be
    struct Shown
    {
        ComponentID<crimson::tests::HealthComponent> One;
        std::vector<ComponentID<crimson::tests::HealthComponent>> List;
        std::map<std::string, ComponentID<crimson::tests::HealthComponent>> Named;
    };

    void Describe(TypeBuilder<Shown>& shown) { shown.Export("one", &Shown::One).Export("list", &Shown::List).Export("named", &Shown::Named); }

    // Rotations that nobody set, as a game's component can have
    struct Turns
    {
        glm::quat One;
        std::vector<glm::quat> List;
        std::map<std::string, glm::quat> Named;
    };

    void Describe(TypeBuilder<Turns>& turns) { turns.Export("one", &Turns::One).Export("list", &Turns::List).Export("named", &Turns::Named); }

    // A struct in a struct
    struct LinksWrapper
    {
        Links Inner;
    };

    void Describe(TypeBuilder<LinksWrapper>& wrapper) { wrapper.Export("inner", &LinksWrapper::Inner); }

    struct Icon
    {
        TextureID Image;
        int32_t Count = 0;
    };

    void Describe(TypeBuilder<Icon>& icon) { icon.Export("image", &Icon::Image).Export("count", &Icon::Count); }

    struct Wrapper
    {
        Icon Settings;
        float Loose = 0.0f;
    };

    void Describe(TypeBuilder<Wrapper>& wrapper) { wrapper.Export("settings", &Wrapper::Settings).Export("loose", &Wrapper::Loose); }

    // Another type, which none of the fields are of
    struct Stranger {};

    void Describe(TypeBuilder<Stranger>& stranger) { stranger.Named("test.stranger", "Stranger"); }

    // Without a Describe, so nothing can be done with one through the type system
    struct Unmarked
    {
        int Value = 0;
    };

    struct Mixed
    {
        Links Marked;
        Unmarked Plain;
        LightComponent Light;
        std::vector<LightComponent> Lights;
        std::map<std::string, Material> Materials;
        ObjImporter Importer;
    };

    template <auto Member>
    concept CanBeField = requires(TypeBuilder<Mixed>& mixed) { mixed.Export("key", Member); };

    const FieldInfo& Find(const std::vector<FieldInfo>& fields, std::string_view key)
    {
        const auto found = std::ranges::find(fields, key, &FieldInfo::Key);
        REQUIRE(found != fields.end());
        return *found;
    }

    // Apart from the fixture, so the files are there before the asset manager looks
    struct ProjectFiles
    {
        TempFolder Temp;

        ProjectFiles() { Temp.Write("image.bmp", ""); }
    };

    struct Fixture : ProjectFiles
    {
        ProjectRuntime Runtime{ GetEngineResources(), RegisterEngineTypes, Temp.Path() };
        AssetManager& Assets = Runtime.Assets();
        const std::vector<FieldInfo>& Fields = TypeOf<Sample>().Fields;

        [[nodiscard]] nlohmann::ordered_json Write(const Sample& sample) const
        {
            return documents::Write(&sample, Assets.Database());
        }

        bool Read(const nlohmann::ordered_json& json, Sample& sample) const
        {
            return documents::Read(json, &sample, Assets.Database(), "test");
        }
    };
}

static_assert(!Serializable<LightComponent> && !Serializable<Material>);

// An id of one kind isn't one of another
static_assert(!std::is_convertible_v<EntityID, ActionID> && !std::is_convertible_v<ActionID, CollisionLayerID> && !std::is_convertible_v<CollisionLayerID, EntityID>);
static_assert(!std::is_constructible_v<EntityID, ActionID> && !std::is_constructible_v<CollisionLayerID, ActionID>);

// What isn't described as a value can't be a field: an unmarked type, a component, an asset, an importer, or a list of one
static_assert(CanBeField<&Mixed::Marked>);
static_assert(!CanBeField<&Mixed::Plain> && !CanBeField<&Mixed::Light> && !CanBeField<&Mixed::Lights>);
static_assert(!CanBeField<&Mixed::Materials> && !CanBeField<&Mixed::Importer>);

// And a list or a map of such values
static_assert(Serializable<std::vector<int32_t>> && Serializable<std::map<std::string, bool>>);
static_assert(Serializable<std::vector<Links>> && !Serializable<std::vector<LightComponent>> && !Serializable<std::map<std::string, Material>>);
static_assert(!Serializable<std::vector<bool>>);

TEST_CASE_METHOD(Fixture, "Every kind of value reads back as it was written", "[value types]")
{
    const TextureID image = Assets.Database().Find<Texture>("image.bmp");
    REQUIRE(image);

    Sample sample;
    sample.Flag = true;
    sample.Count = -7;
    sample.Amount = 0.1f;
    sample.Offset = glm::vec3(1.5f, -2.0f, 0.3f);
    sample.Turn = glm::quat(glm::radians(glm::vec3(10.0f, 20.0f, 30.0f)));
    sample.Title = "hello";
    sample.Tint = Color{ glm::vec3(0.5f, 0.25f, 0.125f) };
    sample.Kind = LightType::Spot;
    sample.Image = image;
    sample.Materials = { Assets.Database().Find<Material>("engine/materials/M_Default.mat"), MaterialID{} };
    sample.Textures = { { "ColorMap", image } };
    sample.Values = { { "Color", glm::vec4(0.1f, 1.0f, 0.0f, 1.0f) } };
    sample.Owner = EntityID::Generate();
    sample.Fire = InputButton{ ActionID::Generate() };
    sample.Layer = CollisionLayerID::Generate();

    const nlohmann::ordered_json written = Write(sample);

    CHECK(written.at("flag") == true);
    CHECK(written.at("count") == -7);
    CHECK(written.at("kind") == "spot");
    CHECK(written.at("title") == "hello");

    // Short, rather than what the float is exactly
    CHECK(written.at("amount").dump() == "0.1");

    CHECK(written.at("values").at("Color").dump() == "[0.1,1.0,0.0,1.0]");

    Sample read;
    REQUIRE(Read(written, read));

    CHECK(read.Flag);
    CHECK(read.Count == -7);
    CHECK(read.Amount == 0.1f);
    CHECK(read.Offset == sample.Offset);
    CHECK(read.Turn == sample.Turn);
    CHECK(read.Title == "hello");
    CHECK(read.Tint == sample.Tint);
    CHECK(read.Kind == LightType::Spot);
    CHECK(read.Image == image);
    CHECK(read.Materials == sample.Materials);
    CHECK(read.Textures == sample.Textures);
    CHECK(read.Values == sample.Values);
    CHECK(read.Owner == sample.Owner);
    CHECK(read.Fire == sample.Fire);
    CHECK(read.Layer == sample.Layer);

    CHECK(Write(read) == written);
}

TEMPLATE_TEST_CASE("A persistent id reads back from its text, and is a key", "[value types]", EntityID, ActionID, CollisionLayerID)
{
    const TestType first = TestType::Generate();
    const TestType second = TestType::Generate();
    CHECK(first != second);
    CHECK_FALSE(TestType{});
    CHECK(TestType::FromString(first.ToString()) == first);

    const std::unordered_map<TestType, int> byId = { { first, 1 }, { second, 2 } };
    CHECK(byId.at(second) == 2);
}

TEST_CASE_METHOD(Fixture, "A key that isn't there keeps what the member was made as", "[value types]")
{
    Sample read;
    read.Count = 4;

    REQUIRE(Read(nlohmann::ordered_json::object(), read));
    CHECK(read.Count == 4);
}

TEST_CASE_METHOD(Fixture, "What is left out of a file is the empty map, and the unset entity and action", "[value types]")
{
    const nlohmann::ordered_json written = Write(Sample{});

    CHECK_FALSE(written.contains("owner"));
    CHECK_FALSE(written.contains("fire"));
    CHECK_FALSE(written.contains("textures"));
    CHECK_FALSE(written.contains("values"));

    // A list is written, even without any
    CHECK(written.at("materials") == nlohmann::ordered_json::array());
}

TEST_CASE_METHOD(Fixture, "An enum key it doesn't know keeps the default, with a warning", "[value types]")
{
    const LogCounter warnings(LogLevel::Warn, "unknown kind 'laser'");

    Sample read;
    REQUIRE(Read({ { "kind", "laser" } }, read));

    CHECK(read.Kind == LightType::Point);
    CHECK(warnings.Count() == 1);
}

TEST_CASE_METHOD(Fixture, "A value of the wrong JSON type fails the document, once", "[value types]")
{
    const LogCounter errors(LogLevel::Error, "Invalid document 'test'");

    Sample read;
    CHECK_FALSE(Read({ { "count", "many" } }, read));
    CHECK_FALSE(Read({ { "materials", "not a list" } }, read));
    CHECK(errors.Count() == 2);
}

TEST_CASE_METHOD(Fixture, "A reference to what isn't there keeps its id, and is written back", "[value types]")
{
    const LogCounter warnings(LogLevel::Warn, "");

    Sample read;
    REQUIRE(Read({ { "image", "gone.bmp" }, { "textures", { { "Slot", "also gone.bmp" } } } }, read));

    REQUIRE(read.Image);
    CHECK(Assets.Database().IsMissing(read.Image));
    CHECK(Assets.Database().GetMissing(read.Image)->Path == "gone.bmp");
    CHECK(read.Textures.at("Slot"));

    CHECK(Write(read).at("image") == "gone.bmp");
    CHECK(warnings.Count() >= 2);
}

TEST_CASE_METHOD(Fixture, "A vector that isn't four numbers fails the document, named in the error", "[value types]")
{
    const LogCounter errors(LogLevel::Error, "isn't a list of 4 numbers");

    Sample read;
    CHECK_FALSE(Read({ { "values", { { "Short", { 1, 2, 3 } } } } }, read));
    CHECK_FALSE(Read({ { "values", { { "Long", { 1, 2, 3, 4, 5 } } } } }, read));
    CHECK_FALSE(Read({ { "values", { { "Single", 1 } } } }, read));
    CHECK(errors.Count() == 3);
}

TEST_CASE_METHOD(Fixture, "A rotation is x, y, z, w in a file, and one that isn't of length 1 is made so", "[value types]")
{
    Sample sample;
    sample.Turn = glm::quat(0.5f, -0.5f, 0.5f, 0.5f);
    CHECK(Write(sample).at("turn").dump() == "[-0.5,0.5,0.5,0.5]");

    Sample read;
    REQUIRE(Read({ { "turn", { 0, 3, 0, 4 } } }, read));
    CHECK(read.Turn == glm::quat(0.8f, 0.0f, 0.6f, 0.0f));

    const LogCounter zeros(LogLevel::Error, "'turn' is all zeros");
    const LogCounter angles(LogLevel::Error, "'turn' isn't a list of 4 numbers");

    CHECK_FALSE(Read({ { "turn", { 0, 0, 0, 0 } } }, read));
    CHECK_FALSE(Read({ { "turn", { 0, 90, 0 } } }, read));
    CHECK(zeros.Count() == 1);
    CHECK(angles.Count() == 1);
}

TEST_CASE_METHOD(Fixture, "A rotation that was never set is no turn, and what is written of it can be read", "[value types]")
{
    AnyValue made = AnyValue::New(TypeOf<Turns>());
    Turns& turns = *made.TryAs<Turns>();

    const FieldInfo& list = *TypeOf<Turns>().FindField("list");
    list.Type->List.Resize(list.In(MutAnyPtr(&turns)), 1);
    const FieldInfo& named = *TypeOf<Turns>().FindField("named");
    named.Type->Map.Insert(named.In(MutAnyPtr(&turns)), "a");

    const nlohmann::ordered_json written = documents::Write(&turns, Assets.Database());
    CHECK(written.dump() == R"({"one":[0.0,0.0,0.0,1.0],"list":[[0.0,0.0,0.0,1.0]],"named":{"a":[0.0,0.0,0.0,1.0]}})");

    Turns read;
    REQUIRE(documents::Read(written, &read, Assets.Database(), "test"));
    CHECK(read.List == turns.List);
}

TEST_CASE_METHOD(Fixture, "The walk visits the asset fields, with a map's slot as the place", "[value types]")
{
    nlohmann::ordered_json file = {
        { "image", "image.bmp" },
        { "materials", { "a.mat", "b.mat" } },
        { "textures", { { "ColorMap", "image.bmp" }, { "NormalMap", "image.bmp" } } },
        { "title", "image.bmp" }
    };

    std::vector<std::pair<std::string, std::string>> visits;

    CHECK_FALSE(WalkValueReferences(TypeOf<Sample>(), file, [&](nlohmann::ordered_json&, const TypeInfo& type, std::string_view place)
    {
        visits.emplace_back(type.Name, std::string(place));
        return false;
    }));

    CHECK(visits == std::vector<std::pair<std::string, std::string>>{
        { "Texture", "" }, { "Material", "" }, { "Material", "" }, { "Texture", "ColorMap" }, { "Texture", "NormalMap" } });

    CHECK(WalkValueReferences(TypeOf<Sample>(), file, [](nlohmann::ordered_json&, const TypeInfo&, std::string_view) { return true; }));
}

TEST_CASE("The walk goes into the fields of a member struct, which is an object in the file", "[value types]")
{
    const TempFolder temp;
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    Wrapper wrapper;
    wrapper.Settings.Count = 3;
    wrapper.Loose = 2.0f;

    const nlohmann::ordered_json written = documents::Write(&wrapper, assets.Database());
    CHECK(written.at("settings").at("count") == 3);
    CHECK(written.at("loose") == 2.0);

    Wrapper read;
    REQUIRE(documents::Read(written, &read, assets.Database(), "test"));
    CHECK(read.Settings.Count == 3);
    CHECK(read.Loose == 2.0f);

    nlohmann::ordered_json file = { { "settings", { { "image", "x.bmp" } } } };
    int visited = 0;
    WalkValueReferences(TypeOf<Wrapper>(), file, [&](nlohmann::ordered_json&, const TypeInfo&, std::string_view) { ++visited; return false; });
    CHECK(visited == 1);
}

TEST_CASE_METHOD(Fixture, "Retargeting entities reaches a plain id, a list, a map and a member struct, and leaves unset ids", "[value types]")
{
    const EntityID first = EntityID::Generate();
    const EntityID second = EntityID::Generate();
    const EntityID other = EntityID::Generate();

    LinksWrapper wrapper;
    wrapper.Inner.Target = first;
    wrapper.Inner.Targets = { first, EntityID{}, other };
    wrapper.Inner.Named = { { "a", first }, { "b", other } };

    const EntityRetarget swap = [&](EntityID id) { return id == first ? second : id; };

    RetargetEntities(&wrapper, swap);
    CHECK(wrapper.Inner.Target == second);
    CHECK(wrapper.Inner.Targets == std::vector<EntityID>{ second, EntityID{}, other });
    CHECK(wrapper.Inner.Named.at("a") == second);
    CHECK(wrapper.Inner.Named.at("b") == other);

    SECTION("An unset id is never given to the function")
    {
        int asked = 0;
        const EntityRetarget count = [&](EntityID id) { ++asked; return id; };

        RetargetEntities(&wrapper, count);
        CHECK(asked == 5);
    }

    SECTION("An unset id given back clears the reference")
    {
        RetargetEntities(&wrapper, [](EntityID) { return EntityID{}; });

        CHECK_FALSE(wrapper.Inner.Target);
        CHECK(wrapper.Inner.Targets == std::vector<EntityID>(3));
    }
}

TEST_CASE_METHOD(Fixture, "Only a field of entity ids retargets", "[value types]")
{
    Sample sample;
    sample.Owner = EntityID::Generate();
    const EntityID after = EntityID::Generate();

    for (const FieldInfo& field : Fields)
        CHECK((field.Type->Kind == ValueKind::Entity) == (field.Key == "owner"));

    RetargetEntities(&sample, [&](EntityID) { return after; });
    CHECK(sample.Owner == after);
}

TEST_CASE_METHOD(Fixture, "Retargeting entities reaches the values of a component registered at runtime", "[value types]")
{
    const TypeInfo* follower = crimson::tests::RegisterScriptComponent(Runtime.Types(), "follower", "Follower", {
        { "speed", "Speed", 1.0f },
        { "target", "Target", EntityID{} } });
    REQUIRE(follower);

    SceneEntities entities;
    const Entity entity = entities.Create("Entity", EntityID::Generate(), entities.GetRoot());
    entity.Emplace(*follower);

    const EntityID before = EntityID::Generate();
    const EntityID after = EntityID::Generate();

    crimson::tests::SetScriptValue(entity, *follower, "target", before);

    entity.Patch(*follower, [&](MutAnyPtr component)
    {
        RetargetEntities(component, [&](EntityID) { return after; });
    });

    CHECK(crimson::tests::ScriptValue<EntityID>(entity, *follower, "target") == after);
}

TEST_CASE_METHOD(Fixture, "A field gives its value in the target, and each single value in it is visited", "[value types]")
{
    const TextureID image = Assets.Database().Find<Texture>("image.bmp");

    Sample sample;
    sample.Textures = { { "ColorMap", image }, { "NormalMap", {} } };

    Find(Fields, "count").In(MutAnyPtr(&sample)).As<int32_t>() = 9;
    CHECK(sample.Count == 9);
    CHECK(&Find(Fields, "title").In(ConstAnyPtr(&sample)).As<std::string>() == &sample.Title);

    std::vector<TextureID> singles;
    ForEachSingle(Find(Fields, "textures").In(ConstAnyPtr(&sample)), [&](ConstAnyPtr single) { singles.push_back(single.As<TextureID>()); });
    CHECK(singles == std::vector<TextureID>{ image, {} });
}

TEST_CASE_METHOD(Fixture, "An asset is dropped on a value that holds one, or on a list's first", "[value types]")
{
    const auto dropped = [&](std::string_view key) { return DroppedAssetOf(*Find(Fields, key).Type); };

    CHECK(dropped("image") == &TypeOf<Texture>());
    CHECK(dropped("materials") == &TypeOf<Material>());
    CHECK_FALSE(dropped("amount"));

    // A map of assets has references, but no first one to set
    CHECK_FALSE(dropped("textures"));
}

TEST_CASE_METHOD(Fixture, "A list of vectors is written as its elements are", "[value types]")
{
    const std::vector<glm::vec4> values{ glm::vec4(1.0f), glm::vec4(0.5f, 2.0f, 0.0f, 0.0f) };

    const std::optional<nlohmann::ordered_json> written = WriteValue(&values, Assets.Database());
    REQUIRE(written);
    CHECK(*written == nlohmann::ordered_json::array({ { 1.0, 1.0, 1.0, 1.0 }, { 0.5, 2.0, 0.0, 0.0 } }));

    std::vector<glm::vec4> read;
    CHECK(ReadValue(*written, &read, { Assets.Database(), "test", "values" }));
    CHECK(read == values);
}

TEST_CASE_METHOD(Fixture, "An unset entity in a list or a map keeps its place as null", "[value types]")
{
    const EntityID owner = EntityID::Generate();
    const std::vector<EntityID> list = { {}, owner, {} };

    const std::optional<nlohmann::ordered_json> written = WriteValue(&list, Assets.Database());
    REQUIRE(written);
    CHECK(*written == nlohmann::ordered_json::array({ nullptr, owner.ToString(), nullptr }));

    std::vector<EntityID> read;
    REQUIRE(ReadValue(*written, &read, { Assets.Database(), "test", "list" }));
    CHECK(read == list);

    const std::map<std::string, EntityID> named = { { "gone", {} }, { "here", owner } };
    const std::optional<nlohmann::ordered_json> writtenMap = WriteValue(&named, Assets.Database());
    REQUIRE(writtenMap);
    CHECK(*writtenMap == nlohmann::ordered_json{ { "gone", nullptr }, { "here", owner.ToString() } });

    std::map<std::string, EntityID> readMap;
    REQUIRE(ReadValue(*writtenMap, &readMap, { Assets.Database(), "test", "map" }));
    CHECK(readMap == named);
}

TEST_CASE_METHOD(Fixture, "A reference to a component is an entity's id, wherever it is", "[value types]")
{
    using HealthID = ComponentID<crimson::tests::HealthComponent>;
    const EntityID first = EntityID::Generate();
    const EntityID second = EntityID::Generate();

    Shown shown{ .One = HealthID(first), .List = { HealthID(), HealthID(first) }, .Named = { { "a", HealthID(first) } } };

    // The file doesn't say which component it is, as the field does
    const std::optional<nlohmann::ordered_json> written = WriteValue(&shown, Assets.Database());
    REQUIRE(written);
    CHECK(*written == nlohmann::ordered_json{ { "one", first.ToString() }, { "list", { nullptr, first.ToString() } }, { "named", { { "a", first.ToString() } } } });

    Shown read;
    CHECK_FALSE(WriteValue(&read, Assets.Database())->contains("one"));
    CHECK_FALSE(Equal(&read, &shown));
    REQUIRE(ReadValue(*written, &read, { Assets.Database(), "test", "shown" }));
    CHECK(Equal(&read, &shown));

    int asked = 0;
    RetargetEntities(&read, [&](EntityID id) { ++asked; return id == first ? second : id; });
    CHECK(asked == 3);
    CHECK(read.One == second);
    CHECK(read.List == std::vector{ HealthID(), HealthID(second) });
    CHECK(read.Named.at("a") == second);
    CHECK_FALSE(Equal(&read, &shown));
}

TEST_CASE("A field says which component its entity has to have, also when two components name each other", "[value types]")
{
    using crimson::tests::HealthBarComponent;
    using crimson::tests::HealthComponent;

    const auto refers = [](const TypeInfo& type, std::string_view key) { return type.FindField(key)->Type->EntityId.Refers; };
    CHECK(refers(TypeOf<HealthBarComponent>(), "shows") == &TypeOf<HealthComponent>());
    CHECK(refers(TypeOf<HealthComponent>(), "shownBy") == &TypeOf<HealthBarComponent>());

    // Any entity
    CHECK_FALSE(refers(TypeOf<Sample>(), "owner"));
}

TEST_CASE_METHOD(Fixture, "A value is set to an asset of its type, and to no other", "[value types]")
{
    const AssetDatabase& database = Assets.Database();
    const MaterialID material = database.Find<Material>("engine/materials/M_Default.mat");
    const AssetID image = database.FindId("image.bmp");
    MaterialID value;

    CHECK(SetAsset(&value, material, database));
    CHECK(value == material);

    CHECK_FALSE(SetAsset(&value, image, database));
    CHECK_FALSE(SetAsset(&value, AssetID::Generate(), database));
    CHECK(value == material);

    // A missing one is of the type it was read as
    const AssetID gone = AssetID::Generate();
    const AssetID goneImage = AssetID::Generate();
    database.RememberMissing(gone, { .Path = "gone.mat", .Type = &TypeOf<Material>() });
    database.RememberMissing(goneImage, { .Path = "gone.bmp", .Type = &TypeOf<Texture>() });

    CHECK_FALSE(SetAsset(&value, goneImage, database));
    CHECK(value == material);
    CHECK(SetAsset(&value, gone, database));
    CHECK(AssetID(value) == gone);

    CHECK(SetAsset(&value, {}, database));
    CHECK_FALSE(value);
}

TEST_CASE("What sets a value is told the asset's type, which has to be the one it holds", "[value types]")
{
    const AssetIdAccess& access = TypeOf<MaterialID>().AssetId;
    const AssetID asset = AssetID::Generate();
    MaterialID value;

    CHECK(access.Set(&value, asset, TypeOf<Material>()));
    CHECK_FALSE(access.Set(&value, AssetID::Generate(), TypeOf<Texture>()));
    CHECK(access.Get(&value) == asset);

    // An empty id is no exception
    CHECK_FALSE(access.Set(&value, {}, TypeOf<Texture>()));
    CHECK(access.Get(&value) == asset);

    CHECK(access.Set(&value, {}, TypeOf<Material>()));
    CHECK_FALSE(value);
}

TEST_CASE_METHOD(Fixture, "A row of an import's outputs is set to an asset of its type, and a refused one leaves the rows alone", "[value types]")
{
    const MaterialID material = Assets.Database().Find<Material>("engine/materials/M_Default.mat");
    const AssetID image = Assets.Database().FindId("image.bmp");
    std::map<std::string, MaterialID> rows = { { "stone", material } };

    CHECK_FALSE(SetSubAssetRow(&rows, "wood", image, Assets.Database()));
    CHECK_FALSE(SetSubAssetRow(&rows, "stone", image, Assets.Database()));
    CHECK(rows == std::map<std::string, MaterialID>{ { "stone", material } });

    CHECK(SetSubAssetRow(&rows, "wood", {}, Assets.Database()));
    CHECK(SetSubAssetRow(&rows, "glass", material, Assets.Database()));
    CHECK(rows == std::map<std::string, MaterialID>{ { "glass", material }, { "stone", material }, { "wood", {} } });
}

TEST_CASE_METHOD(Fixture, "A map without an order is written by its keys' order, the same as one with", "[value types]")
{
    const std::unordered_map<std::string, float> prices = { { "pear", 1.0f }, { "apple", 2.0f }, { "fig", 3.0f } };

    const std::optional<nlohmann::ordered_json> written = WriteValue(&prices, Assets.Database());
    REQUIRE(written);
    CHECK(written->dump() == R"({"apple":2.0,"fig":3.0,"pear":1.0})");

    std::unordered_map<std::string, float> read;
    REQUIRE(ReadValue(*written, &read, { Assets.Database(), "test", "prices" }));
    CHECK(read == prices);
}

TEST_CASE_METHOD(Fixture, "A field only works on the type that owns it, and logs for another", "[value types]")
{
    const FieldInfo& count = Find(Fields, "count");
    CHECK(count.Owner == &TypeOf<Sample>());

    const LogCounter errors(LogLevel::Error, "is needed");

    Stranger stranger;
    CHECK_FALSE(count.In(ConstAnyPtr(&stranger)));
    CHECK_FALSE(count.In(MutAnyPtr(&stranger)));
    CHECK(errors.Count() == 2);

    // A pointer of no type is no sample either
    CHECK_FALSE(count.In(ConstAnyPtr()));
    CHECK(errors.Count() == 3);
}

TEST_CASE("A field that is a struct has the struct's own fields, and is compared by them", "[value types]")
{
    const TypeInfo& type = TypeOf<Wrapper>();
    REQUIRE(type.Fields.size() == 2);

    const FieldInfo& settings = type.Fields[0];
    CHECK(settings.Owner == &type);
    CHECK(settings.Type == &TypeOf<Icon>());

    Wrapper wrapper;
    wrapper.Settings.Count = 5;
    CHECK(settings.Type->FindField("count")->In(settings.In(MutAnyPtr(&wrapper))).TryAs<int32_t>() == &wrapper.Settings.Count);

    const Wrapper other;
    CHECK_FALSE(Equal(settings.In(ConstAnyPtr(&wrapper)), settings.In(ConstAnyPtr(&other))));
    CHECK(Equal(type.Fields[1].In(ConstAnyPtr(&wrapper)), type.Fields[1].In(ConstAnyPtr(&other))));
}

TEST_CASE("A field's label is made from its key, unless it is given one", "[value types]")
{
    CHECK(TypeOf<LightComponent>().FindField("innerCone")->Hints.Label == "Inner Cone");
    CHECK(TypeOf<LightComponent>().FindField("range")->Hints.Label == "Range");
    CHECK(TypeOf<CameraComponent>().FindField("fov")->Hints.Label == "Field of View");
}

TEST_CASE_METHOD(Fixture, "A map of assets is written as references, with null for none, and visits them", "[value types]")
{
    const MaterialID material = Assets.Database().Find<Material>("engine/materials/M_Default.mat");
    const std::map<std::string, MaterialID> rows = { { "stone", material }, { "wood", {} } };

    const std::optional<nlohmann::ordered_json> written = WriteValue(&rows, Assets.Database());
    REQUIRE(written);
    CHECK(written->at("stone") == asset_references::Write(Assets.Database(), material));
    REQUIRE(written->contains("wood"));
    CHECK(written->at("wood").is_null());

    std::map<std::string, MaterialID> read = { { "glass", material } };
    REQUIRE(ReadValue(*written, &read, { Assets.Database(), "test", "rows" }));
    CHECK(read == rows);

    std::vector<std::string> places;
    nlohmann::ordered_json walked = *written;
    WalkValueReferences(TypeOf<std::map<std::string, MaterialID>>(), walked, [&](nlohmann::ordered_json&, const TypeInfo& type, std::string_view place)
    {
        CHECK(&type == &TypeOf<Material>());
        places.emplace_back(place);
        return false;
    });
    CHECK(places == std::vector<std::string>{ "stone", "wood" });

    // An empty one refers to nothing
    std::vector<AssetID> visited;
    ForEachReference(&rows, Assets.Types(), [&](AssetID id) { visited.push_back(id); });
    CHECK(visited == std::vector{ AssetID(material) });

    SECTION("What can't be used is dropped, and not left as an empty one")
    {
        const LogCounter warnings(LogLevel::Warn, "test stone': no asset for");

        const nlohmann::ordered_json wrong = { { "stone", asset_references::Write(Assets.Database(), Assets.Database().Find<Texture>("image.bmp")) } };
        REQUIRE(ReadValue(wrong, &read, { Assets.Database(), "test", "rows" }));
        CHECK(read.empty());
        CHECK(warnings.Count() == 1);
    }
}
