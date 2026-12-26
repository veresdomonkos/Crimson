#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstring>
#include <memory>

#include <imgui.h>

#include "crimson/editor/ui/layout.hpp"

#include "theme_style.hpp"

#include "support/imgui_context.hpp"

using namespace crimson::editor::ui;

TEST_CASE("A section in a window that skips its items is closed and leaves nothing open", "[section]")
{
    const crimson::tests::ImGuiContextGuard context;
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(400.0f, 300.0f);
    io.DeltaTime = 1.0f / 60.0f;
    theme::Apply();

    ImGui::NewFrame();
    ImGui::SetNextWindowSize(ImVec2(200.0f, 200.0f));
    ImGui::SetNextWindowCollapsed(true);
    REQUIRE_FALSE(ImGui::Begin("Collapsed"));

    // Over memory that isn't zero, as the stack isn't either
    alignas(Section) std::byte memory[sizeof(Section)];
    std::memset(memory, 1, sizeof(memory));

    Section* section = std::construct_at(reinterpret_cast<Section*>(memory), "Section");
    CHECK_FALSE(*section);

    // ImGui asserts if it closes what it never opened
    std::destroy_at(section);

    ImGui::End();
    ImGui::EndFrame();
}
