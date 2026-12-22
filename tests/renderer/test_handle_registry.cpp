#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <vector>

#include <crimson/renderer/handle_registry.hpp>
#include <crimson/renderer/resource_handles.hpp>

using namespace crimson;

using Registry = HandleRegistry<TextureHandle, std::string>;

TEST_CASE("A default handle is invalid, and a registered one isn't", "[handles]")
{
    Registry registry;

    CHECK_FALSE(TextureHandle{});
    CHECK(TextureHandle::Invalid() == TextureHandle{});
    CHECK_FALSE(registry.Contains(TextureHandle{}));

    const TextureHandle first = registry.Register("first");

    // The first slot has id 0, the generation is what keeps it apart from an invalid handle
    CHECK(first.GetIndex() == 0);
    CHECK(first);
    CHECK(registry.Get(first) == "first");
}

TEST_CASE("A taken handle stops working, even after its slot is reused", "[handles]")
{
    Registry registry;

    const TextureHandle old = registry.Register("old");
    (void)registry.Take(old);

    CHECK_FALSE(registry.Contains(old));
    CHECK(registry.Find(old) == nullptr);

    const TextureHandle reused = registry.Register("new");

    CHECK(reused.GetIndex() == old.GetIndex());
    CHECK(reused != old);
    CHECK_FALSE(registry.Contains(old));
    CHECK(registry.Get(reused) == "new");

    SECTION("Taking the stale handle leaves the new value alone")
    {
        CHECK_FALSE(registry.Take(old).has_value());
        CHECK(registry.Contains(reused));
    }
}

TEST_CASE("Iterating skips free slots", "[handles]")
{
    Registry registry;

    const TextureHandle a = registry.Register("a");
    const TextureHandle b = registry.Register("b");
    const TextureHandle c = registry.Register("c");
    (void)registry.Take(b);

    std::vector<std::string> values;
    for (const std::string& value : registry)
        values.push_back(value);

    CHECK(values == std::vector<std::string>{ "a", "c" });
    CHECK(registry.GetHandles() == std::vector<TextureHandle>{ a, c });
}

TEST_CASE("Take kills the handle at once and hands the value over", "[handles]")
{
    Registry registry;

    const TextureHandle old = registry.Register("old");
    const std::optional<std::string> taken = registry.Take(old);

    REQUIRE(taken.has_value());
    CHECK(*taken == "old");
    CHECK_FALSE(registry.Contains(old));
    CHECK_FALSE(registry.Take(old).has_value());
    CHECK_FALSE(registry.Take(TextureHandle{}).has_value());

    // The slot is reused with a new generation
    const TextureHandle reused = registry.Register("new");

    CHECK(reused.GetIndex() == old.GetIndex());
    CHECK(reused != old);
    CHECK(registry.Get(reused) == "new");
}
