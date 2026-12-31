#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>

#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/bootstrap/engine.hpp>
#include <crimson/physics/physics_components.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/entity.hpp>
#include <crimson/scene/project/project_runtime.hpp>

#include "crimson/editor/gizmos/gizmo_renderer.hpp"
#include "crimson/editor/gizmos/scene_gizmos.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using namespace crimson::editor;
using Catch::Approx;

namespace
{
    constexpr ui::Rect kPicture{ { 0.0f, 0.0f }, { 200.0f, 200.0f } };

    // Looking down -Z from 10 away, 20 pixels to a unit, with the origin in the middle of the picture
    const CameraView kView{
        glm::lookAt(glm::vec3(0.0f, 0.0f, 10.0f), glm::vec3(0.0f), glm::vec3(0.0f, 1.0f, 0.0f)),
        glm::orthoRH_ZO(-5.0f, 5.0f, -5.0f, 5.0f, 0.1f, 100.0f),
        glm::vec3(0.0f, 0.0f, 10.0f)
    };

    glm::vec2 OnScreen(float x, float y)
    {
        return { 100.0f + x * 20.0f, 100.0f - y * 20.0f };
    }

    struct Fixture
    {
        tests::TempFolder Temp;
        ProjectRuntime Runtime{ GetEngineResources(), RegisterEngineTypes, Temp.Path() };
        Scene World;
        TypePlugins Plugins = MakeTypePlugins();
        std::vector<GizmoType> Types = GizmoTypes(Runtime.Assets().Types(), Plugins);
        GizmoSettings Settings;
        MeshEdges Edges{ Runtime.Assets() };
        GizmoList List;
        HandleState State;
        std::vector<HandleMark> Marks;

        void Collect(ConstEntity selected, ConstEntity hidden = {})
        {
            CollectGizmos(List, Edges, World, Types, Settings, { selected, hidden, 16.0f / 9.0f, kView });
        }

        [[nodiscard]] bool HasLinesOf(ConstEntity entity) const
        {
            return std::ranges::any_of(List.Lines, [&](const GizmoList::Line& line) { return line.Entity == entity.GetRaw(); });
        }

        // One frame of the handles with the mouse over a point of the z = 0 plane. What they changed is put on the entity.
        bool Frame(Entity entity, float x, float y, bool pressed, bool down)
        {
            const HandleInput input{
                .ViewProj = kView.GetViewProj(),
                .Picture = kPicture,
                .Mouse = OnScreen(x, y),
                .RayOrigin = { x, y, 10.0f },
                .RayDirection = { 0.0f, 0.0f, -1.0f },
                .Hoverable = true,
                .Pressed = pressed,
                .Down = down
            };

            Marks.clear();
            std::vector<GizmoEdit> edits = EditGizmos(State, Marks, Types, Settings, { entity }, input);

            for (GizmoEdit& edit : edits)
                entity.Patch(*edit.Type, [&](MutAnyPtr component) { edit.Type->Object.Assign(component, edit.Component.View()); });

            return !edits.empty();
        }

        void Drag(Entity entity, glm::vec2 from, glm::vec2 to)
        {
            Frame(entity, from.x, from.y, false, false);
            Frame(entity, from.x, from.y, true, true);
            Frame(entity, to.x, to.y, false, true);
            Frame(entity, to.x, to.y, false, false);
        }
    };
}

TEST_CASE_METHOD(Fixture, "Cameras, lights and colliders have gizmos, from their plugins", "[editor][gizmos]")
{
    std::vector<std::string> ids;
    for (const GizmoType& type : Types)
        ids.push_back(type.Type->Id);

    std::ranges::sort(ids);
    CHECK(ids == std::vector<std::string>{ "camera", "collider", "light", "trigger" });
}

TEST_CASE_METHOD(Fixture, "Shapes are of the selection and what is under it, or of all, and icons of all", "[editor][gizmos]")
{
    const Entity body = World.CreateEntity("Body");
    const Entity part = World.CreateEntity("Part", body);
    part.Emplace<ColliderComponent>();
    const Entity other = World.CreateEntity("Other");
    other.Emplace<ColliderComponent>();
    const Entity lamp = World.CreateEntity("Lamp");
    lamp.Emplace<LightComponent>();

    Collect(body);
    CHECK(HasLinesOf(part));
    CHECK_FALSE(HasLinesOf(other));
    CHECK_FALSE(HasLinesOf(lamp));
    REQUIRE(List.Icons.size() == 1);
    CHECK(List.Icons[0].Entity == lamp.GetRaw());

    Settings.Types["collider"].Shapes = GizmoShapes::All;
    Collect({});
    CHECK(HasLinesOf(part));
    CHECK(HasLinesOf(other));

    Settings.Types["collider"].Shapes = GizmoShapes::Off;
    Settings.Types["light"].Icon = false;
    Collect(body);
    CHECK(List.Lines.empty());
    CHECK(List.Icons.empty());

    Settings = {};
    Settings.Show = false;
    Collect(body);
    CHECK(List.Lines.empty());
    CHECK(List.Icons.empty());
}

TEST_CASE_METHOD(Fixture, "What is inactive or looked through draws no gizmo", "[editor][gizmos]")
{
    const Entity camera = World.CreateEntity("Camera");
    camera.Emplace<CameraComponent>();

    Collect(camera, camera);
    CHECK(List.Lines.empty());
    CHECK(List.Icons.empty());

    camera.Emplace<InactiveComponent>();
    Collect(camera);
    CHECK(List.Lines.empty());
    CHECK(List.Icons.empty());
}

TEST_CASE_METHOD(Fixture, "A collider is drawn where physics has it, also on a scaled entity", "[editor][gizmos]")
{
    const Entity box = World.CreateEntity("Box");
    box.Patch<TransformComponent>([](TransformComponent& transform) { transform.Scale = glm::vec3(2.0f, 3.0f, 1.0f); });
    box.Emplace<ColliderComponent>(ColliderComponent{ .Shape = { .Center = { 1.0f, 0.0f, 0.0f } } });

    Collect(box);
    REQUIRE_FALSE(List.Lines.empty());

    glm::vec3 least(1000.0f), most(-1000.0f);
    for (const GizmoList::Line& line : List.Lines)
    {
        least = glm::min(least, glm::min(line.From, line.To));
        most = glm::max(most, glm::max(line.From, line.To));
    }

    CHECK(least.x == Approx(1.0f));
    CHECK(most.x == Approx(3.0f));
    CHECK(least.y == Approx(-1.5f));
    CHECK(most.y == Approx(1.5f));

    // Only what has no icon is clicked by its lines
    CHECK(List.Lines[0].Clickable);
}

TEST_CASE_METHOD(Fixture, "A trigger is drawn and dragged as a collider is, in a color of its own", "[editor][gizmos]")
{
    const Entity zone = World.CreateEntity("Zone");
    zone.Emplace<TriggerComponent>(TriggerComponent{ .Shape = { .Size = glm::vec3(2.0f) } });
    const Entity box = World.CreateEntity("Box");
    box.Emplace<ColliderComponent>();

    Collect(box);
    REQUIRE_FALSE(List.Lines.empty());
    const ui::Color solid = List.Lines.front().Color;

    Collect(zone);
    REQUIRE_FALSE(List.Lines.empty());
    CHECK(List.Lines.front().Color.R != solid.R);

    Frame(zone, 1.0f, 0.0f, false, false);
    Frame(zone, 1.0f, 0.0f, true, true);
    Frame(zone, 3.0f, 0.0f, false, true);
    CHECK(zone.Get<TriggerComponent>().Shape.Size.x == Approx(4.0f));
    CHECK(zone.Get<TriggerComponent>().Shape.Center.x == Approx(1.0f));
    Frame(zone, 3.0f, 0.0f, false, false);
}

TEST_CASE_METHOD(Fixture, "Dragging a box's side keeps the opposite one", "[editor][gizmos]")
{
    const Entity box = World.CreateEntity("Box");
    box.Emplace<ColliderComponent>(ColliderComponent{ .Shape = { .Size = glm::vec3(2.0f) } });

    Frame(box, 1.0f, 0.0f, false, false);
    CHECK(State.IsHot());

    Frame(box, 1.0f, 0.0f, true, true);
    CHECK(State.IsDragging());

    // Twice, as the handle's origin moves with the center
    Frame(box, 3.0f, 0.0f, false, true);
    CHECK(box.Get<ColliderComponent>().Shape.Size.x == Approx(4.0f));
    CHECK(box.Get<ColliderComponent>().Shape.Center.x == Approx(1.0f));

    Frame(box, 4.0f, 0.0f, false, true);
    CHECK(box.Get<ColliderComponent>().Shape.Size.x == Approx(5.0f));
    CHECK(box.Get<ColliderComponent>().Shape.Center.x == Approx(1.5f));
    CHECK(box.Get<ColliderComponent>().Shape.Size.y == Approx(2.0f));

    Frame(box, 4.0f, 0.0f, false, false);
    CHECK_FALSE(State.IsDragging());
}

TEST_CASE_METHOD(Fixture, "A box side of a scaled entity goes where the mouse does", "[editor][gizmos]")
{
    const Entity box = World.CreateEntity("Box");
    box.Patch<TransformComponent>([](TransformComponent& transform) { transform.Scale = glm::vec3(2.0f); });
    box.Emplace<ColliderComponent>();

    // The sides are at 1, and the scale makes a unit of size two
    Drag(box, { -1.0f, 0.0f }, { -3.0f, 0.0f });

    CHECK(box.Get<ColliderComponent>().Shape.Size.x == Approx(2.0f));
    CHECK(box.Get<ColliderComponent>().Shape.Center.x == Approx(-0.5f));
}

TEST_CASE_METHOD(Fixture, "A spot light's outer angle is dragged, and the inner one follows it down", "[editor][gizmos]")
{
    const Entity spot = World.CreateEntity("Spot");
    spot.Emplace<LightComponent>(LightComponent{ .Type = LightType::Spot, .Range = 4.0f, .InnerConeDegrees = 30.0f, .OuterConeDegrees = 45.0f });

    Drag(spot, { 4.0f, 0.0f }, { 1.0f, 0.0f });

    CHECK(spot.Get<LightComponent>().OuterConeDegrees == 14.036f); // atan(0.25), as a drag rounds it
    CHECK(spot.Get<LightComponent>().InnerConeDegrees == spot.Get<LightComponent>().OuterConeDegrees);
    CHECK(spot.Get<LightComponent>().Range == 4.0f);
}

TEST_CASE_METHOD(Fixture, "A spot light's inner angle is dragged on the diagonals, up to the outer one", "[editor][gizmos]")
{
    const Entity spot = World.CreateEntity("Spot");
    spot.Emplace<LightComponent>(LightComponent{ .Type = LightType::Spot, .Range = 4.0f, .InnerConeDegrees = 20.0f, .OuterConeDegrees = 45.0f });

    // The point of a diagonal that far from the axis
    const auto diagonal = [](float radius) { return glm::vec2(radius / std::sqrt(2.0f)); };
    const float inner = 4.0f * std::tan(glm::radians(20.0f));

    Drag(spot, diagonal(inner), diagonal(2.0f));
    CHECK(spot.Get<LightComponent>().InnerConeDegrees == Approx(glm::degrees(std::atan(0.5f))));
    CHECK(spot.Get<LightComponent>().OuterConeDegrees == 45.0f);

    Drag(spot, diagonal(2.0f), diagonal(6.0f));
    CHECK(spot.Get<LightComponent>().InnerConeDegrees == 45.0f);
    CHECK(spot.Get<LightComponent>().OuterConeDegrees == 45.0f);

    // Dragged onto the axis, it stops short of it, so its handles can still be grabbed
    Drag(spot, diagonal(4.0f), diagonal(0.0f));
    CHECK(spot.Get<LightComponent>().InnerConeDegrees == Approx(glm::degrees(std::atan(0.15f))));
}

TEST_CASE_METHOD(Fixture, "A sphere's outline is where the lines of sight touch it", "[editor][gizmos]")
{
    const Entity ball = World.CreateEntity("Ball");
    ball.Patch<TransformComponent>([](TransformComponent& transform)
    {
        transform.Position = { 1.0f, 2.0f, 0.0f };
        transform.Rotation = glm::angleAxis(1.0f, glm::normalize(glm::vec3(1.0f, 2.0f, 3.0f)));
    });
    ball.Emplace<ColliderComponent>(ColliderComponent{ .Shape = { .Type = ColliderShape::Sphere, .Radius = 2.0f } });

    const glm::vec3 center(1.0f, 2.0f, 0.0f);
    const glm::vec3 eye(0.0f, 0.0f, 10.0f);
    const CameraView perspective{ kView.View, glm::perspectiveRH_ZO(1.0f, 1.0f, 0.1f, 100.0f), eye };

    // What follows the three circles of 48 lines that the sphere has from every side
    const auto outlineSeenWith = [&](const CameraView& view)
    {
        CollectGizmos(List, Edges, World, Types, Settings, { ball, {}, 1.0f, view });
        REQUIRE(List.Lines.size() >= 3 * 48);
        return std::vector<GizmoList::Line>(List.Lines.begin() + 3 * 48, List.Lines.end());
    };

    const auto seen = outlineSeenWith(perspective);
    REQUIRE(seen.size() == 48);

    for (const GizmoList::Line& line : seen)
    {
        CHECK(glm::distance(line.From, center) == Approx(2.0f));
        CHECK(glm::dot(line.From - center, line.From - eye) == Approx(0.0f).margin(1e-3));
        CHECK(line.Clickable);
    }

    const auto flat = outlineSeenWith(kView);
    REQUIRE(flat.size() == 48);

    for (const GizmoList::Line& line : flat)
    {
        CHECK(glm::distance(line.From, center) == Approx(2.0f));
        CHECK(line.From.z == Approx(0.0f).margin(1e-4));
    }

    const CameraView inside{ glm::lookAt(center, glm::vec3(0.0f), glm::vec3(0.0f, 1.0f, 0.0f)), perspective.Projection, center };
    CHECK(outlineSeenWith(inside).empty());
}

TEST_CASE_METHOD(Fixture, "A point light's range is dragged, unless its shapes are off or it is inside an instance", "[editor][gizmos]")
{
    const Entity lamp = World.CreateEntity("Lamp");
    lamp.Emplace<LightComponent>(LightComponent{ .Range = 2.0f });

    Settings.Types["light"].Shapes = GizmoShapes::Off;
    Drag(lamp, { 2.0f, 0.0f }, { 3.0f, 0.0f });
    CHECK(Marks.empty());
    CHECK(lamp.Get<LightComponent>().Range == 2.0f);

    Settings = {};
    Drag(lamp, { 2.0f, 0.0f }, { 3.0f, 0.0f });
    CHECK(lamp.Get<LightComponent>().Range == Approx(3.0f));
}

TEST_CASE_METHOD(Fixture, "A press and release on a handle changes nothing, and a drag back to the start gives the start",
                 "[editor][gizmos]")
{
    const Entity spot = World.CreateEntity("Spot");
    spot.Emplace<LightComponent>(LightComponent{ .Type = LightType::Spot, .Range = 4.0f, .InnerConeDegrees = 20.0f, .OuterConeDegrees = 30.0f });
    const float rim = 4.0f * std::tan(glm::radians(30.0f));

    Frame(spot, rim, 0.0f, false, false);
    CHECK_FALSE(Frame(spot, rim, 0.0f, true, true));
    CHECK(State.IsDragging());
    CHECK_FALSE(Frame(spot, rim, 0.0f, false, true));
    CHECK_FALSE(Frame(spot, rim, 0.0f, false, false));
    CHECK(spot.Get<LightComponent>().OuterConeDegrees == 30.0f);

    Frame(spot, rim, 0.0f, false, false);
    Frame(spot, rim, 0.0f, true, true);
    CHECK(Frame(spot, 1.0f, 0.0f, false, true));
    CHECK(Frame(spot, rim, 0.0f, false, true));
    CHECK(spot.Get<LightComponent>().OuterConeDegrees == Approx(30.0f));
}

TEST_CASE_METHOD(Fixture, "A handle on a side that faces away is faint until the mouse is on it", "[editor][gizmos]")
{
    const Entity box = World.CreateEntity("Box");
    box.Emplace<ColliderComponent>(ColliderComponent{ .Shape = { .Size = glm::vec3(2.0f) } });

    // Two for each axis, the positive one first. The camera looks down -Z, so the last is on the far side.
    Frame(box, 3.0f, 3.0f, false, false);
    REQUIRE(Marks.size() == 6);

    for (size_t mark = 0; mark < 5; ++mark)
        CHECK(Marks[mark].Color.A == 1.0f);

    CHECK(Marks[5].Color.A < 0.5f);
}

TEST_CASE_METHOD(Fixture, "Each type of light has its own icon", "[editor][gizmos]")
{
    const Entity light = World.CreateEntity("Light");
    light.Emplace<LightComponent>();

    for (const auto& [type, shape] : { std::pair{ LightType::Directional, GizmoIconShape::Sun },
                                       std::pair{ LightType::Point, GizmoIconShape::Bulb },
                                       std::pair{ LightType::Spot, GizmoIconShape::Spotlight } })
    {
        light.Patch<LightComponent>([&](LightComponent& component) { component.Type = type; });
        Collect({});

        REQUIRE(List.Icons.size() == 1);
        CHECK(List.Icons[0].Look.Shape == shape);
    }
}

TEST_CASE("A click finds the icon in front, and a clickable line near the mouse", "[editor][gizmos]")
{
    Scene world;
    const entt::entity near = world.CreateEntity("Near").GetRaw();
    const entt::entity far = world.CreateEntity("Far").GetRaw();
    const glm::mat4 viewProj = kView.GetViewProj();
    const GizmoIcon icon{ GizmoIconShape::Sun, {} };

    GizmoList list;
    list.Icons.push_back({ { 0.0f, 0.0f, -2.0f }, icon, far });
    list.Icons.push_back({ { 0.0f, 0.0f, 2.0f }, icon, near });

    CHECK(gizmo_picking::Icon(list, viewProj, kPicture, OnScreen(0.2f, 0.0f), 14.0f) == near);
    CHECK((gizmo_picking::Icon(list, viewProj, kPicture, OnScreen(2.0f, 0.0f), 14.0f) == entt::null));

    list.Lines.push_back({ { -1.0f, 1.0f, 0.0f }, { 1.0f, 1.0f, 0.0f }, {}, near, true });
    list.Lines.push_back({ { -1.0f, -1.0f, 0.0f }, { 1.0f, -1.0f, 0.0f }, {}, far, false });

    const auto outline = gizmo_picking::Outline(list, viewProj, kPicture, OnScreen(0.5f, 1.1f), 4.0f);
    REQUIRE(outline);
    CHECK(outline->Entity == near);
    CHECK(outline->Point.x == Approx(0.5f));
    CHECK(outline->Point.y == Approx(1.0f));

    CHECK_FALSE(gizmo_picking::Outline(list, viewProj, kPicture, OnScreen(0.5f, -1.0f), 4.0f));
    CHECK_FALSE(gizmo_picking::Outline(list, viewProj, kPicture, OnScreen(0.5f, 1.5f), 4.0f));
}

TEST_CASE("Gizmos become triangles, without what is behind the camera", "[editor][gizmos]")
{
    GizmoList list;
    GizmoGeometry geometry;

    list.Lines.push_back({ { 0.0f, 0.0f, 20.0f }, { 1.0f, 0.0f, 20.0f }, {}, entt::null, false });
    BuildGizmoGeometry(geometry, list, kView, { 200, 200 }, 1.0f);
    CHECK(geometry.Indices.empty());

    list.Lines.push_back({ { -1.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, {}, entt::null, false });
    BuildGizmoGeometry(geometry, list, kView, { 200, 200 }, 1.0f);
    CHECK(geometry.Indices.size() == 18);
    CHECK(geometry.Vertices.size() == geometry.Indices.size());
}
