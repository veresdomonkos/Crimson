#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <crimson/asset_manager/asset_manager.hpp>
#include <crimson/asset_manager/meta_file.hpp>
#include <crimson/project/project_runtime.hpp>
#include <crimson/types/type_builder.hpp>

#include "support/asset_loading.hpp"
#include "support/engine_resources.hpp"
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

    // One that is imported from a file, with its importer's settings
    struct Memo
    {
        std::string Text;

        bool operator==(const Memo&) const = default;
    };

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

    // Replaces some of the notes it makes with others, by name, which its settings say
    struct SplitImporter
    {
        SubAssetRemap<Note> Extras;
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

    void RegisterNote(TypeRegistry& types)
    {
        types.Register<Note>("Note", "Note").Asset({ ".note" }).Field("text", "Text", &Note::Text);
    }

    void RegisterMemo(TypeRegistry& types)
    {
        types.Register<Memo>("Memo", "Memo").Asset();
        types.Register<MemoImporter>("MemoImporter", "Memo Importer").Importer({ ".txtnote" }).Produces<Memo>().Field("upper", "Upper", &MemoImporter::Upper);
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

    ProjectRuntime runtime(tests::GetEngineResources(), temp.Path(), {}, RegisterNote);
    AssetManager& assets = runtime.Assets();

    const TypedAssetID<Note> id = assets.Load<Note>("a.note");
    REQUIRE(id);
    CHECK(assets.Get(id).Text == "hello");

    assets.Edit(id).Text = "changed";
    CHECK(assets.IsUnsaved(id));
    REQUIRE(assets.Save(id));
    CHECK(ReadFile(file).find("changed") != std::string::npos);

    ProjectRuntime reopened(tests::GetEngineResources(), temp.Path(), {}, RegisterNote);
    CHECK(reopened.Assets().SavedAsset(reopened.Assets().Database().Find<Note>("a.note")).Text == "changed");

    // Written whole from the text of a value, and read back
    CHECK(assets.ParseAsset<Note>(assets.WriteAsset(Note{ "x" }), "test") == Note{ "x" });
}

TEST_CASE("An importer of the project's own reads its files with settings kept in the meta", "[asset types]")
{
    const TempFolder temp;
    temp.Write("a.txtnote", "hello");

    ProjectRuntime runtime(tests::GetEngineResources(), temp.Path(), {}, RegisterMemo);
    AssetManager& assets = runtime.Assets();

    const AssetID source = assets.Database().FindId("a.txtnote");
    REQUIRE(source);

    const TypedAssetID<Memo> id = assets.Load<Memo>("a.txtnote");
    REQUIRE(id);
    CHECK(assets.Get(id).Text == "hello");
    REQUIRE(assets.ImportSettings<MemoImporter>(source));
    CHECK_FALSE(assets.ImportSettings<MemoImporter>(source)->Upper);

    SECTION("What is edited is the settings, which importing again applies")
    {
        const MutableStoredRef stored = assets.EditStored(source);
        REQUIRE(stored);
        CHECK(stored.Type == runtime.Types().Find<MemoImporter>());
        static_cast<MemoImporter*>(stored.Object)->Upper = true;

        // Nothing changes before it is saved
        CHECK(assets.Get(id).Text == "hello");
        CHECK(assets.IsUnsaved(source));

        REQUIRE(assets.Save(source));
        CHECK(assets.Get(id).Text == "HELLO");
        CHECK_FALSE(assets.IsUnsaved(source));

        const std::optional<AssetInfo> meta = meta::Read(meta::PathFor(temp.Path() / "a.txtnote"), AssetType::Of<Memo>(), runtime.Types());
        REQUIRE(meta);
        CHECK(meta->Settings.at("upper") == true);
        CHECK(meta->Importer == AssetType{});
    }

    SECTION("Changing the settings by their type")
    {
        REQUIRE(assets.ChangeImportSettings<MemoImporter>(source, [](MemoImporter& settings) { settings.Upper = true; }));
        CHECK(assets.Get(id).Text == "HELLO");
        CHECK(assets.SavedImportSettings<MemoImporter>(source).Upper);
    }
}

TEST_CASE("Two importers can't read the same extension", "[asset types]")
{
    const TempFolder temp;
    temp.Write("a.txtnote", "hello");

    const LogCounter errors(LogLevel::Error, "files have a format already");

    ProjectRuntime runtime(tests::GetEngineResources(), temp.Path(), {}, [](TypeRegistry& types)
    {
        RegisterMemo(types);
        types.Register<CopyImporter>("CopyImporter", "Copy Importer").Importer({ ".txtnote" }).Produces<Memo>();
    });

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

    ProjectRuntime runtime(tests::GetEngineResources(), temp.Path(), {}, [](TypeRegistry& types)
    {
        RegisterNote(types);
        types.Register<Memo>("Memo", "Memo").Asset();
        types.Register<ChattyImporter>("ChattyImporter", "Chatty Importer").Importer({ ".chat" }).Produces<Memo>();
    });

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
    ProjectRuntime runtime(tests::GetEngineResources(), temp.Path());
    AssetManager& assets = runtime.Assets();

    CHECK(assets.CreatableTypes() == std::vector{ AssetType::Of<Shader>(), AssetType::Of<Material>(), AssetType::Of<Scene>() });

    const AssetID material = assets.CreateNew(AssetType::Of<Material>(), "new.mat");
    const AssetID scene = assets.CreateNew(AssetType::Of<Scene>(), "new.scene");
    const AssetID shader = assets.CreateNew(AssetType::Of<Shader>(), "new.hlsl");

    REQUIRE(material);
    REQUIRE(scene);
    REQUIRE(shader);
    CHECK(assets.As<Material>(material));
    CHECK(assets.As<Scene>(scene));
    CHECK(assets.As<Shader>(shader));
    CHECK(fs::exists(temp.Path() / "new.hlsl"));

    {
        const LogCounter errors(LogLevel::Error, "can't be made new");
        CHECK_FALSE(assets.CreateNew(AssetType::Of<Texture>(), "new.png"));
        CHECK(errors.Count() == 1);
    }
}

TEST_CASE("Each type has a store of its own, and an id of another type finds nothing in it", "[asset types]")
{
    const TempFolder temp;
    temp.Write("a.note", R"({ "text": "hello" })");
    temp.Write("a.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl" })");

    ProjectRuntime runtime(tests::GetEngineResources(), temp.Path(), {}, RegisterNote);
    AssetManager& assets = runtime.Assets();

    const AssetID note = assets.Database().FindId("a.note");
    const AssetID material = assets.Database().FindId("a.mat");
    REQUIRE(assets.Load(note));
    REQUIRE(assets.Load(material));

    CHECK(assets.Find(assets.As<Note>(note)));
    CHECK(assets.Find(assets.As<Material>(material)));
    CHECK_FALSE(assets.Find(assets.As<Material>(note)));
    CHECK_FALSE(assets.Find(assets.As<Note>(material)));

    CHECK(assets.StoredObject(note).Type == runtime.Types().Find<Note>());
    CHECK(assets.StoredObject(material).Type == runtime.Types().Find<Material>());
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

    ProjectRuntime runtime(tests::GetEngineResources(), temp.Path());
    AssetManager& assets = runtime.Assets();

    const AssetID id = assets.Database().FindId("a.bmp");
    REQUIRE(assets.Load(id));

    REQUIRE(assets.ImportSettings<TextureImporter>(id));
    CHECK(*assets.ImportSettings<TextureImporter>(id) == TextureImporter{});
    CHECK(assets.Get(assets.As<Texture>(id)).Srgb);

    REQUIRE(assets.ChangeImportSettings<TextureImporter>(id, [](TextureImporter& settings) { settings.Srgb = false; settings.GenerateMips = false; }));
    CHECK_FALSE(assets.Get(assets.As<Texture>(id)).Srgb);
    CHECK_FALSE(assets.Get(assets.As<Texture>(id)).Mips);
}

TEST_CASE("An importer registered after the manager exists imports the files that were waiting for it", "[asset types]")
{
    const TempFolder temp;
    temp.Write("a.txtnote", "hello");
    temp.Write("b.other", "not for it");

    ProjectRuntime runtime(tests::GetEngineResources(), temp.Path());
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

    ProjectRuntime runtime(tests::GetEngineResources(), temp.Path());
    AssetManager& assets = runtime.Assets();
    CHECK_FALSE(assets.Database().FindId("a.note"));

    RegisterNote(runtime.Types());

    // Loading by path takes the new types in first
    const TypedAssetID<Note> id = assets.Load<Note>("a.note");
    REQUIRE(id);
    CHECK(assets.Get(id).Text == "hello");

    // And it is made, saved and listed like any other
    const TypedAssetID<Note> created = assets.Create<Note>("b.note", Note{ "made" });
    REQUIRE(created);
    CHECK(assets.Get(created).Text == "made");
    CHECK(assets.Database().List(AssetType::Of<Note>()).size() == 2);
}

TEST_CASE("A type that is taken back drops what it made, and its files wait for it", "[asset types]")
{
    const TempFolder temp;
    temp.Write("a.txtnote", "hello");

    ProjectRuntime runtime(tests::GetEngineResources(), temp.Path(), {}, RegisterMemo);
    AssetManager& assets = runtime.Assets();

    const AssetID id = assets.Database().FindId("a.txtnote");
    REQUIRE(id);
    REQUIRE(assets.Load(id));
    REQUIRE(assets.ImportSettings<MemoImporter>(id));

    REQUIRE(runtime.Types().Unregister(AssetType::Of<MemoImporter>()));
    REQUIRE(runtime.Types().Unregister(AssetType::Of<Memo>()));

    assets.SyncTypes();

    CHECK_FALSE(assets.Database().GetInfo(id));
    CHECK_FALSE(assets.StoredObject(id));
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
    }
}

TEST_CASE("An importer's sub-asset kind knows its settings field", "[asset types]")
{
    TypeRegistry types;
    RegisterNote(types);
    types.Register<Memo>("Memo", "Memo").Asset();
    types.Register<SplitImporter>("SplitImporter", "Split Importer")
        .Importer({ ".split" })
        .Produces<Memo>()
        .SubAssets<Note>("extras", "Extras", &SplitImporter::Extras)
        .Field("mode", "Mode", &SplitImporter::Mode);

    const ImporterFacet& importer = *types.Find<SplitImporter>()->Importer;

    const SubAssetKind* kind = importer.SubAssetOf(AssetType::Of<Note>());
    REQUIRE(kind);
    CHECK(kind->Field == "extras");

    // Only the rows that replace sub-assets are left out, as they don't change what the import makes
    const nlohmann::json settings = { { "mode", true }, { "extras", { { "extra", "aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaaa" } } } };
    CHECK(importer.CachedSettings(settings) == nlohmann::json{ { "mode", true } });
    CHECK(importer.CachedSettings(nlohmann::json()).is_null());
}
