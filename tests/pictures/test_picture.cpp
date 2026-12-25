#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <vector>

#include "pictures/picture.hpp"

using crimson::pictures::Picture;

TEST_CASE("A read back texture is turned upright and made opaque", "[pictures]")
{
    // Three rows of one pixel, each with its own color
    Picture picture{ .Size = { 1, 3 } };
    for (const int value : { 1, 2, 3, 0, 4, 5, 6, 100, 7, 8, 9, 255 })
        picture.Pixels.push_back(static_cast<std::byte>(value));

    crimson::pictures::TurnUpright(picture);

    std::vector<int> pixels;
    for (const std::byte byte : picture.Pixels)
        pixels.push_back(std::to_integer<int>(byte));

    CHECK(pixels == std::vector{ 7, 8, 9, 255, 4, 5, 6, 255, 1, 2, 3, 255 });
}
