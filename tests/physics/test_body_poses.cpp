#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>

#include <crimson/physics/physics.hpp>
#include <crimson/physics/physics_components.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/derived_components.hpp>
#include <crimson/scene/entity.hpp>

#include "support/log_counter.hpp"
#include "support/physics_game.hpp"

using namespace crimson;
using Catch::Approx;
using crimson::tests::GameCode;
using crimson::tests::LogCounter;
using crimson::tests::PhysicsGame;

namespace
{
    constexpr glm::vec3 kUp(0.0f, 1.0f, 0.0f);
    constexpr float kStepSeconds = static_cast<float>(PhysicsGame::kStep);

    const glm::mat4& WorldOf(ConstEntity entity)
    {
        return entity.Get<WorldTransformComponent>().Matrix;
    }

    void MoveBy(Entity entity, const glm::vec3& way)
    {
        entity.Patch<TransformComponent>([&](TransformComponent& transform) { transform.Position += way; });
    }

    void SetKinematic(Entity entity, bool isKinematic)
    {
        entity.Patch<RigidBodyComponent>([&](RigidBodyComponent& body) { body.Kinematic = isKinematic; });
    }

    // The largest change of the speed from one frame to the next, which is 0 for what is drawn perfectly evenly
    float Unevenness(const std::vector<glm::vec3>& drawn, double frame, std::size_t from, std::size_t to)
    {
        float most = 0.0f;
        for (std::size_t index = from + 1; index + 1 < std::min(to, drawn.size()); ++index)
            most = std::max(most, glm::length(drawn[index + 1] - 2.0f * drawn[index] + drawn[index - 1]) / static_cast<float>(frame));

        return most;
    }
}

namespace
{
    enum class Above { Nothing, Dynamic, Kinematic };

    // A crate that moves at 8 m/s, by itself or with the parent it is under, with a hand elsewhere to be put into, and another
    // crate in its way
    struct Situation
    {
        PhysicsGame Game;
        Entity Parent;
        Entity Crate;
        Entity Hand;
        Entity Ahead;
        Entity Watched; // whose movement is compared

        bool Asks = false;
        bool IsBeforePhysics = false; // while that runs

        Situation(bool isKinematic, Above above, bool asks) : Asks(asks)
        {
            Game.Settings.Gravity = {};
            Physics& physics = Game.Physics();

            if (above != Above::Nothing)
                Parent = Game.Create("Parent", { 0.0f, 1.0f, 0.0f });
            if (above == Above::Dynamic)
            {
                Parent.Emplace<RigidBodyComponent>();
                physics.SetVelocity(Parent, { 0.0f, 0.0f, 8.0f });
            }
            if (above == Above::Kinematic)
                Parent.Emplace<RigidBodyComponent>(RigidBodyComponent{ .Kinematic = true });

            Watched = Crate = Game.Crate("Crate", { 0.5f, 0.2f, 0.0f }, { .Kinematic = isKinematic }, Parent);
            Hand = Game.Crate("Hand", { 5.0f, 5.0f, 0.0f });
            Ahead = Game.Crate("Ahead", PhysicsGame::PositionOf(Crate) + glm::vec3(0.0f, 0.0f, 3.6f));

            physics.SetVelocity(Hand, { 0.0f, 0.0f, 2.0f });
            if (!isKinematic)
            {
                physics.SetVelocity(Crate, { 0.0f, 0.0f, 8.0f });
                physics.SetAngularVelocity(Crate, kUp);
            }
        }

        void Ask()
        {
            if (!Asks)
                return;

            for (const Entity entity : { Crate, Ahead, Parent })
            {
                (void)Game.Physics().GetVelocity(entity);
                (void)Game.Physics().GetAngularVelocity(entity);
                if (entity)
                    (void)Game.Physics().GetVelocityAt(entity, glm::vec3(1.0f));
            }
        }

        void SetParent(Entity parent) { Game.World.Entities().SetParent(Crate, parent); }

        // By its Transform where that is the game's
        void Put(const glm::vec3& position)
        {
            if (IsBeforePhysics)
                PhysicsGame::Move(Crate, position);
            else
                Game.Physics().Teleport(Crate, position);
        }

        void Throw() { Game.Physics().SetVelocity(Crate, { 0.0f, 3.0f, 5.0f }); }

        // What moves the kinematic ones, as long as they are that
        void MoveKinematic() const
        {
            const auto* body = Crate.TryGet<RigidBodyComponent>();
            if (Parent && Parent.Get<RigidBodyComponent>().Kinematic)
                MoveBy(Parent, { 0.0f, 0.0f, 0.125f });
            else if (!Parent && body && body->Kinematic)
                MoveBy(Crate, { 0.0f, 0.0f, 0.125f });
        }
    };

    // What code does to the crate in a callback, and the next time that is called. It asks between any two of its lines.
    struct Change
    {
        const char* Name;
        bool StartsKinematic;
        std::function<void(Situation&)> First;
        std::function<void(Situation&)> Next = {};
    };

    const glm::quat kTurn = glm::angleAxis(0.7f, glm::normalize(glm::vec3(1.0f, 2.0f, 3.0f)));
    constexpr glm::vec3 kPlace(1.0f, 2.0f, 3.0f);
    constexpr glm::vec3 kNear(0.5f, 0.2f, 2.0f);

    const std::vector<Change> kChanges{
        { "becomes kinematic", false, [](Situation& s) { SetKinematic(s.Crate, true); } },
        { "becomes kinematic, then moved", false, [](Situation& s) { SetKinematic(s.Crate, true); s.Ask(); s.Put(kNear); } },
        { "teleported, then becomes kinematic", false, [](Situation& s) { s.Game.Physics().Teleport(s.Crate, kPlace, kTurn); s.Ask(); SetKinematic(s.Crate, true); } },
        { "kinematic and back at once", false, [](Situation& s) { SetKinematic(s.Crate, true); s.Ask(); SetKinematic(s.Crate, false); } },
        { "kinematic, and back the next time", false, [](Situation& s) { SetKinematic(s.Crate, true); }, [](Situation& s) { SetKinematic(s.Crate, false); } },

        { "let go", true, [](Situation& s) { SetKinematic(s.Crate, false); } },
        { "let go and thrown", true, [](Situation& s) { SetKinematic(s.Crate, false); s.Ask(); s.Throw(); } },
        { "let go and pushed", true, [](Situation& s) {
            SetKinematic(s.Crate, false);
            s.Ask();
            s.Game.Physics().AddImpulse(s.Crate, { 0.0f, 3.0f, 5.0f });
            s.Game.Physics().AddAngularImpulse(s.Crate, { 0.0f, 0.3f, 0.5f });
        } },
        { "moved, then let go", true, [](Situation& s) { s.Put(kNear); s.Ask(); SetKinematic(s.Crate, false); } },
        { "teleported, let go and thrown", true, [](Situation& s) {
            s.Game.Physics().Teleport(s.Crate, kPlace, kTurn);
            s.Ask();
            SetKinematic(s.Crate, false);
            s.Ask();
            s.Throw();
        } },
        { "let go, then teleported", true, [](Situation& s) { SetKinematic(s.Crate, false); s.Ask(); s.Game.Physics().Teleport(s.Crate, kPlace, kTurn); } },
        { "let go and back at once", true, [](Situation& s) { SetKinematic(s.Crate, false); s.Ask(); SetKinematic(s.Crate, true); } },

        { "dynamic, turned", false, [](Situation& s) { s.Game.Physics().SetRotation(s.Crate, kTurn); } },
        { "dynamic, teleported", false, [](Situation& s) { s.Game.Physics().Teleport(s.Crate, kPlace); } },
        { "dynamic, teleported and turned", false, [](Situation& s) { s.Game.Physics().Teleport(s.Crate, kPlace, kTurn); } },
        { "kinematic, turned", true, [](Situation& s) { s.Game.Physics().SetRotation(s.Crate, kTurn); } },
        { "kinematic, moved", true, [](Situation& s) { s.Put(kNear); } },
        { "kinematic, teleported and turned", true, [](Situation& s) { s.Game.Physics().Teleport(s.Crate, kPlace, kTurn); } },

        { "picked up", false, [](Situation& s) { SetKinematic(s.Crate, true); s.Ask(); s.SetParent(s.Hand); } },
        { "picked up into the hand", false, [](Situation& s) {
            SetKinematic(s.Crate, true);
            s.Ask();
            s.SetParent(s.Hand);
            s.Ask();
            if (s.IsBeforePhysics)
                PhysicsGame::Move(s.Crate, { 0.0f, 0.0f, 1.0f });
        } },
        { "picked up, thrown at once", false, [](Situation& s) {
            SetKinematic(s.Crate, true);
            s.SetParent(s.Hand);
            s.Ask();
            SetKinematic(s.Crate, false);
            s.Throw();
        } },
        { "picked up, thrown the next time", false,
            [](Situation& s) { SetKinematic(s.Crate, true); s.SetParent(s.Hand); },
            [](Situation& s) { SetKinematic(s.Crate, false); s.SetParent(s.Game.World.GetRoot()); s.Ask(); s.Throw(); } },
        { "let go, with SetParent", true, [](Situation& s) { SetKinematic(s.Crate, false); s.Ask(); s.SetParent(s.Game.World.GetRoot()); } },
        { "let go, with SetParent before, thrown", true, [](Situation& s) { s.SetParent(s.Game.World.GetRoot()); s.Ask(); SetKinematic(s.Crate, false); s.Ask(); s.Throw(); } },
        { "kinematic, put under another", true, [](Situation& s) { s.SetParent(s.Hand); } },

        { "heavier, then pushed", false, [](Situation& s) {
            s.Crate.Patch<RigidBodyComponent>([](RigidBodyComponent& body) { body.Mass = 3.0f; });
            s.Ask();
            s.Game.Physics().AddImpulse(s.Crate, { 0.0f, 3.0f, 5.0f });
        } },
        { "kinematic, without its body", true, [](Situation& s) { s.Crate.Remove<RigidBodyComponent>(); } },
        { "without its body, and with one again", false,
            [](Situation& s) { s.Crate.Remove<RigidBodyComponent>(); }, [](Situation& s) { s.Crate.Emplace<RigidBodyComponent>(); } },
        { "switched off, and on again", false,
            [](Situation& s) { s.Crate.Emplace<InactiveComponent>(); }, [](Situation& s) { s.Crate.Remove<InactiveComponent>(); } },
        { "a child of it, made and pushed", true, [](Situation& s) {
            s.Watched = s.Game.Crate("Child", { 0.0f, 3.0f, 0.0f }, {}, s.Crate);
            s.Ask();
            s.Game.Physics().SetVelocity(s.Watched, { 0.0f, -9.0f, 0.0f });
        } },
    };

    // What BeforePhysics reads
    struct Seen
    {
        glm::mat4 World;
        glm::vec3 Velocity;
        glm::vec3 Ahead;
    };

    // Makes the change after eight steps, in a frame that is this far on the way to the next one
    std::vector<Seen> Run(const Change& change, Above above, GameCode::Code GameCode::* stage, double fraction, bool asks)
    {
        Situation situation(change.StartsKinematic, above, asks);
        PhysicsGame& game = situation.Game;
        std::vector<Seen> seen;

        std::vector<std::function<void(Situation&)>> toDo{ change.First, change.Next };
        bool isTime = false;
        const auto act = [&]
        {
            situation.Ask();
            if (isTime && !toDo.empty())
            {
                if (toDo.front())
                    toDo.front()(situation);
                toDo.erase(toDo.begin());
            }
            situation.Ask();
        };

        game.Code().OnBeforePhysics = [&](Physics& physics)
        {
            situation.IsBeforePhysics = true;
            seen.push_back({ WorldOf(situation.Watched), physics.GetVelocity(situation.Watched), PhysicsGame::PositionOf(situation.Ahead) });
            situation.MoveKinematic();
            if (stage == &GameCode::OnBeforePhysics)
                act();
            situation.IsBeforePhysics = false;
        };
        game.Code().OnUpdate = [&](Physics&)
        {
            if (stage == &GameCode::OnUpdate)
                act();
        };

        game.Steps(8);
        isTime = true;
        game.Frame(PhysicsGame::kStep * fraction);
        game.Frame(PhysicsGame::kStep * (1.0 - fraction));
        game.Steps(20);
        return seen;
    }

    float Difference(const std::vector<Seen>& a, const std::vector<Seen>& b)
    {
        REQUIRE(a.size() == b.size());

        float most = 0.0f;
        for (std::size_t index = 0; index < a.size(); ++index)
        {
            for (int column = 0; column < 4; ++column)
                most = std::max(most, glm::distance(a[index].World[column], b[index].World[column]));
            most = std::max({ most, glm::distance(a[index].Velocity, b[index].Velocity), glm::distance(a[index].Ahead, b[index].Ahead) });
        }

        return most;
    }

    void CheckEachChange(const std::function<float(const Change& change, Above above, GameCode::Code GameCode::* stage)>& difference)
    {
        for (const Change& change : kChanges)
        {
            for (const Above above : { Above::Nothing, Above::Dynamic, Above::Kinematic })
            {
                for (const auto stage : { &GameCode::OnBeforePhysics, &GameCode::OnUpdate })
                {
                    CAPTURE(change.Name, static_cast<int>(above), stage == &GameCode::OnBeforePhysics);
                    CHECK(difference(change, above, stage) <= 0.001f);
                }
            }
        }
    }
}

TEST_CASE("Asking for a body changes nothing", "[physics]")
{
    CheckEachChange([](const Change& change, Above above, GameCode::Code GameCode::* stage)
    {
        return Difference(Run(change, above, stage, 0.125, false), Run(change, above, stage, 0.125, true));
    });
}

TEST_CASE("How far between two steps a frame is drawn changes nothing", "[physics]")
{
    CheckEachChange([](const Change& change, Above above, GameCode::Code GameCode::* stage)
    {
        return Difference(Run(change, above, stage, 0.125, false), Run(change, above, stage, 0.875, false));
    });
}

TEST_CASE_METHOD(PhysicsGame, "What rides in a metro is drawn evenly, and its door opens by its own transform", "[physics]")
{
    const double frame = GENERATE(1.0 / 50.0, 1.0 / 60.0, 1.0 / 144.0);
    CAPTURE(frame);

    constexpr float kAcceleration = 2.0f;
    constexpr float kTopSpeed = 20.0f;
    constexpr glm::vec3 kDoorPlace(1.6f, 1.0f, 0.0f);

    const Entity metro = Create("Metro", {});
    metro.Emplace<RigidBodyComponent>(RigidBodyComponent{ .Kinematic = true });
    Box("Ground", { 0.0f, -0.5f, 0.0f }, { 3.0f, 1.0f, 20.0f }, metro);

    const Entity door = Box("Door", kDoorPlace, { 0.1f, 2.0f, 1.5f }, metro);
    door.Emplace<RigidBodyComponent>(RigidBodyComponent{ .Kinematic = true });

    const Entity camera = Create("Camera", { 0.0f, 1.7f, 2.0f }, metro);
    const Entity sleeping = Crate("Sleeping", { 0.3f, 0.52f, -3.0f });
    Steps(200);
    const Entity loose = Crate("Loose", { -0.5f, 0.52f, 3.0f });
    Steps(10);

    // Speeds up for 10 s, turns for 3, in which the door opens for one, and brakes
    float time = 0.0f;
    float speed = 0.0f;
    float yaw = 0.0f;
    float opened = 0.0f;
    Code().OnBeforePhysics = [&](crimson::Physics&)
    {
        time += kStepSeconds;
        speed = std::clamp(speed + (time < 14.0f ? kAcceleration : -kAcceleration) * kStepSeconds, 0.0f, kTopSpeed);
        if (time > 11.0f && time < 14.0f)
            yaw += 0.1f * kStepSeconds;

        Turn(metro, glm::angleAxis(yaw, kUp));
        MoveBy(metro, glm::angleAxis(yaw, kUp) * glm::vec3(0.0f, 0.0f, -speed * kStepSeconds));

        if (time > 12.0f && time < 13.0f)
        {
            opened += kStepSeconds;
            MoveBy(door, { 0.0f, 0.0f, kStepSeconds });
        }
    };

    const std::array riders{ door, camera, sleeping, loose };
    std::array<std::vector<glm::vec3>, riders.size()> drawn; // in the metro's space
    for (double played = 0.0; played < 25.0; played += frame)
    {
        Frame(frame);

        const glm::mat4 toMetro = glm::inverse(WorldOf(metro));
        for (std::size_t rider = 0; rider < riders.size(); ++rider)
            drawn[rider].push_back(glm::vec3(toMetro * WorldOf(riders[rider])[3]));

        if (opened == 0.0f)
            REQUIRE(door.Get<TransformComponent>().Position == kDoorPlace);
    }

    CHECK(glm::length(PositionOf(metro)) > 200.0f);
    CHECK(opened == Approx(1.0f).margin(0.05f));
    CHECK(door.Get<TransformComponent>().Position.z == Approx(opened));

    // Not where the acceleration itself changes, as what lies there starts to lean on its friction, and the door to move
    const std::array<std::pair<double, double>, 6> phases{ { { 1.0, 9.9 }, { 10.2, 10.9 }, { 11.1, 11.9 }, { 12.1, 12.9 }, { 13.1, 13.9 }, { 14.2, 23.5 } } };
    for (std::size_t rider = 0; rider < riders.size(); ++rider)
    {
        for (const auto& [from, to] : phases)
        {
            CAPTURE(riders[rider].Get<NameComponent>().Name, from);
            CHECK(Unevenness(drawn[rider], frame, static_cast<std::size_t>(from / frame), static_cast<std::size_t>(to / frame)) < 0.05f);
        }
    }
}

TEST_CASE_METHOD(PhysicsGame, "A crate that is picked up stays in the hand, and goes on evenly when it is let go", "[physics]")
{
    const bool isKinematicPlayer = GENERATE(false, true);
    const bool isBeforePhysics = GENERATE(true, false);
    const bool leavesParent = GENERATE(false, true);
    const double frame = GENERATE(1.0 / 50.0, 1.0 / 144.0);
    CAPTURE(isKinematicPlayer, isBeforePhysics, leavesParent, frame);

    constexpr float kSpeed = 4.0f;
    Settings.Gravity = {};
    const Entity player = Crate("Player", {}, { .Kinematic = isKinematicPlayer });
    const Entity hand = Create("Hand", { 0.0f, 0.7f, -2.0f }, player);
    const Entity crate = Crate("Crate", { 0.0f, 0.7f, -4.0f });
    if (!isKinematicPlayer)
        Physics().SetVelocity(player, { 0.0f, 0.0f, -kSpeed });

    const auto pickUp = [&]
    {
        SetKinematic(crate, true);
        World.Entities().SetParent(crate, hand);
        if (isBeforePhysics)
            Move(crate, {});
        else
            Physics().Teleport(crate, PositionOf(hand));
    };
    const auto letGo = [&]
    {
        SetKinematic(crate, false);
        if (leavesParent)
            World.Entities().SetParent(crate, World.GetRoot());
    };

    std::function<void()> toDo;
    const auto act = [&]
    {
        if (const auto now = std::exchange(toDo, {}))
            now();
    };
    Code().OnBeforePhysics = [&](crimson::Physics&)
    {
        if (isKinematicPlayer)
            MoveBy(player, { 0.0f, 0.0f, -kSpeed * kStepSeconds });
        if (isBeforePhysics)
            act();
    };
    Code().OnUpdate = [&](crimson::Physics&)
    {
        if (!isBeforePhysics)
            act();
    };

    std::vector<glm::vec3> drawn;
    float fromHand = 0.0f;
    const auto play = [&](double seconds)
    {
        fromHand = 0.0f;
        for (double played = 0.0; played < seconds; played += frame)
        {
            Frame(frame);
            drawn.push_back(PositionOf(crate));
            fromHand = std::max(fromHand, glm::distance(PositionOf(crate), PositionOf(hand)));
        }
    };

    play(0.3);
    toDo = pickUp;
    play(0.1);
    play(0.5);

    // Where it is seen in Update the hand is up to a step behind
    CHECK(fromHand < (isBeforePhysics ? 0.0001f : 1.01f * kSpeed * kStepSeconds));

    const std::size_t end = drawn.size();
    toDo = letGo;
    play(0.2);
    CHECK(Physics().GetVelocity(crate).z == Approx(-kSpeed).margin(0.35f));
    if (isBeforePhysics)
        CHECK(Unevenness(drawn, frame, end - 2, drawn.size()) < 0.02f);
}

TEST_CASE_METHOD(PhysicsGame, "What is moved and let go in the same BeforePhysics goes on from where it was, and Teleport puts it elsewhere", "[physics]")
{
    const bool isTeleported = GENERATE(false, true);
    Settings.Gravity = {};
    const Entity crate = Crate("Crate", {}, { .Kinematic = true });
    Steps(3);

    Code().OnBeforePhysics = [&](crimson::Physics& physics)
    {
        if (isTeleported)
            physics.Teleport(crate, { 2.0f, 0.0f, 0.0f });
        else
            Move(crate, { 2.0f, 0.0f, 0.0f });
        SetKinematic(crate, false);
    };
    Steps(1);
    Code().OnBeforePhysics = {};
    Steps(3);

    CHECK(IsExactly(PositionOf(crate), glm::vec3(isTeleported ? 2.0f : 0.0f, 0.0f, 0.0f)));
    CHECK(IsExactly(Physics().GetVelocity(crate), glm::vec3(0.0f)));
}

TEST_CASE("The parts, the place and the push of a new entity come in any order", "[physics]")
{
    const auto stage = GENERATE(&GameCode::OnBeforePhysics, &GameCode::OnUpdate);
    CAPTURE(stage == &GameCode::OnBeforePhysics);

    enum Part { Collider, Body, Place, Push };
    std::array order{ Collider, Body, Place, Push };
    std::optional<glm::vec3> first;
    do
    {
        CAPTURE(order);
        PhysicsGame game;
        game.Settings.Gravity = {};
        Entity entity;

        game.Code().*stage = [&](Physics& physics)
        {
            entity = game.Create("New", {});
            for (const Part part : order)
            {
                switch (part)
                {
                    case Collider: entity.Emplace<ColliderComponent>(); break;
                    case Body: entity.Emplace<RigidBodyComponent>(); break;
                    case Place: PhysicsGame::Move(entity, { 1.0f, 2.0f, 3.0f }); break;
                    case Push: physics.AddImpulse(entity, { 0.0f, 0.0f, 4.0f }); break;
                }
            }
        };
        game.Frame(PhysicsGame::kStep * 1.5);
        game.Code().*stage = {};
        game.Steps(3);

        const glm::vec3 there = PhysicsGame::PositionOf(entity);
        if (!first)
            first = there;
        CHECK(PhysicsGame::IsExactly(there, *first));
        CHECK(there.x == 1.0f);
        CHECK(there.y == 2.0f);
        CHECK(there.z > 3.1f);
    }
    while (std::ranges::next_permutation(order).found);
}

// The twins move the same, and have no parents
TEST_CASE_METHOD(PhysicsGame, "Dynamic bodies stay their own under each other, a kinematic one and a parent that moves", "[physics]")
{
    const bool isUneven = GENERATE(false, true);
    const auto stage = GENERATE(&GameCode::OnFrame, &GameCode::OnBeforePhysics, &GameCode::OnUpdate);
    const double frame = GENERATE(1.0 / 20.0, 1.0 / 60.0, 1.0 / 144.0);
    CAPTURE(isUneven, stage == &GameCode::OnFrame, stage == &GameCode::OnBeforePhysics, frame);

    constexpr glm::vec3 kToTwin(100.0f, 0.0f, 0.0f);
    constexpr float kSame = 0.0001f;

    Settings.Gravity = {};
    const Entity top = Create("Top", {});
    if (isUneven)
        SetScale(top, { 1.0f, 2.0f, 1.0f });
    const Entity upper = Crate("Upper", {}, {}, top);
    const Entity between = Crate("Between", { 0.0f, 5.0f, 0.0f }, { .Kinematic = true }, upper);
    const Entity lower = Crate("Lower", { 0.0f, 5.0f, 0.0f }, {}, between);
    const Entity upperTwin = Crate("Upper Twin", PositionOf(upper) + kToTwin);
    const Entity lowerTwin = Crate("Lower Twin", PositionOf(lower) + kToTwin);
    Steps(1);

    for (const Entity entity : { upper, upperTwin })
    {
        Physics().SetVelocity(entity, { 0.0f, 0.0f, 8.0f });
        Physics().SetAngularVelocity(entity, { 0.0f, 2.0f, 0.0f });
    }
    for (const Entity entity : { lower, lowerTwin })
    {
        Physics().SetVelocity(entity, { 0.0f, 3.0f, -5.0f });
        Physics().SetAngularVelocity(entity, { 0.0f, -3.0f, 0.0f });
    }

    const auto requireAreTwins = [&]
    {
        for (const auto& [body, twin] : { std::pair(upper, upperTwin), std::pair(lower, lowerTwin) })
        {
            REQUIRE(glm::distance(PositionOf(body) + kToTwin, PositionOf(twin)) <= kSame);
            for (const int axis : { 0, 2 })
                REQUIRE(glm::distance(glm::normalize(WorldOf(body)[axis]), glm::normalize(WorldOf(twin)[axis])) <= kSame);
        }
    };

    float moved = 0.0f;
    const auto moveTop = [&]
    {
        moved += 0.01f;
        Move(top, { moved, 0.0f, 0.0f });
        Turn(top, glm::angleAxis(moved, kUp));
    };
    if (stage != &GameCode::OnBeforePhysics)
        Code().*stage = [&](crimson::Physics&) { moveTop(); };
    Code().OnBeforePhysics = [&](crimson::Physics&)
    {
        requireAreTwins();
        MoveBy(between, { 0.0f, 0.0f, 0.01f });
        if (stage == &GameCode::OnBeforePhysics)
            moveTop();
    };

    for (double played = 0.0; played < 1.0; played += frame)
    {
        Frame(frame);
        requireAreTwins();
    }
}

TEST_CASE("A push at a point that is seen in Update turns the body the same, however far on it is drawn", "[physics]")
{
    const auto spinAfter = [](double fraction)
    {
        PhysicsGame game;
        game.Settings.Gravity = {};
        const Entity crate = game.Crate("Crate", {});
        game.Physics().SetVelocity(crate, { 0.0f, 0.0f, 8.0f });
        game.Steps(8);

        game.Code().OnUpdate = [&](Physics& physics)
        {
            physics.AddImpulseAt(crate, { 0.0f, 1.0f, 0.0f }, PhysicsGame::PositionOf(crate) + glm::vec3(0.5f, 0.0f, 0.0f));
            game.Code().OnUpdate = {};
        };
        game.Frame(PhysicsGame::kStep * fraction);
        game.Frame(PhysicsGame::kStep * (1.0 - fraction));
        return game.Physics().GetAngularVelocity(crate);
    };

    // A box of 1 kg and 1 m has an inertia of 1/6
    const glm::vec3 spin = spinAfter(0.125);
    CHECK(glm::distance(spin, { 0.0f, 0.0f, 3.0f }) < 0.01f);
    CHECK(glm::distance(spin, spinAfter(0.5)) < 0.0001f);
    CHECK(glm::distance(spin, spinAfter(0.875)) < 0.0001f);
}

TEST_CASE_METHOD(PhysicsGame, "What sleeps on a body falls when that is teleported away", "[physics]")
{
    const Entity lift = Crate("Lift", {}, { .Kinematic = true });
    const Entity crate = Crate("Crate", { 0.0f, 1.01f, 0.0f });
    Steps(200);
    REQUIRE(PositionOf(crate).y == Approx(1.0f).margin(0.03f));

    Physics().Teleport(lift, { 20.0f, 0.0f, 0.0f });
    Steps(30);
    CHECK(PositionOf(crate).y < 0.0f);
}

TEST_CASE_METHOD(PhysicsGame, "A kinematic body stays where it is when it leaves its parent and that is destroyed at once", "[physics]")
{
    Settings.Gravity = {};
    const Entity parent = Crate("Parent", {}, { .Kinematic = true });
    const Entity body = Crate("Body", { 0.0f, 2.0f, 0.0f }, { .Kinematic = true }, parent);
    Code().OnBeforePhysics = [&](crimson::Physics&) { MoveBy(parent, { 0.125f, 0.0f, 0.0f }); };
    Steps(4);
    Frame(kStep / 2.0);

    Code().OnBeforePhysics = {};
    World.Entities().SetParent(body, World.GetRoot());
    World.DestroyEntity(parent);
    Steps(3);

    // Where it was after the last step, and not where it was drawn
    CHECK(glm::distance(PositionOf(body), { 0.5f, 2.0f, 0.0f }) < 0.0001f);
    CHECK(IsExactly(Physics().GetVelocity(body), glm::vec3(0.0f)));
}

TEST_CASE_METHOD(PhysicsGame, "A kinematic body that is put under another moving parent in Update stays where it was, and rides with that", "[physics]")
{
    const bool isKinematic = GENERATE(false, true); // the parents
    const bool isMadeFirst = GENERATE(false, true);
    CAPTURE(isKinematic, isMadeFirst);

    constexpr glm::vec3 kPlaceUnderOld(0.0f, 2.0f, 0.0f);
    Settings.Gravity = {};

    Entity body;
    const auto makeBody = [&] { body = Crate("Body", kPlaceUnderOld, { .Kinematic = true }); };
    if (isMadeFirst)
        makeBody();
    const Entity oldParent = Crate("Old Parent", {}, { .Kinematic = isKinematic });
    const Entity newParent = Crate("New Parent", { 5.0f, 0.0f, 0.0f }, { .Kinematic = isKinematic });
    if (!isMadeFirst)
        makeBody();
    World.Entities().SetParent(body, oldParent);

    if (!isKinematic)
    {
        Physics().SetVelocity(oldParent, { 0.0f, 0.0f, 8.0f });
        Physics().SetVelocity(newParent, { 0.0f, 0.0f, -4.0f });
    }

    std::vector<glm::vec3> fromOld;
    std::vector<glm::vec3> fromNew;
    Code().OnBeforePhysics = [&](crimson::Physics&)
    {
        fromOld.push_back(PositionOf(body) - PositionOf(oldParent));
        fromNew.push_back(PositionOf(body) - PositionOf(newParent));
        if (isKinematic)
        {
            MoveBy(oldParent, { 0.0f, 0.0f, 0.125f });
            MoveBy(newParent, { 0.0f, 0.0f, -0.0625f });
        }
    };
    Steps(8);

    Code().OnUpdate = [&](crimson::Physics&) { World.Entities().SetParent(body, newParent); };
    Frame(kStep / 2.0);
    Code().OnUpdate = {};
    Frame(kStep / 2.0);
    Steps(4);

    REQUIRE(fromOld.size() == 13);
    CHECK(glm::distance(fromOld[8], kPlaceUnderOld) < 0.0001f);
    for (std::size_t step = 9; step < fromNew.size(); ++step)
        CHECK(glm::distance(fromNew[step], fromNew[8]) < 0.0001f);
}

TEST_CASE_METHOD(PhysicsGame, "A body that leaves a parent moved by physics and is let go before the next step goes on beside it", "[physics]")
{
    const bool isLetGoBeforePhysics = GENERATE(false, true);
    CAPTURE(isLetGoBeforePhysics);

    constexpr glm::vec3 kPlaceUnderParent(0.0f, 2.0f, 0.0f);
    Settings.Gravity = {};
    const Entity parent = Crate("Parent", {});
    const Entity body = Crate("Body", kPlaceUnderParent, { .Kinematic = true }, parent);
    Physics().SetVelocity(parent, { 0.0f, 0.0f, 8.0f });
    Steps(8);

    Code().OnUpdate = [&](crimson::Physics&)
    {
        World.Entities().SetParent(body, World.GetRoot());
        if (!isLetGoBeforePhysics)
            SetKinematic(body, false);
    };
    Frame(kStep / 2.0);
    Code().OnUpdate = {};

    Code().OnBeforePhysics = [&](crimson::Physics&)
    {
        CHECK(glm::distance(PositionOf(body) - PositionOf(parent), kPlaceUnderParent) < 0.001f);
        if (isLetGoBeforePhysics && body.Get<RigidBodyComponent>().Kinematic)
            SetKinematic(body, false);
    };
    Frame(kStep / 2.0);
    Steps(4);
}

TEST_CASE_METHOD(PhysicsGame, "A body that loses its Rigid Body leaves from its exact place in the next step, and is the game's then", "[physics]")
{
    Settings.Gravity = {};
    const Entity crate = Crate("Crate", {});
    Steps(1);
    Physics().SetVelocity(crate, { 0.0f, 0.0f, 6.4f });
    Steps(4);

    // Draws the crate half a step behind its exact place, which the next BeforePhysics reads
    Frame(kStep / 2.0);
    float exact = 0.0f;
    Code().OnBeforePhysics = [&](crimson::Physics&)
    {
        exact = PositionOf(crate).z;
        Code().OnBeforePhysics = {};
    };

    const LogCounter errors(LogLevel::Error, "wrote the Transform of 'Crate'");
    crate.Remove<RigidBodyComponent>();
    Move(crate, { 9.0f, 0.0f, 0.0f });
    Steps(2);
    CHECK(exact == Approx(0.4f).margin(0.005f));
    CHECK(PositionOf(crate).x == 0.0f);
    CHECK(PositionOf(crate).z == exact);
    CHECK(errors.Count() == 1);

    Move(crate, { 9.0f, 0.0f, 0.0f });
    Steps(2);
    CHECK(IsExactly(PositionOf(crate), glm::vec3(9.0f, 0.0f, 0.0f)));
}

namespace
{
    constexpr std::array kStages{ &GameCode::OnFrame, &GameCode::OnBeforePhysics, &GameCode::OnUpdate, &GameCode::OnLateUpdate };

    // Does each thing in a callback of its own frame, and moves nothing else
    void DoIn(PhysicsGame& game, GameCode::Code GameCode::* stage, const std::vector<std::function<void()>>& things)
    {
        for (const std::function<void()>& thing : things)
        {
            bool isDone = false;
            const GameCode::Code before = game.Code().*stage;
            game.Code().*stage = [&](Physics& physics)
            {
                if (before)
                    before(physics);
                if (!std::exchange(isDone, true))
                    thing();
            };

            // Half a step each, so what is drawn isn't what is exact
            game.Frame(PhysicsGame::kStep / 2.0);
            game.Frame(PhysicsGame::kStep / 2.0);
            game.Code().*stage = before;
        }
    }

    // Where a thing is seen from the other
    glm::vec3 PlaceIn(ConstEntity entity, ConstEntity other)
    {
        return glm::vec3(glm::inverse(WorldOf(other)) * WorldOf(entity)[3]);
    }
}

TEST_CASE("A body whose scale is 0 for a while, or that of its parent, is as it was when it has one again", "[physics]")
{
    const bool isKinematic = GENERATE(false, true);
    const bool isParentFlat = GENERATE(false, true);
    const glm::vec3 flat = GENERATE(glm::vec3(0.0f), glm::vec3(1.0f, 0.0f, 1.0f));
    const auto stage = GENERATE(from_range(kStages));
    const bool isFromStart = GENERATE(false, true);
    CAPTURE(isKinematic, isParentFlat, flat.x, stage == &GameCode::OnBeforePhysics, isFromStart);

    // A dynamic body has its place from the start, which under a flat parent is the parent's
    if (isParentFlat && isFromStart && !isKinematic)
        return;

    PhysicsGame game;
    game.Settings.Gravity = {};
    const Entity parent = game.Create("Parent", { 1.0f, 0.0f, 0.0f });
    PhysicsGame::Turn(parent, glm::angleAxis(0.5f, kUp));
    const Entity body = game.Crate("Body", { 1.0f, 2.0f, 3.0f }, { .Kinematic = isKinematic }, parent);
    PhysicsGame::Turn(body, glm::angleAxis(0.7f, glm::normalize(glm::vec3(1.0f, 2.0f, 3.0f))));
    const Entity mark = game.Create("Mark", glm::vec3(1.0f), body);
    const glm::vec3 place = PhysicsGame::PositionOf(body);
    const glm::vec3 placeOfMark = PhysicsGame::PositionOf(mark);

    const Entity scaled = isParentFlat ? parent : body;
    if (isFromStart)
        PhysicsGame::SetScale(scaled, flat);
    game.Steps(2);

    DoIn(game, stage, { [&] { PhysicsGame::SetScale(scaled, flat); }, [&] { PhysicsGame::SetScale(scaled, glm::vec3(1.0f)); } });
    CHECK(glm::distance(PhysicsGame::PositionOf(body), place) < 0.0001f);
    CHECK(glm::distance(PhysicsGame::PositionOf(mark), placeOfMark) < 0.0001f);
    game.Steps(2);
    CHECK(glm::distance(PhysicsGame::PositionOf(body), place) < 0.0001f);
    CHECK(glm::distance(PhysicsGame::PositionOf(mark), placeOfMark) < 0.0001f);
}

TEST_CASE_METHOD(PhysicsGame, "A body that is turned while its scale is 0 is turned when it has one again", "[physics]")
{
    Settings.Gravity = {};
    const Entity body = Crate("Body", {}, { .Kinematic = GENERATE(false, true) });
    const Entity mark = Create("Mark", { 0.0f, 0.0f, 1.0f }, body);
    SetScale(body, glm::vec3(0.0f));
    Steps(2);

    Physics().Teleport(body, { 5.0f, 0.0f, 0.0f }, glm::angleAxis(glm::half_pi<float>(), kUp));
    Steps(2);
    SetScale(body, glm::vec3(1.0f));
    Steps(2);
    CHECK(glm::distance(PositionOf(mark), { 6.0f, 0.0f, 0.0f }) < 0.0001f);
}

namespace
{
    // What can be teleported, with a kinematic body under it and one under that, and a dynamic one with a kinematic one of its own
    struct Riders
    {
        PhysicsGame Game;
        Entity Carrier;
        Entity Item; // kinematic, with an entity without a body between it and the carrier
        Entity OnItem;
        Entity Loose; // dynamic
        Entity OnLoose;
        Entity Other; // where the item can be put

        std::vector<Entity> Touching;

        Riders(Above carrier, bool isTouched)
        {
            Game.Settings.Gravity = {};
            Carrier = Game.Create("Carrier", { 0.0f, 20.0f, 0.0f });
            if (carrier != Above::Nothing)
                Carrier.Emplace<RigidBodyComponent>(RigidBodyComponent{ .Kinematic = carrier == Above::Kinematic });

            Item = Game.Crate("Item", { 0.0f, 0.0f, 2.0f }, { .Kinematic = true }, Game.Create("Between", { 3.0f, 0.0f, 0.0f }, Carrier));
            OnItem = Game.Crate("On Item", { 3.0f, 0.0f, 0.0f }, { .Kinematic = true }, Item);
            Loose = Game.Crate("Loose", { 0.0f, 4.0f, 0.0f }, {}, Item);
            OnLoose = Game.Crate("On Loose", { 3.0f, 0.0f, 0.0f }, { .Kinematic = true }, Loose);
            Other = Game.Crate("Other", { -30.0f, 0.0f, 0.0f }, { .Kinematic = true });

            if (isTouched)
            {
                for (const Entity entity : { Item, OnItem, OnLoose })
                {
                    for (const float side : { -1.0f, 1.0f })
                    {
                        Touching.push_back(Game.Crate("Touching", PhysicsGame::PositionOf(entity) + glm::vec3(0.0f, 0.0f, side)));
                        Touching.push_back(Game.Crate("Touching", PhysicsGame::PositionOf(entity) + glm::vec3(0.0f, side, 0.0f)));
                    }
                }
            }

            Game.Steps(4);
        }

        void PutUnder(Entity parent) { Game.World.Entities().SetParent(Item, parent); }
    };

    constexpr glm::vec3 kFarAway(100.0f, 7.0f, 40.0f);
}

TEST_CASE("A Teleport takes the kinematic bodies under the entity along, which push nothing, and leaves the dynamic ones", "[physics]")
{
    const Above carrier = GENERATE(Above::Nothing, Above::Dynamic, Above::Kinematic);
    const auto stage = GENERATE(from_range(kStages));
    const bool isTurned = GENERATE(false, true);
    const bool isJustPutThere = GENERATE(false, true);
    CAPTURE(carrier, stage == &GameCode::OnBeforePhysics, isTurned, isJustPutThere);

    Riders riders(carrier, true);
    if (isJustPutThere)
    {
        riders.PutUnder(riders.Other);
        riders.Game.Steps(1);
    }

    const glm::vec3 item = PlaceIn(riders.Item, riders.Carrier);
    const glm::vec3 onItem = PlaceIn(riders.OnItem, riders.Carrier);
    const glm::vec3 loose = PhysicsGame::PositionOf(riders.Loose);
    const glm::vec3 onLoose = PhysicsGame::PositionOf(riders.OnLoose);

    const auto check = [&]
    {
        CHECK(glm::distance(PhysicsGame::PositionOf(riders.Carrier), kFarAway) < 0.0001f);
        CHECK(glm::distance(PlaceIn(riders.Item, riders.Carrier), item) < 0.0001f);
        CHECK(glm::distance(PlaceIn(riders.OnItem, riders.Carrier), onItem) < 0.0001f);
        CHECK(glm::distance(PhysicsGame::PositionOf(riders.Loose), loose) < 0.0001f);
        CHECK(glm::distance(PhysicsGame::PositionOf(riders.OnLoose), onLoose) < 0.0001f);
    };

    DoIn(riders.Game, stage, { [&]
    {
        if (isJustPutThere)
            riders.PutUnder(riders.Carrier);
        riders.Game.Physics().Teleport(riders.Carrier, kFarAway, isTurned ? std::optional(glm::angleAxis(1.0f, glm::normalize(glm::vec3(1.0f, 2.0f, 3.0f)))) : std::nullopt);
        check();
    } });
    check();

    for (int step = 0; step < 4; ++step)
    {
        for (const Entity touching : riders.Touching)
            CHECK(glm::length(riders.Game.Physics().GetVelocity(touching)) < 0.01f);
        riders.Game.Steps(1);
    }
    check();
}

TEST_CASE("What rides on a teleported entity is in its place there when it is let go or put elsewhere, at once or a step later", "[physics]")
{
    const Above carrier = GENERATE(Above::Nothing, Above::Dynamic, Above::Kinematic);
    const auto stage = GENERATE(from_range(kStages));
    const bool isLater = GENERATE(false, true);
    const bool isLetGo = GENERATE(false, true);
    const bool isPutElsewhere = GENERATE(false, true);
    CAPTURE(carrier, stage == &GameCode::OnBeforePhysics, isLater, isLetGo, isPutElsewhere);

    const LogCounter errors(LogLevel::Error, "");
    Riders riders(carrier, false);
    const glm::vec3 item = PlaceIn(riders.Item, riders.Carrier);

    const auto teleport = [&] { riders.Game.Physics().Teleport(riders.Carrier, kFarAway); };
    const auto leave = [&]
    {
        if (isPutElsewhere)
            riders.PutUnder(riders.Other);
        if (isLetGo)
            SetKinematic(riders.Item, false);
    };

    if (isLater)
        DoIn(riders.Game, stage, { teleport, leave });
    else
        DoIn(riders.Game, stage, { [&] { teleport(); leave(); } });

    riders.Game.Steps(8);
    CHECK(glm::distance(PhysicsGame::PositionOf(riders.Item), kFarAway + item) < 0.0001f);
    CHECK(glm::length(riders.Game.Physics().GetVelocity(riders.Item)) < 0.01f);
    CHECK(errors.Count() == 0);
}

TEST_CASE("What is let go around a Teleport of a moving parent keeps the speed of that, and what was let go before it stays", "[physics]")
{
    const auto stage = GENERATE(from_range(kStages));
    const int when = GENERATE(-1, 0, 1); // let go just before, just after, and a step later
    CAPTURE(stage == &GameCode::OnBeforePhysics, when);

    Riders riders(Above::Dynamic, false);
    riders.Game.Physics().SetVelocity(riders.Carrier, { 0.0f, 0.0f, 8.0f });
    riders.Game.Steps(4);

    glm::vec3 before(0.0f);
    const auto teleport = [&] { riders.Game.Physics().Teleport(riders.Carrier, kFarAway); };
    const auto letGo = [&] { SetKinematic(riders.Item, false); };
    const glm::vec3 item = PlaceIn(riders.Item, riders.Carrier);

    if (when > 0)
        DoIn(riders.Game, stage, { teleport, letGo });
    else
        DoIn(riders.Game, stage, { [&]
        {
            before = PhysicsGame::PositionOf(riders.Item);
            if (when < 0)
                letGo();
            teleport();
            if (when == 0)
                letGo();
        } });

    riders.Game.Steps(4);
    CHECK(glm::distance(riders.Game.Physics().GetVelocity(riders.Item), { 0.0f, 0.0f, 8.0f }) < 0.1f); // it is slowed down a little
    if (when < 0)
        CHECK(glm::distance(PhysicsGame::PositionOf(riders.Item), before) < 1.0f);
    else
        CHECK(glm::distance(PlaceIn(riders.Item, riders.Carrier), item) < 0.001f);
}

TEST_CASE_METHOD(PhysicsGame, "What a body holds pushes when that is turned with SetRotation, and is in its place when it is let go at once", "[physics]")
{
    Settings.Gravity = {};
    const Entity player = Crate("Player", {});
    const Entity item = Crate("Item", { 0.0f, 0.0f, -2.0f }, { .Kinematic = true }, player);
    const Entity crate = Crate("Crate", { -1.6f, 0.0f, -1.6f });
    Steps(4);

    SECTION("Turned a little each step")
    {
        for (int step = 1; step <= 20; ++step)
        {
            Physics().SetRotation(player, glm::angleAxis(0.05f * static_cast<float>(step), kUp));
            Steps(1);
        }
        CHECK(glm::length(Physics().GetVelocity(crate)) > 1.0f);
    }

    SECTION("Turned and let go")
    {
        const auto stage = GENERATE(from_range(kStages));
        CAPTURE(stage == &GameCode::OnBeforePhysics);
        DoIn(*this, stage, { [&]
        {
            Physics().SetRotation(player, glm::angleAxis(-glm::half_pi<float>(), kUp));
            SetKinematic(item, false);
        } });
        Steps(4);
        CHECK(glm::distance(PositionOf(item), { 2.0f, 0.0f, 0.0f }) < 0.001f);
        CHECK(glm::length(Physics().GetVelocity(item)) < 0.01f);
    }
}

TEST_CASE_METHOD(PhysicsGame, "A kinematic body that is moved and let go in BeforePhysics logs no error, whatever was done to it before", "[physics]")
{
    const bool isTeleported = GENERATE(false, true);
    const bool hasNewParent = GENERATE(false, true);
    CAPTURE(isTeleported, hasNewParent);

    Settings.Gravity = {};
    const Entity parent = Crate("Parent", {}, { .Kinematic = true });
    const Entity body = Crate("Body", { 0.0f, 0.0f, 3.0f }, { .Kinematic = true }, parent);
    Steps(4);

    const LogCounter errors(LogLevel::Error, "wrote the Transform");
    if (hasNewParent)
        World.Entities().SetParent(body, World.GetRoot());
    if (isTeleported)
        Physics().Teleport(body, { 0.0f, 0.0f, 9.0f });
    DoIn(*this, &GameCode::OnBeforePhysics, { [&]
    {
        MoveBy(body, { 0.0f, 0.0f, 0.1f });
        SetKinematic(body, false);
    } });
    Steps(4);
    CHECK(errors.Count() == 0);
}
