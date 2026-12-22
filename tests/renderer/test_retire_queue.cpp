#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <variant>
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

    using Queue = RetireQueue<std::variant<Counted, Named>>;

    struct Recorder
    {
        std::vector<std::string>* Freed;

        void operator()(const Counted& counted) const { Freed->push_back("counted " + std::to_string(counted.Id)); }
        void operator()(const Named& named) const { Freed->push_back(named.Name); }
    };
}

TEST_CASE("A retire queue frees an object only once its last frame is finished, oldest first", "[retire]")
{
    std::vector<std::string> freed;
    Queue queue;

    queue.Push(1, Counted(1));
    queue.Push(1, Named{ "first" });
    queue.Push(2, Named{ "second" });
    queue.Push(3, Named{ "third" });

    queue.FreeThrough(0, Recorder{ &freed });
    CHECK(freed.empty());

    queue.FreeThrough(2, Recorder{ &freed });
    CHECK(freed == std::vector<std::string>{ "counted 1", "first", "second" });

    // Each object is freed once, and finishing the newest frame frees what is left
    queue.FreeThrough(3, Recorder{ &freed });
    CHECK(freed == std::vector<std::string>{ "counted 1", "first", "second", "third" });
}

TEST_CASE("A retired object lives until it is freed", "[retire]")
{
    REQUIRE(Counted::Alive == 0);

    {
        Queue queue;
        queue.Push(1, Counted(1));
        queue.Push(5, Counted(2));
        CHECK(Counted::Alive == 2);

        queue.FreeThrough(1, [](auto&) {});
        CHECK(Counted::Alive == 1);
    }

    CHECK(Counted::Alive == 0);
}

TEST_CASE("Each retired object is destroyed right after its own free", "[retire]")
{
    REQUIRE(Counted::Alive == 0);

    Queue queue;
    queue.Push(1, Counted(1));
    queue.Push(1, Counted(2));
    queue.Push(1, Counted(3));

    std::vector<int> aliveAtFree;
    queue.FreeThrough(1, [&](const auto&) { aliveAtFree.push_back(Counted::Alive); });

    CHECK(aliveAtFree == std::vector<int>{ 3, 2, 1 });
    CHECK(Counted::Alive == 0);
}
