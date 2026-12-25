#include "pictures/picture.hpp"

#include <format>
#include <memory>
#include <stdexcept>

#include <SDL3/SDL.h>
#include <glm/vector_relational.hpp>

namespace crimson::pictures
{
    void SavePng(const Picture& picture, const std::filesystem::path& file, const std::optional<Area>& area)
    {
        const Area part = area.value_or(Area{ {}, picture.Size });
        if (glm::any(glm::greaterThan(part.Position + part.Size, picture.Size)))
            throw std::runtime_error("The area to save isn't inside the picture");

        const int pitch = static_cast<int>(picture.Size.x * 4);
        const std::size_t first = (std::size_t{ part.Position.y } * picture.Size.x + part.Position.x) * 4;

        // SDL only reads from it, though it takes it as if it might write
        const std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> surface(
            SDL_CreateSurfaceFrom(static_cast<int>(part.Size.x), static_cast<int>(part.Size.y), SDL_PIXELFORMAT_RGBA32,
                                  const_cast<std::byte*>(picture.Pixels.data() + first), pitch),
            SDL_DestroySurface);

        const std::u8string path = file.u8string();
        if (!surface || !SDL_SavePNG(surface.get(), reinterpret_cast<const char*>(path.c_str())))
            throw std::runtime_error(std::format("Can't write {}: {}", file.string(), SDL_GetError()));
    }
}
