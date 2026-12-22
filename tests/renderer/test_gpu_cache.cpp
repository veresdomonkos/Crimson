#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>

#include <crimson/renderer/gpu_cache.hpp>

#include "support/fake_gpu.hpp"

using namespace crimson;
using crimson::tests::FakeGpuResourceManager;

namespace
{
    // What the keys are made from, and what the traits were asked to do, as the test sets and reads it
    struct World
    {
        std::map<int, int> Versions;                // the keys that exist, and what they say
        std::set<int> Broken;                       // the keys that can't be uploaded
        std::map<int, std::vector<int>> Depends;    // what each key is made from
        std::map<std::uint64_t, int> VersionOf;     // what each GPU copy was made from
        std::vector<int> Dropped;
        bool InPlace = true;                        // whether Update can
        bool FollowsDependency = true;              // whether a replaced dependency can be followed in place
        int Uploads = 0;
        int Updates = 0;
        int Followed = 0;

        struct Changes
        {
            std::vector<int> Added;
            std::vector<int> Changed;
            std::vector<int> Removed;
        };

        Changes Pending;
    };

    struct TestContext
    {
        GpuResourceManager& Gpu;
        World& Where;
    };

    struct Source
    {
        World* Where = nullptr;

        World::Changes Take() const { return std::exchange(Where->Pending, {}); }
    };

    template <bool OnRequest>
    struct Traits
    {
        using Key = int;
        using Resource = VertexBufferHandle;
        using Context = TestContext;
        using ChangeSource = Source;
        using Dependency = int;

        static constexpr bool kOnRequest = OnRequest;

        static std::optional<Resource> Upload(const Context& context, const Key& key)
        {
            if (context.Where.Broken.contains(key) || !context.Where.Versions.contains(key))
                return std::nullopt;

            ++context.Where.Uploads;
            const Resource handle = context.Gpu.CreateVertexBuffer({}, nullptr);
            context.Where.VersionOf[handle.GetRaw()] = context.Where.Versions.at(key);
            return handle;
        }

        static void Destroy(GpuResourceManager& gpu, const Resource& handle) { gpu.DestroyVertexBuffer(handle); }

        static bool Update(const Context& context, Resource& handle, const Key& key)
        {
            if (!context.Where.InPlace)
                return false;

            ++context.Where.Updates;
            context.Where.VersionOf[handle.GetRaw()] = context.Where.Versions.at(key);
            return true;
        }

        template <typename F>
        static void ForEachDependency(const Context& context, const Key& key, F&& each)
        {
            if (const auto found = context.Where.Depends.find(key); found != context.Where.Depends.end())
            {
                for (const int dependency : found->second)
                    each(dependency);
            }
        }

        static bool DependencyReplaced(const Context& context, Resource&, const Key&, const Dependency&)
        {
            ++context.Where.Followed;
            return context.Where.FollowsDependency;
        }

        static void Dropped(const Context& context, const Key& key) { context.Where.Dropped.push_back(key); }
    };

    template <bool OnRequest>
    struct Rig
    {
        FakeGpuResourceManager Gpu;
        World Where;
        GpuCache<Traits<OnRequest>> Cache{ Gpu, TestContext{ Gpu, Where }, Source{ &Where } };

        void Add(int key, int version = 1)
        {
            Where.Versions[key] = version;
            Where.Pending.Added.push_back(key);
        }

        void Change(int key, int version)
        {
            Where.Versions[key] = version;
            Where.Pending.Changed.push_back(key);
        }

        void Remove(int key)
        {
            Where.Versions.erase(key);
            Where.Pending.Removed.push_back(key);
        }

        [[nodiscard]] int VersionOf(int key) const
        {
            const VertexBufferHandle* found = Cache.Find(key);
            return found ? Where.VersionOf.at(found->GetRaw()) : 0;
        }
    };

    using All = Rig<false>;
    using OnRequest = Rig<true>;
}

TEST_CASE("A cache makes the copy of every key that is added, and retires it when the key goes", "[gpu cache]")
{
    All rig;
    rig.Add(1);
    rig.Add(2);
    CHECK(rig.Cache.Find(1) == nullptr);

    rig.Cache.Sync();
    CHECK(rig.Gpu.LiveVertexBuffers == 2);
    CHECK(rig.VersionOf(1) == 1);
    CHECK(rig.VersionOf(2) == 1);

    rig.Remove(1);
    rig.Cache.Sync();

    // Gone to the code that asks, but alive until it is told to be destroyed
    CHECK(rig.Cache.Find(1) == nullptr);
    CHECK(rig.Gpu.LiveVertexBuffers == 2);
    CHECK(rig.Where.Dropped == std::vector{ 1 });

    rig.Cache.DestroyRetired();
    CHECK(rig.Gpu.LiveVertexBuffers == 1);
    CHECK(rig.Cache.Count() == 1);
}

TEST_CASE("A key that changed is made again, and the old copy waits to be destroyed", "[gpu cache]")
{
    All rig;
    rig.Where.InPlace = false;
    rig.Add(1);
    rig.Cache.Sync();

    const VertexBufferHandle first = *rig.Cache.Find(1);

    rig.Change(1, 2);
    rig.Cache.Sync();

    CHECK(*rig.Cache.Find(1) != first);
    CHECK(rig.VersionOf(1) == 2);
    CHECK(rig.Gpu.LiveVertexBuffers == 2);
    CHECK(rig.Cache.Replaced().size() == 1);

    rig.Cache.DestroyRetired();
    CHECK(rig.Gpu.LiveVertexBuffers == 1);

    // Nothing waits for a second time
    rig.Cache.DestroyRetired();
    CHECK(rig.Gpu.LiveVertexBuffers == 1);
}

TEST_CASE("An update in place keeps the copy and says nothing was replaced", "[gpu cache]")
{
    All rig;
    rig.Add(1);
    rig.Cache.Sync();

    const VertexBufferHandle first = *rig.Cache.Find(1);
    const int uploads = rig.Where.Uploads;

    rig.Change(1, 2);
    rig.Cache.Sync();

    CHECK(*rig.Cache.Find(1) == first);
    CHECK(rig.Where.Uploads == uploads);
    CHECK(rig.Where.Updates == 1);
    CHECK(rig.VersionOf(1) == 2);
    CHECK(rig.Cache.Replaced().empty());
    CHECK(rig.Gpu.LiveVertexBuffers == 1);
}

TEST_CASE("Replaced says what was made, made again and retired by the last sync only", "[gpu cache]")
{
    All rig;
    rig.Add(1);
    rig.Add(2);
    rig.Cache.Sync();
    CHECK(rig.Cache.Replaced().size() == 2);

    rig.Where.InPlace = false;
    rig.Remove(1);
    rig.Change(2, 2);
    rig.Cache.Sync();

    const std::vector<int> replaced(rig.Cache.Replaced().begin(), rig.Cache.Replaced().end());
    CHECK(replaced.size() == 2);
    CHECK(std::ranges::find(replaced, 1) != replaced.end());
    CHECK(std::ranges::find(replaced, 2) != replaced.end());

    rig.Cache.Sync();
    CHECK(rig.Cache.Replaced().empty());
}

TEST_CASE("A key that didn't upload is tried again when what it is made from is replaced", "[gpu cache]")
{
    All rig;
    rig.Where.Depends[1] = { 10 };
    rig.Where.Broken.insert(1);
    rig.Add(1);
    rig.Cache.Sync();
    CHECK(rig.Cache.Find(1) == nullptr);

    const int uploads = rig.Where.Uploads;

    // Nothing it is made from changed, so it isn't tried
    rig.Cache.Sync();
    rig.Cache.Sync(std::vector{ 99 });
    CHECK(rig.Where.Uploads == uploads);

    rig.Where.Broken.clear();
    rig.Cache.Sync(std::vector{ 10 });

    REQUIRE(rig.Cache.Find(1));
    CHECK(rig.Cache.Replaced().size() == 1);
}

TEST_CASE("A key that didn't upload is tried again when it changes, and forgotten when it goes", "[gpu cache]")
{
    All rig;
    rig.Where.Broken.insert(1);
    rig.Add(1);
    rig.Cache.Sync();

    rig.Where.Broken.clear();
    rig.Change(1, 2);
    rig.Cache.Sync();
    CHECK(rig.VersionOf(1) == 2);

    rig.Where.Broken.insert(3);
    rig.Add(3);
    rig.Cache.Sync();
    rig.Remove(3);
    rig.Cache.Sync();
    rig.Where.Broken.clear();

    // A failure that was forgotten isn't tried again by what it was made from
    rig.Where.Depends[3] = { 10 };
    rig.Cache.Sync(std::vector{ 10 });
    CHECK(rig.Cache.Find(3) == nullptr);
}

TEST_CASE("What is made from a replaced dependency follows it in place when it can, and is made again when it can't", "[gpu cache]")
{
    All rig;
    rig.Where.Depends[1] = { 10, 11 };
    rig.Add(1);
    rig.Cache.Sync();

    const VertexBufferHandle first = *rig.Cache.Find(1);

    SECTION("In place")
    {
        rig.Cache.Sync(std::vector{ 11 });

        CHECK(*rig.Cache.Find(1) == first);
        CHECK(rig.Where.Followed == 1);
        CHECK(rig.Cache.Replaced().empty());
    }

    SECTION("Made again")
    {
        rig.Where.FollowsDependency = false;
        rig.Cache.Sync(std::vector{ 10 });

        CHECK(*rig.Cache.Find(1) != first);
        CHECK(rig.Cache.Replaced().size() == 1);
        CHECK(rig.Gpu.LiveVertexBuffers == 2);
    }

    SECTION("Made again once even when it changed in the same sync")
    {
        rig.Where.FollowsDependency = false;
        rig.Change(1, 2);
        const int uploads = rig.Where.Uploads;

        rig.Cache.Sync(std::vector{ 10 });

        CHECK(rig.Where.Uploads == uploads + 1);
        CHECK(rig.VersionOf(1) == 2);
    }
}

TEST_CASE("A cache that is asked for its keys makes only those, and only in a sync", "[gpu cache]")
{
    OnRequest rig;
    rig.Add(1);
    rig.Add(2);
    rig.Cache.Sync();

    CHECK(rig.Cache.Find(1) == nullptr);
    CHECK(rig.Where.Uploads == 0);

    rig.Cache.Request(2);
    rig.Cache.Request(2);
    CHECK(rig.Cache.Find(2) == nullptr);
    CHECK(rig.Where.Uploads == 0);

    rig.Cache.Sync();
    CHECK(rig.Cache.Find(1) == nullptr);
    REQUIRE(rig.Cache.Find(2));
    CHECK(rig.Where.Uploads == 1);

    // What is held is kept up to date, and asking for it again is free
    rig.Cache.Request(2);
    rig.Change(2, 5);
    rig.Change(1, 5);
    rig.Cache.Sync();

    CHECK(rig.VersionOf(2) == 5);
    CHECK(rig.Cache.Find(1) == nullptr);
    CHECK(rig.Where.Uploads == 1);
}

TEST_CASE("A key that is asked for and can't be uploaded isn't tried on every sync", "[gpu cache]")
{
    OnRequest rig;
    rig.Where.Broken.insert(1);
    rig.Add(1);

    CHECK_FALSE(rig.Cache.Failed(1));

    rig.Cache.Request(1);
    rig.Cache.Sync();
    CHECK(rig.Cache.Find(1) == nullptr);
    CHECK(rig.Cache.Failed(1));

    rig.Where.Broken.clear();
    rig.Cache.Request(1);
    rig.Cache.Sync();
    CHECK(rig.Cache.Find(1) == nullptr);

    // Until it changes
    rig.Change(1, 2);
    rig.Cache.Sync();
    CHECK(rig.VersionOf(1) == 2);
    CHECK_FALSE(rig.Cache.Failed(1));
}

TEST_CASE("Forgetting a key retires its copy", "[gpu cache]")
{
    OnRequest rig;
    rig.Add(1);
    rig.Cache.Request(1);
    rig.Cache.Sync();
    REQUIRE(rig.Cache.Find(1));

    rig.Cache.Forget(1);
    CHECK(rig.Cache.Find(1) == nullptr);
    CHECK(rig.Gpu.LiveVertexBuffers == 1);

    rig.Cache.DestroyRetired();
    CHECK(rig.Gpu.LiveVertexBuffers == 0);

    // A key that is forgotten before it is made isn't made
    rig.Cache.Request(1);
    rig.Cache.Forget(1);
    rig.Cache.Sync();
    CHECK(rig.Cache.Find(1) == nullptr);
}

TEST_CASE("A cache destroys what it holds, and what it retired, when it goes", "[gpu cache]")
{
    FakeGpuResourceManager gpu;
    World where;

    {
        GpuCache<Traits<false>> cache(gpu, TestContext{ gpu, where }, Source{ &where });
        where.InPlace = false;
        where.Versions = { { 1, 1 }, { 2, 1 } };
        where.Pending.Added = { 1, 2 };
        cache.Sync();

        where.Versions[1] = 2;
        where.Pending.Changed = { 1 };
        cache.Sync();
        CHECK(gpu.LiveVertexBuffers == 3);
    }

    CHECK(gpu.LiveVertexBuffers == 0);
}
