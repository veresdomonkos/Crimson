#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <crimson/assets/asset_database.hpp>
#include <crimson/assets/import_source.hpp>
#include <crimson/types/type_registry.hpp>
#include <crimson/assets/asset_builder.hpp>
#include <crimson/assets/import_cache.hpp>
#include <crimson/assets/mesh.hpp>
#include <crimson/assets/texture.hpp>
#include <crimson/scene/native_types.hpp>

#include <crimson/core/hash.hpp>
#include <crimson/core/log.hpp>
#include <crimson/engine_resources/engine_resources.hpp>

#include "support/log_counter.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::tests::LogCounter;
using crimson::tests::TempFolder;

namespace fs = std::filesystem;

constexpr std::string_view kKind = "things";
constexpr uint64_t kKey = 0x1234abcd5678ef90ull;

constexpr std::string_view kEngineHeader = "shaders/crimson/math.hlsli";

static ImportCacheStats Since(const ImportCacheStats& before)
{
    const ImportCacheStats now = ImportCache::Stats();
    return { now.Hits - before.Hits, now.Stores - before.Stores };
}

static ImportDependency EngineDependency(std::string_view path, uint64_t hash)
{
    return { ImportDependency::Origin::Engine, std::string(path), hash };
}

static std::string ReadAll(const fs::path& file)
{
    std::ifstream stream(file, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
}

static void WriteAll(const fs::path& file, const std::string& bytes)
{
    std::ofstream stream(file, std::ios::binary | std::ios::trunc);
    stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

// The one entry a kind's folder holds
static fs::path OnlyEntry(const fs::path& folder)
{
    std::vector<fs::path> files;
    for (const fs::directory_entry& entry : fs::directory_iterator(folder))
        files.push_back(entry.path());

    REQUIRE(files.size() == 1);
    CHECK(files[0].extension() == ".bin");
    return files[0];
}

static fs::path EntryFile(const fs::path& folder, std::string_view kind = kKind)
{
    return folder / kind / "1234abcd5678ef90.bin";
}

static fs::path StampFile(const fs::path& folder, AssetID id)
{
    return folder / "imports" / (id.ToString() + ".bin");
}

// As if its last use was that many days ago
static void Age(const fs::path& file, int days)
{
    fs::last_write_time(file, fs::file_time_type::clock::now() - std::chrono::days(days));
}

constexpr std::size_t kKeyOffset = sizeof(uint32_t) * 2;
constexpr std::size_t kChecksumOffset = kKeyOffset + sizeof(uint64_t) * 2;
constexpr std::size_t kPayloadOffset = kChecksumOffset + sizeof(uint64_t);

// Puts a huge count in the payload, and makes the checksum match it
static void SetPayloadCount(std::string& bytes, std::size_t offsetInPayload)
{
    const uint64_t huge = ~uint64_t(0) / 2;
    std::memcpy(bytes.data() + kPayloadOffset + offsetInPayload, &huge, sizeof(huge));

    const uint64_t checksum = Fnv1a(std::string_view(bytes).substr(kPayloadOffset));
    std::memcpy(bytes.data() + kChecksumOffset, &checksum, sizeof(checksum));
}

TEST_CASE("A stored entry is found with its bytes", "[import cache]")
{
    const TempFolder temp;
    ImportCache cache(temp.Path());

    const ImportCacheStats before = ImportCache::Stats();
    cache.Store(kKind, kKey, "some bytes\0with a zero");

    const auto hit = cache.Find(kKind, kKey);
    REQUIRE(hit);
    CHECK(*hit == "some bytes\0with a zero");

    CHECK(Since(before).Stores == 1);
    CHECK(Since(before).Hits == 1);
    CHECK_FALSE(cache.Find(kKind, kKey + 1));
}

TEST_CASE("The memory layer needs no disk", "[import cache]")
{
    const TempFolder temp;
    ImportCache cache(temp.Path() / "cache");

    cache.Store(kKind, kKey, "bytes");
    fs::remove_all(temp.Path() / "cache");

    const auto hit = cache.Find(kKind, kKey);
    REQUIRE(hit);
    CHECK(*hit == "bytes");
}

TEST_CASE("A new process reads the folder", "[import cache]")
{
    const TempFolder temp;

    {
        ImportCache cache(temp.Path());
        cache.Store(kKind, kKey, "bytes");
    }

    CHECK(fs::exists(EntryFile(temp.Path())));

    ImportCache fresh(temp.Path());

    const ImportCacheStats before = ImportCache::Stats();
    const auto hit = fresh.Find(kKind, kKey);
    REQUIRE(hit);
    CHECK(*hit == "bytes");
    CHECK(Since(before).Hits == 1);
    CHECK(Since(before).Stores == 0);
}

TEST_CASE("Forgetting the memory leaves the folder", "[import cache]")
{
    const TempFolder temp;
    ImportCache cache(temp.Path());
    cache.Store(kKind, kKey, "bytes");

    cache.ForgetMemory();
    fs::remove(EntryFile(temp.Path()));
    CHECK_FALSE(cache.Find(kKind, kKey));
}

TEST_CASE("Each cache keeps its own memory and folder", "[import cache]")
{
    const TempFolder temp;
    ImportCache a(temp.Path() / "a");
    ImportCache b(temp.Path() / "b");

    a.Store(kKind, kKey, "bytes");
    CHECK(fs::exists(EntryFile(temp.Path() / "a")));

    // What another cache has in memory doesn't stand in for an entry in this one's folder
    CHECK_FALSE(b.Find(kKind, kKey));

    b.Store(kKind, kKey, "bytes");
    CHECK(fs::exists(EntryFile(temp.Path() / "b")));
}

TEST_CASE("Kinds don't share entries", "[import cache]")
{
    const TempFolder temp;
    ImportCache cache(temp.Path());

    cache.Store("a", kKey, "from a");
    cache.Store("b", kKey, "from b");
    CHECK(fs::exists(EntryFile(temp.Path(), "a")));
    CHECK(fs::exists(EntryFile(temp.Path(), "b")));

    cache.ForgetMemory();
    REQUIRE(cache.Find("a", kKey));
    REQUIRE(cache.Find("b", kKey));
    CHECK(*cache.Find("a", kKey) == "from a");
    CHECK(*cache.Find("b", kKey) == "from b");
    CHECK_FALSE(cache.Find("c", kKey));
}

TEST_CASE("A broken cache file is a miss", "[import cache]")
{
    const TempFolder temp;
    ImportCache cache(temp.Path());

    const LogCounter errors(LogLevel::Error, "");

    cache.Store(kKind, kKey, "bytes");
    const fs::path file = OnlyEntry(temp.Path() / kKind);

    const auto truncate = [](std::string& bytes) { bytes.resize(bytes.size() / 2); };
    const auto garbage = [](std::string& bytes) { bytes.assign(bytes.size(), 'x'); };
    const auto oldFormat = [](std::string& bytes)
    {
        const uint32_t old = kImportCacheFormat - 1;
        std::memcpy(bytes.data() + sizeof(uint32_t), &old, sizeof(old));
    };
    const auto wrongKey = [](std::string& bytes)
    {
        const uint64_t other = kKey + 1;
        std::memcpy(bytes.data() + kKeyOffset, &other, sizeof(other));
    };

    for (const auto& damage : { +truncate, +garbage, +oldFormat, +wrongKey })
    {
        std::string bytes = ReadAll(file);
        damage(bytes);

        cache.ForgetMemory();
        WriteAll(file, bytes);
        CHECK_FALSE(cache.Find(kKind, kKey));

        cache.Store(kKind, kKey, "bytes");
        cache.ForgetMemory();
        CHECK(cache.Find(kKind, kKey));
    }

    CHECK(errors.Count() == 0);
}

TEST_CASE("A broken stamp file is a miss", "[import cache]")
{
    const TempFolder temp;
    ImportCache cache(temp.Path());

    const LogCounter errors(LogLevel::Error, "");
    const AssetID id = AssetID::Generate();

    ImportStamp stamp;
    stamp.Dependencies.push_back({ ImportDependency::Origin::File, "x.txt", 1 });
    cache.StoreStamp(id, stamp);
    const fs::path file = StampFile(temp.Path(), id);

    const auto truncate = [](std::string& bytes) { bytes.resize(bytes.size() / 2); };
    const auto garbage = [](std::string& bytes) { bytes.assign(bytes.size(), 'x'); };

    // The header and checksum are right, so it is the payload's own count that has to be refused
    const auto hugeDependencyCount = [](std::string& bytes) { SetPayloadCount(bytes, sizeof(uint64_t) + 1 + sizeof(uint64_t)); };

    for (const auto& damage : { +truncate, +garbage, +hugeDependencyCount })
    {
        std::string bytes = ReadAll(file);
        damage(bytes);

        cache.ForgetMemory();
        WriteAll(file, bytes);
        CHECK_FALSE(cache.FindStamp(id));

        cache.StoreStamp(id, stamp);
        cache.ForgetMemory();
        CHECK(cache.FindStamp(id));
    }

    CHECK(errors.Count() == 0);
}

TEST_CASE("A disk hit sets the date of the entry to now", "[import cache]")
{
    const TempFolder temp;

    {
        ImportCache cache(temp.Path());
        cache.Store(kKind, kKey, "bytes");
    }

    const fs::path file = EntryFile(temp.Path());
    Age(file, 40);

    ImportCache fresh(temp.Path());
    REQUIRE(fresh.Find(kKind, kKey));

    CHECK(fs::last_write_time(file) > fs::file_time_type::clock::now() - std::chrono::days(1));
}

namespace
{
    struct Imported
    {
        std::string Bytes;
        bool Hit = false;
        ImportStamp Stamp;
    };

    // An import of a source file, whose lines name the files next to it that it reads. What it makes is what they hold.
    // The asset is at assetPath, the previous stamp is the one of the import before, and extra are dependencies it
    // reads besides.
    Imported Import(ImportCache& cache, const AssetDatabase& database, const fs::path& file, std::string_view assetPath,
                    const ImportStamp* previous = nullptr, const ImporterFacet* importer = nullptr,
                    const AnyValue& settings = {}, std::span<const ImportDependency> extra = {})
    {
        AssetInfo info;
        info.Type = &TypeOf<Texture>();
        info.Path = std::string(assetPath);
        info.Settings = settings;

        ImportSource source(info, file, nullptr, cache, database, importer, previous);

        const auto text = source.Read();
        REQUIRE(text);

        Imported result;

        if (auto hit = source.FindCached("fake", *text))
        {
            result.Bytes = std::move(*hit);
            result.Hit = true;
        }
        else
        {
            std::string_view names = *text;
            while (!names.empty())
            {
                const std::size_t end = names.find('\n');
                const std::string name(names.substr(0, end));
                result.Bytes += source.Read(file.parent_path() / name).value_or("") + "|";
                names.remove_prefix(end == std::string_view::npos ? names.size() : end + 1);
            }

            std::vector<ImportDependency> dependencies = source.Dependencies();
            dependencies.insert(dependencies.end(), extra.begin(), extra.end());
            source.StoreCached("fake", *text, dependencies, result.Bytes);
        }

        result.Stamp = source.Stamp(7);
        return result;
    }
}

TEST_CASE("An import caches through the import source", "[import cache]")
{
    const TempFolder temp;
    const fs::path sibling = temp.Write("input.txt", "one");
    const fs::path file = temp.Write("thing.fake", "input.txt");

    ImportCache cache(temp.Path() / "cache");

    TypeRegistry types;
    const AssetDatabase database(types, temp.Path());

    const Imported first = Import(cache, database, file, "thing.fake");
    CHECK_FALSE(first.Hit);
    CHECK(first.Bytes == "one|");
    CHECK(first.Stamp.SourceHash == Fnv1a("input.txt"));
    CHECK(first.Stamp.Inputs == 7);
    REQUIRE(first.Stamp.Dependencies.size() == 1);
    CHECK(first.Stamp.Dependencies[0].Path == "input.txt");
    REQUIRE(first.Stamp.Entries.size() == 1);
    CHECK(first.Stamp.Entries[0].Kind == "fake");

    // Nothing says which files an entry was made from until a stamp does
    CHECK_FALSE(Import(cache, database, file, "thing.fake").Hit);

    const Imported second = Import(cache, database, file, "thing.fake", &first.Stamp);
    CHECK(second.Hit);
    CHECK(second.Bytes == "one|");
    CHECK(second.Stamp.Entries[0].Key == first.Stamp.Entries[0].Key);

    temp.Write("input.txt", "two");
    const Imported third = Import(cache, database, file, "thing.fake", &second.Stamp);
    CHECK_FALSE(third.Hit);
    CHECK(third.Bytes == "two|");

    CHECK(Import(cache, database, file, "thing.fake", &third.Stamp).Hit);

    // Back to what it was, which is what the first entry is
    temp.Write("input.txt", "one");
    CHECK(Import(cache, database, file, "thing.fake", &third.Stamp).Hit);
}

TEST_CASE("The cache key ignores the asset's path and folder", "[import cache]")
{
    const TempFolder temp;
    const fs::path a = temp.Write("a/s.fake", "");
    const fs::path b = temp.Write("deeper/b/moved.fake", "");

    ImportCache cache;

    TypeRegistry types;
    const AssetDatabase database(types, temp.Path());

    CHECK_FALSE(Import(cache, database, a, "a/s.fake").Hit);
    CHECK(Import(cache, database, b, "deeper/b/moved.fake").Hit);
}

TEST_CASE("A dependency that resolves to other contents is a miss", "[import cache]")
{
    const TempFolder temp;
    const fs::path a = temp.Write("a/s.fake", "x.mtl");
    temp.Write("a/x.mtl", "one");
    const fs::path b = temp.Write("b/s.fake", "x.mtl");
    temp.Write("b/x.mtl", "two");

    ImportCache cache;

    TypeRegistry types;
    const AssetDatabase database(types, temp.Path());

    const Imported made = Import(cache, database, a, "a/s.fake");
    CHECK_FALSE(made.Hit);

    CHECK_FALSE(Import(cache, database, b, "b/s.fake", &made.Stamp).Hit);

    temp.Write("b/x.mtl", "one");
    CHECK(Import(cache, database, b, "b/s.fake", &made.Stamp).Hit);
}

TEST_CASE("A dependency that appears where one was missing is a miss", "[import cache]")
{
    const TempFolder temp;
    const fs::path file = temp.Write("s.fake", "later.txt");

    ImportCache cache;

    TypeRegistry types;
    const AssetDatabase database(types, temp.Path());

    const Imported made = Import(cache, database, file, "s.fake");
    REQUIRE(made.Stamp.Dependencies.size() == 1);
    CHECK_FALSE(made.Stamp.Dependencies[0].Hash);

    CHECK(Import(cache, database, file, "s.fake", &made.Stamp).Hit);

    temp.Write("later.txt", "now it is there");
    CHECK_FALSE(Import(cache, database, file, "s.fake", &made.Stamp).Hit);
}

TEST_CASE("A changed engine resource is a miss", "[import cache]")
{
    const EmbeddedFile* header = FindEmbeddedFile(GetEngineResources(), kEngineHeader);
    REQUIRE(header);

    const TempFolder temp;
    const fs::path file = temp.Write("s.fake", "");

    TypeRegistry types;
    AssetDatabase database(types, temp.Path());
    database.AddEngineResources(GetEngineResources());

    // Whether an import that read the engine resource with that hash and path is found again by one with the stamp it made
    const auto found = [&](const ImportDependency& read)
    {
        ImportCache cache;
        const Imported made = Import(cache, database, file, "s.fake", nullptr, nullptr, {}, { &read, 1 });
        return Import(cache, database, file, "s.fake", &made.Stamp).Hit;
    };

    CHECK(found(EngineDependency(kEngineHeader, Fnv1a(header->Text()))));
    CHECK_FALSE(found(EngineDependency(kEngineHeader, Fnv1a(header->Text()) + 1)));
    CHECK_FALSE(found(EngineDependency("shaders/no/such/header.hlsli", 1)));
}

TEST_CASE("The cache key leaves out the rows that replace sub-assets, and keeps the rest, the importer's version and its tools", "[import cache]")
{
    const TempFolder temp;
    const fs::path file = temp.Write("s.fake", "");

    TypeRegistry types;
    RegisterNativeTypes(types);
    const AssetDatabase database(types, temp.Path());

    ImporterFacet importer = *ImporterOf(TypeOf<ObjImporter>());
    importer.Tools = +[]() -> std::string_view { return "1"; };

    ObjImporter settings;
    settings.FlipV = true;
    settings.Materials.Assets["plain"] = {};

    // Whether what an import made with the settings is found by one made with the changed ones
    const auto found = [&](const ObjImporter& changed, const ImporterFacet* facet, const ImporterFacet* stored)
    {
        const auto typed = [](const ObjImporter& value) { return TypeOf<ObjImporter>().Value->Copy(ConstAnyPtr(&value)); };

        ImportCache cache;
        Import(cache, database, file, "s.fake", nullptr, stored, typed(settings));
        return Import(cache, database, file, "s.fake", nullptr, facet, typed(changed)).Hit;
    };

    ObjImporter otherRows = settings;
    otherRows.Materials.Assets.clear();
    otherRows.Materials.Assets["glass"] = {};

    ObjImporter noRows = settings;
    noRows.Materials.Assets.clear();

    ObjImporter flipped = settings;
    flipped.FlipV = false;

    // The rows are what the manager applies after the import, so they don't change what it makes
    CHECK(found(otherRows, &importer, &importer));
    CHECK(found(noRows, &importer, &importer));

    // What the import does read does
    CHECK_FALSE(found(flipped, &importer, &importer));

    ImporterFacet newer = importer;
    newer.Version = 2;
    CHECK_FALSE(found(settings, &newer, &importer));

    ImporterFacet retooled = importer;
    retooled.Tools = +[]() -> std::string_view { return "2"; };
    CHECK_FALSE(found(settings, &retooled, &importer));

    // Without an importer there is nothing that says what the settings are, so they don't count
    CHECK(found(flipped, nullptr, nullptr));
    CHECK(found(settings, nullptr, nullptr));
}

TEST_CASE("A stamp is found by the asset's id, and isn't counted", "[import cache]")
{
    const TempFolder temp;
    const AssetID id = AssetID::Generate();

    ImportStamp stamp;
    stamp.Inputs = 42;
    stamp.SourceHash = 99;
    stamp.Dependencies = { { ImportDependency::Origin::File, "../x.mtl", 5 }, { ImportDependency::Origin::File, "missing.txt", std::nullopt } };
    stamp.Entries = { { "meshes", kKey, { { ImportDependency::Origin::Engine, "shaders/crimson/math.hlsli", 8 } } }, { "shaders", 3, {} } };

    const ImportCacheStats before = ImportCache::Stats();

    {
        ImportCache cache(temp.Path() / "cache");
        cache.StoreStamp(id, stamp);
        CHECK(cache.FindStamp(id));
    }

    CHECK(fs::exists(StampFile(temp.Path() / "cache", id)));

    ImportCache fresh(temp.Path() / "cache");
    const auto found = fresh.FindStamp(id);
    REQUIRE(found);

    CHECK(found->Inputs == 42);
    CHECK(found->SourceHash == 99);
    REQUIRE(found->Dependencies.size() == 2);
    CHECK(found->Dependencies[0].Path == "../x.mtl");
    CHECK(found->Dependencies[0].Hash == 5);
    CHECK(found->Dependencies[1].Path == "missing.txt");
    CHECK_FALSE(found->Dependencies[1].Hash);
    REQUIRE(found->Entries.size() == 2);
    CHECK(found->Entries[0].Kind == "meshes");
    CHECK(found->Entries[0].Key == kKey);
    REQUIRE(found->Entries[0].Dependencies.size() == 1);
    CHECK(found->Entries[0].Dependencies[0].From == ImportDependency::Origin::Engine);
    CHECK(found->Entries[1].Key == 3);

    CHECK_FALSE(fresh.FindStamp(AssetID::Generate()));

    // Stats is of what importers made
    CHECK(Since(before).Stores == 0);
    CHECK(Since(before).Hits == 0);
}

TEST_CASE("A sweep deletes the entries that nothing lists after a month", "[import cache]")
{
    const TempFolder temp;

    {
        ImportCache cache(temp.Path());
        cache.Store("old", kKey, "bytes");
        cache.Store("young", kKey, "bytes");
    }

    Age(EntryFile(temp.Path(), "old"), 40);
    Age(EntryFile(temp.Path(), "young"), 20);

    ImportCache cache(temp.Path());
    cache.Sweep({});

    CHECK_FALSE(fs::exists(EntryFile(temp.Path(), "old")));
    CHECK(fs::exists(EntryFile(temp.Path(), "young")));
}

TEST_CASE("A sweep keeps the entries a source's stamp lists, at any age", "[import cache]")
{
    const TempFolder temp;
    const AssetID listed = AssetID::Generate();
    const AssetID gone = AssetID::Generate();

    ImportStamp stamp;
    stamp.Entries = { { std::string(kKind), kKey, {} } };

    {
        ImportCache cache(temp.Path());
        cache.Store(kKind, kKey, "bytes");
        cache.StoreStamp(listed, stamp);
        cache.StoreStamp(gone, {});
    }

    Age(EntryFile(temp.Path()), 40);
    Age(StampFile(temp.Path(), listed), 40);
    Age(StampFile(temp.Path(), gone), 40);

    {
        ImportCache cache(temp.Path());
        const AssetID sources[] = { listed };
        cache.Sweep(sources);

        CHECK(fs::exists(EntryFile(temp.Path())));
        CHECK(fs::exists(StampFile(temp.Path(), listed)));

        // The stamp of an asset that is gone goes like any other file
        CHECK_FALSE(fs::exists(StampFile(temp.Path(), gone)));
    }

    // With no sources it is the age alone, and reading the stamp above was a use of it
    Age(StampFile(temp.Path(), listed), 40);

    ImportCache cache(temp.Path());
    cache.Sweep({});
    CHECK_FALSE(fs::exists(EntryFile(temp.Path())));
    CHECK_FALSE(fs::exists(StampFile(temp.Path(), listed)));
}

TEST_CASE("A sweep of a cache without a folder does nothing", "[import cache]")
{
    ImportCache cache;
    cache.Store(kKind, kKey, "bytes");
    cache.StoreStamp(AssetID::Generate(), {});

    cache.Sweep({});
    CHECK(cache.Find(kKind, kKey));
}
