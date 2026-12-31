#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

#include <entt/entt.hpp>
#include <imgui.h>
#include <imgui_internal.h>

#include <crimson/reflection/asset_id.hpp>

#include "crimson/editor/ui/drag_drop.hpp"
#include "crimson/editor/ui/widgets.hpp"
#include "drag_label.hpp"
#include "support/imgui_context.hpp"

using namespace crimson;
namespace drag_drop = crimson::editor::ui::drag_drop;

namespace
{
    constexpr ImVec2 kSourceCentre(60.0f, 25.0f);
    constexpr ImVec2 kTargetCentre(60.0f, 75.0f);

    // A source and a target button in a window that doesn't move, so a drag between them is a drag of the editor
    template <typename T>
    struct DragRig
    {
        crimson::tests::ImGuiContextGuard Context;
        T Value;
        std::function<bool(const T&)> Accepts = [](const T&) { return true; };
        std::vector<std::optional<T>> Drops;
        bool Disabled = false; // the target

        // The target is an area of the window that asks for itself, over where the button is
        bool Area = false;

        explicit DragRig(const T& value) : Value(value)
        {
            ImGuiIO& io = ImGui::GetIO();
            io.DisplaySize = ImVec2(400.0f, 300.0f);
            io.DeltaTime = 1.0f / 60.0f;
        }

        void Frame()
        {
            ImGui::NewFrame();
            drag_drop::CancelOnEscape(); // as the host does
            ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
            ImGui::SetNextWindowSize(ImVec2(300.0f, 200.0f));
            ImGui::Begin("Rig", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);

            ImGui::SetCursorPos(ImVec2(10.0f, 10.0f));
            ImGui::Button("Source", ImVec2(100.0f, 30.0f));
            drag_drop::Source("TEST", Value, "label");
            crimson::editor::ui::Tooltip("About the source");

            ImGui::BeginDisabled(Disabled);
            ImGui::SetCursorPos(ImVec2(10.0f, 60.0f));
            ImGui::Button("Target", ImVec2(100.0f, 30.0f));

            if (Area)
                Drops.push_back(drag_drop::AcceptArea<T>("TEST", { glm::vec2(10.0f, 60.0f), glm::vec2(110.0f, 90.0f) }, [this](const T& value) { return Accepts(value); }));
            else
                Drops.push_back(drag_drop::Accept<T>("TEST", [this](const T& value) { return Accepts(value); }));

            ImGui::EndDisabled();
            ImGui::End();
            ImGui::EndFrame();
        }

        void MoveMouse(const ImVec2& position)
        {
            ImGui::GetIO().AddMousePosEvent(position.x, position.y);
        }

        void Press() { ImGui::GetIO().AddMouseButtonEvent(0, true); }
        void Release() { ImGui::GetIO().AddMouseButtonEvent(0, false); }

        // Holds the source, carries it over the target, and stops short of letting go
        void DragOverTarget(const ImVec2& target = kTargetCentre)
        {
            MoveMouse(kSourceCentre);
            Frame();
            Frame();
            Press();
            Frame();

            for (int step = 1; step <= 10; ++step)
            {
                const float t = static_cast<float>(step) / 10.0f;
                MoveMouse(ImVec2(kSourceCentre.x + (target.x - kSourceCentre.x) * t, kSourceCentre.y + (target.y - kSourceCentre.y) * t));
                Frame();
            }
        }

        void Drop()
        {
            Release();
            Frame();
            Frame();
            Frame();
        }

        [[nodiscard]] std::vector<T> Delivered(std::size_t from = 0) const
        {
            std::vector<T> delivered;
            for (std::size_t i = from; i < Drops.size(); ++i)
            {
                if (Drops[i])
                    delivered.push_back(*Drops[i]);
            }
            return delivered;
        }
    };
}

TEST_CASE("A drop gives what was dragged", "[editor][drag drop]")
{
    SECTION("an entity")
    {
        const entt::entity entity{ 5 };
        DragRig<entt::entity> rig(entity);

        rig.DragOverTarget();
        rig.Drop();

        const std::vector<entt::entity> delivered = rig.Delivered();
        REQUIRE(delivered.size() == 1);
        CHECK(delivered[0] == entity);
    }

    SECTION("an asset")
    {
        const AssetID id = AssetID::Generate();
        DragRig<AssetID> rig(id);

        rig.DragOverTarget();
        rig.Drop();

        const std::vector<AssetID> delivered = rig.Delivered();
        REQUIRE(delivered.size() == 1);
        CHECK(delivered[0] == id);
    }
}

TEST_CASE("A drop the predicate refuses gives nothing", "[editor][drag drop]")
{
    const entt::entity entity{ 5 };
    DragRig<entt::entity> rig(entity);

    std::vector<entt::entity> seen;
    rig.Accepts = [&seen](const entt::entity& value)
    {
        seen.push_back(value);
        return false;
    };

    rig.DragOverTarget();
    rig.Drop();

    CHECK(rig.Delivered().empty());
    REQUIRE_FALSE(seen.empty());
    for (const entt::entity value : seen)
        CHECK(value == entity);
}

TEST_CASE("Nothing can be dropped on what is disabled", "[editor][drag drop]")
{
    DragRig<entt::entity> rig(entt::entity{ 5 });
    rig.Disabled = true;

    SECTION("An item") {}
    SECTION("An area") { rig.Area = true; }

    rig.DragOverTarget();
    rig.Drop();

    CHECK(rig.Delivered().empty());
}

TEST_CASE("Nothing is dropped before the mouse is released", "[editor][drag drop]")
{
    DragRig<entt::entity> rig(entt::entity{ 5 });

    rig.DragOverTarget();
    rig.Frame();

    CHECK(rig.Delivered().empty());
}

TEST_CASE("What decides for itself is asked while the mouse is over its area", "[editor][drag drop]")
{
    DragRig<entt::entity> rig(entt::entity{ 5 });
    rig.Area = true;

    SECTION("It is dropped where it was taken")
    {
        rig.DragOverTarget();
        rig.Drop();

        CHECK(rig.Delivered() == std::vector{ entt::entity{ 5 } });
    }

    SECTION("What it doesn't take isn't dropped")
    {
        rig.Accepts = [](const entt::entity&) { return false; };
        rig.DragOverTarget();
        rig.Drop();

        CHECK(rig.Delivered().empty());
    }

    SECTION("Outside of the area it isn't asked")
    {
        int asked = 0;
        rig.Accepts = [&asked](const entt::entity&) { ++asked; return true; };
        rig.DragOverTarget(ImVec2(250.0f, 150.0f));
        rig.Drop();

        CHECK(asked == 0);
        CHECK(rig.Delivered().empty());
    }
}

TEST_CASE("Escape lets go of what is dragged, and nothing is dropped", "[editor][drag drop]")
{
    DragRig<entt::entity> rig(entt::entity{ 5 });

    SECTION("On an item") {}
    SECTION("On an area") { rig.Area = true; }

    rig.DragOverTarget();
    ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, true);
    rig.Frame();
    ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, false);
    rig.Frame();
    rig.Drop();

    CHECK(rig.Delivered().empty());
}

TEST_CASE("No tooltip shows while something is dragged", "[editor][drag drop]")
{
    DragRig<entt::entity> rig(entt::entity{ 5 });

    const auto shows = []
    {
        return std::ranges::any_of(ImGui::GetCurrentContext()->Windows,
            [](const ImGuiWindow* window) { return (window->Flags & ImGuiWindowFlags_Tooltip) && window->Active; });
    };

    // Long enough for the delay of a tooltip
    const auto rest = [&]
    {
        for (int frame = 0; frame < 60; ++frame)
            rig.Frame();
    };

    rig.MoveMouse(kSourceCentre);
    rest();
    REQUIRE(shows());

    // Carried a little, and still over the source
    rig.Press();
    rig.Frame();
    rig.MoveMouse(ImVec2(kSourceCentre.x + 20.0f, kSourceCentre.y));
    rest();
    CHECK_FALSE(shows());
}
