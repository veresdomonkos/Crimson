#include "scene_upgrades.hpp"

#include <algorithm>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace crimson::scene_upgrades
{
    static bool StartsWithThreeNumbers(const Json& json)
    {
        return json.is_array() && json.size() >= 3 && std::all_of(json.begin(), json.begin() + 3, [](const Json& element) { return element.is_number(); });
    }

    // Of the entities and what is under them
    static void ConvertRotations(Json& entities)
    {
        if (!entities.is_array())
            return;

        for (Json& entity : entities)
        {
            if (!entity.is_object())
                continue;

            if (const auto rotation = entity.find("rotation"); rotation != entity.end() && StartsWithThreeNumbers(*rotation))
            {
                const glm::vec3 degrees((*rotation)[0].get<float>(), (*rotation)[1].get<float>(), (*rotation)[2].get<float>());

                // As the transform made its matrix from the angles then, for the entity to be exactly where it was
                const glm::quat converted(glm::radians(degrees));
                *rotation = { ShortNumber(converted.x), ShortNumber(converted.y), ShortNumber(converted.z), ShortNumber(converted.w) };
            }

            if (const auto children = entity.find("children"); children != entity.end())
                ConvertRotations(*children);
        }
    }

    void RotationToQuaternion(Json& file)
    {
        if (const auto entities = file.find("entities"); entities != file.end())
            ConvertRotations(*entities);
    }
}
