#pragma once
#include <span>
#include <string_view>

#include <glm/vec2.hpp>

#include "pictures/stage.hpp"

namespace crimson::pictures
{
    // One picture: a window of a size, brought to what it shows
    struct Scenario
    {
        std::string_view Name; // of its file too
        glm::uvec2 Size;
        void (*Arrange)(Stage& stage);
        std::string_view Panel = {};         // the panel the picture is cut to, or all of the window
        std::string_view ExpectedError = {}; // part of the errors it logs on purpose
    };

    // Of projects that the program makes itself, which ctest runs
    [[nodiscard]] std::span<const Scenario> Scenarios();

    // The documentation's screenshots, of samples/Demo, which needs its Git LFS files
    [[nodiscard]] std::span<const Scenario> DocsScenarios();
}
