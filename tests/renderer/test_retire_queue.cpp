#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <tuple>
#include <type_traits>
#include <vector>

#include <crimson/renderer/retire_queue.hpp>

using namespace crimson;

namespace
{
    // Counts how many of it are alive
    struct Counted
    {
        explicit Counted(int id) : Id(id) { ++Alive; }
        Counted(Counted&& other) noexcept : Id(other.Id) { ++Alive; }
        Counted& operator=(Counted&& other) noexcept = default;
        Counted(const Counted&) = delete;
        ~Counted() { --Alive; }

        int Id;
        static inline int Alive = 0;
    };

    struct Named
    {
        std::string Name;
    };

    using Queue = RetireQueue<Counted, Named>;

    struct Recorder
    {
        std::vector<std::string>* Freed;

        void operator()(const Counted& counted) const { Freed->push_back("counted " + std::to_string(counted.Id)); }
        void operator()(const Named& named) const { Freed->push_back(named.Name); }
    };
}

TEST_CASE("A retire queue frees only the entries stamped below the frame, oldest first", "[retire]")
{
    std::vector<std::string> freed;
    Queue queue;

    queue.Push(3, Named{ "late" });
    queue.Push(1, Counted(1));
    queue.Push(2, Named{ "middle" });
    queue.Push(1, Named{ "early" });

    queue.ReleaseBefore(1, Recorder{ &freed });
    CHECK(freed.empty());

    queue.ReleaseBefore(3, Recorder{ &freed });
    CHECK(freed == std::vector<std::string>{ "counted 1", "middle", "early" });

    // Each entry is freed once
    queue.ReleaseBefore(3, Recorder{ &freed });
    CHECK(freed.size() == 3);

    queue.ReleaseBefore(4, Recorder{ &freed });
    CHECK(freed.back() == "late");
    CHECK(queue.Empty());
}

TEST_CASE("ReleaseAll empties the queue in order", "[retire]")
{
    std::vector<std::string> freed;
    Queue queue;

    queue.Push(7, Named{ "a" });
    queue.Push(2, Named{ "b" });
    CHECK_FALSE(queue.Empty());

    queue.ReleaseAll(Recorder{ &freed });

    CHECK(freed == std::vector<std::string>{ "a", "b" });
    CHECK(queue.Empty());
}

TEST_CASE("A retired object lives until it is released", "[retire]")
{
    REQUIRE(Counted::Alive == 0);

    {
        Queue queue;
        queue.Push(1, Counted(1));
        queue.Push(5, Counted(2));
        CHECK(Counted::Alive == 2);

        queue.ReleaseBefore(2, [](auto&) {});
        CHECK(Counted::Alive == 1);
    }

    CHECK(Counted::Alive == 0);
}

TEST_CASE("A release that retires another object leaves it queued", "[retire]")
{
    std::vector<std::string> freed;
    Queue queue;

    queue.Push(1, Named{ "first" });
    queue.Push(5, Named{ "kept" });

    // What a backend whose free retires something else would do
    const auto release = [&](const auto& object)
    {
        Recorder{ &freed }(object);
        queue.Push(9, Named{ "late" });
    };

    queue.ReleaseBefore(2, release);
    CHECK(freed == std::vector<std::string>{ "first" });
    REQUIRE(queue.Size() == 2);

    queue.ReleaseAll(Recorder{ &freed });
    CHECK(freed == std::vector<std::string>{ "first", "kept", "late" });
}

TEST_CASE("Each object is destroyed right after its own release", "[retire]")
{
    REQUIRE(Counted::Alive == 0);

    Queue queue;
    queue.Push(1, Counted(1));
    queue.Push(1, Counted(2));
    queue.Push(1, Counted(3));

    std::vector<int> aliveAtRelease;
    queue.ReleaseBefore(2, [&](const auto&) { aliveAtRelease.push_back(Counted::Alive); });

    CHECK(aliveAtRelease == std::vector<int>{ 3, 2, 1 });
    CHECK(Counted::Alive == 0);
}

TEST_CASE("Releasing nothing keeps the queue as it was", "[retire]")
{
    std::vector<std::string> freed;
    Queue queue;

    queue.Push(4, Named{ "a" });
    queue.Push(2, Named{ "b" });
    queue.Push(3, Named{ "c" });

    queue.ReleaseBefore(2, Recorder{ &freed });
    CHECK(freed.empty());
    CHECK(queue.Size() == 3);

    // The order they were pushed in is kept for a later release
    queue.ReleaseBefore(5, Recorder{ &freed });
    CHECK(freed == std::vector<std::string>{ "a", "b", "c" });
    CHECK(queue.Empty());
}

TEST_CASE("RetireQueueFor puts two type lists in one queue", "[retire]")
{
    static_assert(std::is_same_v<RetireQueueFor<std::tuple<int, float>, std::tuple<char>>, RetireQueue<int, float, char>>);
    static_assert(std::is_same_v<RetireQueueFor<std::tuple<int>, std::tuple<>>, RetireQueue<int>>);
    SUCCEED();
}
