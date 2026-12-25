#pragma once
#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <vector>

#include <glm/vec2.hpp>

namespace crimson::pictures
{
    // RGBA8, four bytes a pixel
    struct Picture
    {
        glm::uvec2 Size{};
        std::vector<std::byte> Pixels;
    };

    // A part of a picture, from its top left
    struct Area
    {
        glm::uvec2 Position;
        glm::uvec2 Size;
    };

    // A texture as it is read back has its bottom row first, and alpha that says how things were blended
    inline void TurnUpright(Picture& picture)
    {
        const std::size_t row = std::size_t{ picture.Size.x } * 4;
        const std::span pixels(picture.Pixels);

        for (std::size_t top = 0; top < picture.Size.y / 2; ++top)
            std::ranges::swap_ranges(pixels.subspan(top * row, row), pixels.subspan((picture.Size.y - 1 - top) * row, row));

        for (std::size_t alpha = 3; alpha < pixels.size(); alpha += 4)
            pixels[alpha] = std::byte{ 255 };
    }

    // The whole picture, or the area of it. Throws when it can't.
    void SavePng(const Picture& picture, const std::filesystem::path& file, const std::optional<Area>& area);
}
