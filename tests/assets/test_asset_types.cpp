#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/component_types.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/assets/asset_builder.hpp>
#include <crimson/assets/asset_manager.hpp>
#include <crimson/assets/meta_file.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/reflection/type_builder.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/bootstrap/engine.hpp>
#include <crimson/physics/physics_material.hpp>

#include "support/asset_loading.hpp"
#include "support/log_counter.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::tests::LogCounter;
using crimson::tests::TempFolder;

namespace fs = std::filesystem;

namespace
{
    // A kind of asset that is its own file, of the test's own
    struct Note
    {
        std::string Text;

        bool operator==(const Note&) const = default;
    };

    void Describe(AssetBuilder<Note>& note) { note.Named("test.note", "Note").File(".note").Export("text", &Note::Text); }

    // One that is imported from a file, with its importer's settings
    struct Memo
    {
        std::string Text;

        bool operator==(const Memo&) const = default;
    };

    void Describe(AssetBuilder<Memo>& memo) { memo.Named("test.memo", "Memo"); }

    struct MemoImporter
    {
        bool Upper = false;

        bool Import(ImportSource& source, ImportOutputs& outputs) const
        {
            std::optional<std::string> text = source.Read();
            if (!text)
                return false;

            if (Upper)
                std::ranges::transform(*text, text->begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });

            outputs.Main(Memo{ *text });
            return true;
        }

        bool operator==(const MemoImporter&) const = default;
    };

    void Describe(ImporterBuilder<MemoImporter>& memoImporter)
    {
        memoImporter.Named("test.memoImporter", "Memo Importer").Files({ ".txtnote" }).Produces<Memo>().Export("upper", &MemoImporter::Upper);
    }

    // Claims the same files as the one above
    struct CopyImporter
    {
        bool Import(ImportSource&, ImportOutputs& outputs) const
        {
            outputs.Main(Memo{});
            return true;
        }

        bool operator==(const CopyImporter&) const = default;
    };

    void Describe(ImporterBuilder<CopyImporter>& copyImporter)
    {
        copyImporter.Named("test.copyImporter", "Copy Importer").Files({ ".txtnote" }).Produces<Memo>();
    }

    // Makes something it didn't say it makes
    struct ChattyImporter
    {
        bool Import(ImportSource&, ImportOutputs& outputs) const
        {
            outputs.Main(Memo{ "main" });
            outputs.Sub("extra", Note{ "extra" });
            return true;
        }

        bool operator==(const ChattyImporter&) const = default;
    };

    void Describe(ImporterBuilder<ChattyImporter>& chattyImporter)
    {
        chattyImporter.Named("test.chattyImporter", "Chatty Importer").Files({ ".chat" }).Produces<Memo>();
    }

    // Replaces some of the notes it makes with others, by name, which its settings say
    struct SplitImporter
    {
        std::map<std::string, TypedAssetID<Note>> Extras;
        bool Mode = false;

        bool Import(ImportSource& source, ImportOutputs& outputs) const
        {
            std::optional<std::string> text = source.Read();
            if (!text)
                return false;

            outputs.Main(Memo{ *text });
            outputs.Sub("extra", Note{ *text });
            return true;
        }

        bool operator==(const SplitImporter&) const = default;
    };

    void Describe(ImporterBuilder<SplitImporter>& splitImporter)
    {
        splitImporter.Named("test.splitImporter", "Split Importer").Files({ ".split" })
            .Produces<Memo>()
            .SubAssets("extras", &SplitImporter::Extras)
            .Export("mode", &SplitImporter::Mode);
    }

}

namespace
{
    void RegisterNote(TypeRegistry& types)
    {
        RegisterEngineTypes(types);
        types.Register<Note>();
    }

    void RegisterMemo(TypeRegistry& types)
    {
        RegisterEngineTypes(types);
        types.Register<Memo>();
        types.Register<MemoImporter>();
    }

    std::string ReadFile(const fs::path& file)
    {
        std::ifstream stream(file, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    }
}

TEST_CASE("A data asset of the project's own types is imported, edited, saved and read again", "[asset types]")
{
    const TempFolder temp;
    const fs::path file = temp.Write("a.note", R"({ "text": "hello" })");

    ProjectRuntime runtime(GetEngineResources(), RegisterNote, temp.Path());
    AssetManager& assets = runtime.Assets();

    const TypedAssetID<Note> id = assets.Load<Note>("a.note");
    REQUIRE(id);
    CHECK(assets.Get(id).Text == "hello");

    assets.Patch(id, [&](Note& asset) { asset.Text = "changed"; });
    REQUIRE(assets.Save(id));
    CHECK(ReadFile(file).find("changed") != std::string::npos);

    ProjectRuntime reopened(GetEngineResources(), RegisterNote, temp.Path());
    CHECK(reopened.Assets().SavedAsset(reopened.Assets().Database().Find<Note>("a.note")).Text == "changed");

    // Written whole from the text of a value, and read back
    CHECK(assets.ParseAsset<Note>(assets.WriteAsset(Note{ "x" }), "test") == Note{ "x" });
}

TEST_CASE("An importer of the project's own reads its files with settings kept in the meta", "[asset types]")
{
    const TempFolder temp;
    temp.Write("a.txtnote", "hello");

    ProjectRuntime runtime(GetEngineResources(), RegisterMemo, temp.Path());
    AssetManager& assets = runtime.Assets();

    const AssetID source = assets.Database().FindId("a.txtnote");
    REQUIRE(source);

    const TypedAssetID<Memo> id = assets.Load<Memo>("a.txtnote");
    REQUIRE(id);
    CHECK(assets.Get(id).Text == "hello");
    REQUIRE(assets.FindSettings<MemoImporter>(source));
    CHECK_FALSE(assets.FindSettings<MemoImporter>(source)->Upper);

    SECTION("What is patched is the settings, which are applied by importing again")
    {
        const ConstAnyPtr settings = assets.FindSettings(source);
        REQUIRE(settings);
        CHECK(settings.Type() == &TypeOf<MemoImporter>());

        // The asset itself isn't patched, as it is made from its source
        CHECK_FALSE(assets.CanPatch(source));
        CHECK(assets.CanPatchSettings(source));

        REQUIRE(assets.PatchSettings(source, [](MutAnyPtr applied) { applied.As<MemoImporter>().Upper = true; }));
        CHECK(assets.Get(id).Text == "HELLO");

        const std::optional<meta::MetaFile> meta = meta::Read(meta::PathFor(temp.Path() / "a.txtnote"), TypeOf<Memo>(), runtime.Types());
        REQUIRE(meta);
        CHECK(meta->Settings.at("upper") == true);
        CHECK(meta->Info.Importer == nullptr);
    }

    SECTION("Changing the settings by their type")
    {
        REQUIRE(assets.PatchSettings<MemoImporter>(source, [](MemoImporter& settings) { settings.Upper = true; }));
        CHECK(assets.Get(id).Text == "HELLO");
        CHECK((*assets.FindSettings<MemoImporter>(source)).Upper);
    }
}

TEST_CASE("Two importers can't read the same extension", "[asset types]")
{
    const TempFolder temp;
    temp.Write("a.txtnote", "hello");

    const LogCounter errors(LogLevel::Error, "files have a format already");

    ProjectRuntime runtime(GetEngineResources(), [](TypeRegistry& types)
    {
        RegisterMemo(types);
        types.Register<CopyImporter>();
    }, temp.Path());

    // The first one has it
    const TypedAssetID<Memo> id = runtime.Assets().Load<Memo>("a.txtnote");
    REQUIRE(id);
    CHECK(runtime.Assets().Get(id).Text == "hello");
    CHECK(errors.Count() == 1);
}

TEST_CASE("An output of a type its importer didn't declare is dropped", "[asset types]")
{
    const TempFolder temp;
    temp.Write("a.chat", "");

    const LogCounter errors(LogLevel::Error, "doesn't declare");

    ProjectRuntime runtime(GetEngineResources(), [](TypeRegistry& types)
    {
        RegisterNote(types);
        types.Register<Memo>();
        types.Register<ChattyImporter>();
    }, temp.Path());

    AssetManager& assets = runtime.Assets();
    const TypedAssetID<Memo> id = assets.Load<Memo>("a.chat");
    REQUIRE(id);

    CHECK(assets.Get(id).Text == "main");
    CHECK(errors.Count() > 0);
    CHECK(assets.Database().SubAssetsOf(id).empty());
}

TEST_CASE("Only what says what a new file starts as can be made new", "[asset types]")
{
    const TempFolder temp;
    ProjectRuntime runtime(GetEngineResources(), RegisterEngineTypes, temp.Path());
    AssetManager& assets = runtime.Assets();

    CHECK(assets.CreatableTypes() == std::vector{ &TypeOf<Shader>(), &TypeOf<Material>(), &TypeOf<SceneAsset>(), &TypeOf<PhysicsMaterial>() });

    const AssetID material = assets.CreateNew(TypeOf<Material>(), "new.mat");
    const AssetID scene = assets.CreateNew(TypeOf<SceneAsset>(), "new.scene");
    const AssetID shader = assets.CreateNew(TypeOf<Shader>(), "new.hlsl");

    REQUIRE(material);
    REQUIRE(scene);
    REQUIRE(shader);
    CHECK(assets.TryAs<Material>(material));
    CHECK(assets.TryAs<SceneAsset>(scene));
    CHECK(assets.TryAs<Shader>(shader));
    CHECK(fs::exists(temp.Path() / "new.hlsl"));

    {
        const LogCounter errors(LogLevel::Error, "can't be made new");
        CHECK_FALSE(assets.CreateNew(TypeOf<Texture>(), "new.png"));
        CHECK(errors.Count() == 1);
    }
}

TEST_CASE("A physics material survives being saved and loaded", "[asset types]")
{
    const TempFolder temp;
    ProjectRuntime runtime(GetEngineResources(), RegisterEngineTypes, temp.Path());
    AssetManager& assets = runtime.Assets();

    const AssetID created = assets.CreateNew(TypeOf<PhysicsMaterial>(), "new.physmat");
    REQUIRE(created);
    CHECK(assets.Get(assets.As<PhysicsMaterial>(created)) == PhysicsMaterial{});

    const PhysicsMaterial ice{ .Friction = 0.05f, .Bounciness = 0.25f };
    const std::string text = assets.WriteAsset<PhysicsMaterial>(ice);
    CHECK(text.contains("\"friction\": 0.05"));
    CHECK(text.contains("\"bounciness\": 0.25"));
    CHECK(assets.ParseAsset<PhysicsMaterial>(text, "test") == ice);
}

TEST_CASE("Each type has a store of its own, and an id of another type finds nothing in it", "[asset types]")
{
    const TempFolder temp;
    temp.Write("a.note", R"({ "text": "hello" })");
    temp.Write("a.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl" })");

    ProjectRuntime runtime(GetEngineResources(), RegisterNote, temp.Path());
    AssetManager& assets = runtime.Assets();

    const AssetID note = assets.Database().FindId("a.note");
    const AssetID material = assets.Database().FindId("a.mat");
    REQUIRE(assets.Load(note));
    REQUIRE(assets.Load(material));

    CHECK(assets.Find(assets.As<Note>(note)));
    CHECK(assets.Find(assets.As<Material>(material)));
    CHECK_FALSE(assets.TryAs<Material>(note));
    CHECK_FALSE(assets.TryAs<Note>(material));

    CHECK(assets.Find(note).Type() == &TypeOf<Note>());
    CHECK(assets.Find(material).Type() == &TypeOf<Material>());
}

TEST_CASE("A texture's settings are the importer's, and the texture carries what it was imported as", "[asset types]")
{
    const TempFolder temp;
    constexpr std::array<unsigned char, 58> kBytes = {
        'B', 'M', 58, 0, 0, 0, 0, 0, 0, 0, 54, 0, 0, 0,
        40, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 24, 0, 0, 0, 0, 0, 4, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        255, 0, 0, 0
    };
    temp.Write("a.bmp", std::string(reinterpret_cast<const char*>(kBytes.data()), kBytes.size()));

    ProjectRuntime runtime(GetEngineResources(), RegisterEngineTypes, temp.Path());
    AssetManager& assets = runtime.Assets();

    const AssetID id = assets.Database().FindId("a.bmp");
    REQUIRE(assets.Load(id));

    REQUIRE(assets.FindSettings<TextureImporter>(id));
    CHECK(*assets.FindSettings<TextureImporter>(id) == TextureImporter{});
    CHECK(assets.Get(assets.As<Texture>(id)).Srgb);

    REQUIRE(assets.PatchSettings<TextureImporter>(id, [](TextureImporter& settings) { settings.Srgb = false; settings.GenerateMips = false; }));
    CHECK_FALSE(assets.Get(assets.As<Texture>(id)).Srgb);
    CHECK_FALSE(assets.Get(assets.As<Texture>(id)).Mips);
}

TEST_CASE("An importer registered after the manager exists imports the files that were waiting for it", "[asset types]")
{
    const TempFolder temp;
    temp.Write("a.txtnote", "hello");
    temp.Write("b.other", "not for it");

    ProjectRuntime runtime(GetEngineResources(), RegisterEngineTypes, temp.Path());
    AssetManager& assets = runtime.Assets();

    // Known as files, and not assets
    CHECK_FALSE(assets.Database().FindId("a.txtnote"));
    CHECK_FALSE(fs::exists(temp.Path() / "a.txtnote.meta"));

    RegisterMemo(runtime.Types());

    const std::vector<AssetID> added = assets.SyncTypes();
    REQUIRE(added.size() == 1);
    CHECK(assets.Database().GetInfo(added.front())->Path == "a.txtnote");

    // Only the files of its extensions
    CHECK_FALSE(assets.Database().FindId("b.other"));

    const TypedAssetID<Memo> id = assets.Load<Memo>("a.txtnote");
    REQUIRE(id);
    CHECK(assets.Get(id).Text == "hello");

    // Looking again changes nothing
    CHECK(assets.SyncTypes().empty());
}

TEST_CASE("A type of asset registered after the manager exists gets its store when it is used", "[asset types]")
{
    const TempFolder temp;
    temp.Write("a.note", R"({ "text": "hello" })");

    ProjectRuntime runtime(GetEngineResources(), RegisterEngineTypes, temp.Path());
    AssetManager& assets = runtime.Assets();
    CHECK_FALSE(assets.Database().FindId("a.note"));

    runtime.Types().Register<Note>();

    // Loading by path takes the new types in first
    const TypedAssetID<Note> id = assets.Load<Note>("a.note");
    REQUIRE(id);
    CHECK(assets.Get(id).Text == "hello");

    // And it is made, saved and listed like any other
    const TypedAssetID<Note> created = assets.Create<Note>("b.note", Note{ "made" });
    REQUIRE(created);
    CHECK(assets.Get(created).Text == "made");
    CHECK(assets.Database().List(TypeOf<Note>()).size() == 2);
}

TEST_CASE("A type that is taken back drops what it made, and its files wait for it", "[asset types]")
{
    const TempFolder temp;
    temp.Write("a.txtnote", "hello");

    ProjectRuntime runtime(GetEngineResources(), RegisterMemo, temp.Path());
    AssetManager& assets = runtime.Assets();

    const AssetID id = assets.Database().FindId("a.txtnote");
    REQUIRE(id);
    REQUIRE(assets.Load(id));
    REQUIRE(assets.FindSettings<MemoImporter>(id));

    // Its store stays while the type is gone, so whoever follows its changes is told what went and what came back
    const TypedAssetID<Memo> asMemo = assets.As<Memo>(id);
    AssetChangeReader<Memo> changes = assets.ReadChanges<Memo>();
    CHECK(changes.Take().Added == std::vector{ asMemo });

    REQUIRE(runtime.Types().Retire(TypeOf<MemoImporter>()));
    REQUIRE(runtime.Types().Retire(TypeOf<Memo>()));

    assets.SyncTypes();

    CHECK(changes.Take().Removed == std::vector{ asMemo });
    CHECK_FALSE(assets.Database().GetInfo(id));
    CHECK_FALSE(assets.Find(id));
    CHECK(fs::exists(temp.Path() / "a.txtnote"));
    CHECK(fs::exists(temp.Path() / "a.txtnote.meta"));

    SECTION("Registered again, it is the same asset")
    {
        RegisterMemo(runtime.Types());
        assets.SyncTypes();

        CHECK(assets.Database().FindId("a.txtnote") == id);

        const TypedAssetID<Memo> memo = assets.Load<Memo>("a.txtnote");
        REQUIRE(memo);
        CHECK(assets.Get(memo).Text == "hello");
        CHECK(changes.Take().Added == std::vector{ memo });
    }
}

TEST_CASE("An importer's sub-asset kind knows its settings field", "[asset types]")
{
    TypeRegistry types;
    RegisterNote(types);
    types.Register<Memo>();
    types.Register<SplitImporter>();

    const ImporterInfo& importer = *ImporterOf(TypeOf<SplitImporter>());

    const SubAssetKind* kind = importer.SubAssetOf(TypeOf<Note>());
    REQUIRE(kind);
    CHECK(kind->Field == "extras");

    // Only the rows that replace sub-assets are left out, as they don't change what the import makes
    SplitImporter settings;
    settings.Mode = true;
    settings.Extras["extra"] = {};

    const TempFolder temp;
    const AssetDatabase database(types, temp.Path());
    CHECK(importer.CachedSettings(ConstAnyPtr(&settings), database) == nlohmann::json{ { "mode", true } });
}
