#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <nlohmann/json.hpp>

#include <crimson/assets/asset_fields.hpp>
#include <crimson/assets/asset_manager.hpp>
#include <crimson/assets/material.hpp>
#include <crimson/assets/mesh.hpp>
#include <crimson/assets/texture.hpp>
#include <crimson/assets/value_json.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/renderer/light.hpp>
#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/entity_fields.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/types/type_builder.hpp>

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
        std::string Title;
        Color Tint{ glm::vec3(0.0f) };
        LightType Kind = LightType::Point;
        TextureID Image;
        std::vector<MaterialID> Materials;
        std::map<std::string, TextureID> Textures;
        std::map<std::string, glm::vec4> Values;
        EntityID Owner;
    };

    struct Links
    {
        EntityID Target;
        std::vector<EntityID> Targets;
        std::map<std::string, EntityID> Named;
    };

    struct LinksWrapper
    {
        Links Inner;
    };

    struct Wrapper
    {
        Sample Inner;
        float Loose = 0.0f;
    };

    // Nothing that a field can be of is described by it, so it can be told from the types that are
    struct Stranger {};
}

namespace crimson
{
    template <>
    struct TypeDescription<Sample>
    {
        static constexpr std::string_view kId = "test.sample";
        static constexpr std::string_view kName = "Sample";

        static void Describe(TypeBuilder<Sample>& type)
        {
            type.Field("flag", "Flag", &Sample::Flag)
                .Field("count", "Count", &Sample::Count, { .Range = std::pair(0.0f, 9.0f), .Speed = 1.0f })
                .Field("amount", "Amount", &Sample::Amount)
                .Field("offset", "Offset", &Sample::Offset, { .Uniform = true })
                .Field("title", "Title", &Sample::Title)
                .Field("tint", "Tint", &Sample::Tint)
                .Field("kind", "Kind", &Sample::Kind)
                .Field("image", "Image", &Sample::Image)
                .Field("materials", "Materials", &Sample::Materials)
                .Field("textures", "Textures", &Sample::Textures)
                .Field("values", "Values", &Sample::Values)
                .Field("owner", "Owner", &Sample::Owner);
        }
    };

    template <>
    struct TypeDescription<Links>
    {
        static constexpr std::string_view kId = "test.links";
        static constexpr std::string_view kName = "Links";
    };

    template <>
    struct TypeDescription<LinksWrapper>
    {
        static constexpr std::string_view kId = "test.links_wrapper";
        static constexpr std::string_view kName = "Links wrapper";

        static void Describe(TypeBuilder<LinksWrapper>& type)
        {
            type.Field("target", "Target", [](const LinksWrapper& wrapper) -> const auto& { return wrapper.Inner.Target; })
                .Field("targets", "Targets", [](const LinksWrapper& wrapper) -> const auto& { return wrapper.Inner.Targets; })
                .Field("named", "Named", [](const LinksWrapper& wrapper) -> const auto& { return wrapper.Inner.Named; });
        }
    };

    template <>
    struct TypeDescription<Wrapper>
    {
        static constexpr std::string_view kId = "test.wrapper";
        static constexpr std::string_view kName = "Wrapper";

        static void Describe(TypeBuilder<Wrapper>& type)
        {
            type.Field("settings.image", "Image", [](const Wrapper& wrapper) -> const auto& { return wrapper.Inner.Image; })
                .Field("settings.count", "Count", [](const Wrapper& wrapper) -> const auto& { return wrapper.Inner.Count; })
                .Field("loose", "Loose", &Wrapper::Loose);
        }
    };

    template <>
    struct TypeDescription<Stranger>
    {
        static constexpr std::string_view kId = "test.stranger";
        static constexpr std::string_view kName = "Stranger";
    };
}

namespace
{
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
        ProjectRuntime Runtime{ GetEngineResources(), Temp.Path() };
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

// A field is reached by a reference to a value of a type that says its kind
static_assert(FieldAccess<int32_t Sample::*, Sample>);
static_assert(!FieldAccess<decltype([](const Sample& sample) { return sample.Count; }), Sample>);
static_assert(!FieldAccess<Links LinksWrapper::*, LinksWrapper>);
static_assert(!FieldValue<LightComponent> && !FieldValue<Material>);

// And a list or a map of such values
static_assert(FieldValue<std::vector<int32_t>> && FieldValue<std::map<std::string, bool>>);
static_assert(!FieldValue<std::vector<Links>> && !FieldValue<std::map<std::string, Links>>);
static_assert(!FieldValue<std::vector<bool>>);

TEST_CASE_METHOD(Fixture, "Every kind of value reads back as it was written", "[value types]")
{
    const TextureID image = Assets.Database().Find<Texture>("image.bmp");
    REQUIRE(image);

    Sample sample;
    sample.Flag = true;
    sample.Count = -7;
    sample.Amount = 0.1f;
    sample.Offset = glm::vec3(1.5f, -2.0f, 0.3f);
    sample.Title = "hello";
    sample.Tint = Color{ glm::vec3(0.5f, 0.25f, 0.125f) };
    sample.Kind = LightType::Spot;
    sample.Image = image;
    sample.Materials = { Assets.Database().Find<Material>("engine/materials/M_Default.mat"), MaterialID{} };
    sample.Textures = { { "ColorMap", image } };
    sample.Values = { { "Color", glm::vec4(0.1f, 1.0f, 0.0f, 1.0f) } };
    sample.Owner = EntityID::Generate();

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
    CHECK(read.Title == "hello");
    CHECK(read.Tint == sample.Tint);
    CHECK(read.Kind == LightType::Spot);
    CHECK(read.Image == image);
    CHECK(read.Materials == sample.Materials);
    CHECK(read.Textures == sample.Textures);
    CHECK(read.Values == sample.Values);
    CHECK(read.Owner == sample.Owner);

    CHECK(Write(read) == written);
}

TEST_CASE_METHOD(Fixture, "A key that isn't there keeps what the member was made as", "[value types]")
{
    Sample read;
    read.Count = 4;

    REQUIRE(Read(nlohmann::ordered_json::object(), read));
    CHECK(read.Count == 4);
}

TEST_CASE_METHOD(Fixture, "What is left out of a file is the empty map and the unset entity", "[value types]")
{
    const nlohmann::ordered_json written = Write(Sample{});

    CHECK_FALSE(written.contains("owner"));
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

TEST_CASE("The walk goes into the fields of a member struct, and its keys can be nested", "[value types]")
{
    const TempFolder temp;
    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    Wrapper wrapper;
    wrapper.Inner.Count = 3;
    wrapper.Loose = 2.0f;

    const nlohmann::ordered_json written = documents::Write(&wrapper, assets.Database());
    CHECK(written.at("settings").at("count") == 3);
    CHECK(written.at("loose") == 2.0);

    Wrapper read;
    REQUIRE(documents::Read(written, &read, assets.Database(), "test"));
    CHECK(read.Inner.Count == 3);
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
    const Entity entity = entities.Create("Entity", EntityID::Generate(), Entity{});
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

TEST_CASE("Fields reached by a function are the type's that declares them, and reach through it", "[value types]")
{
    const TypeInfo& type = TypeOf<Wrapper>();
    REQUIRE(type.Fields.size() == 3);

    // Every one is a field of the wrapper, whichever struct its member is in
    for (const FieldInfo& field : type.Fields)
        CHECK(field.Owner == &type);

    Wrapper wrapper;
    wrapper.Inner.Count = 5;
    CHECK(type.Fields[1].In(MutAnyPtr(&wrapper)).TryAs<int32_t>() == &wrapper.Inner.Count);

    Wrapper other;
    CHECK_FALSE(Equal(type.Fields[1].In(ConstAnyPtr(&wrapper)), type.Fields[1].In(ConstAnyPtr(&other))));
    CHECK(Equal(type.Fields[0].In(ConstAnyPtr(&wrapper)), type.Fields[0].In(ConstAnyPtr(&other))));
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
