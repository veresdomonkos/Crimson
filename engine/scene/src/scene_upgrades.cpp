#include "scene_upgrades.hpp"

#include <algorithm>
#include <string>
#include <utility>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "crimson/reflection/entity_id.hpp"

namespace crimson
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

    void SceneRotationToQuaternion(Json& file)
    {
        if (const auto entities = file.find("entities"); entities != file.end())
            ConvertRotations(*entities);
    }

    // The id of the root an old file gets, which follows from the first entity's, for it to be the same each time the file is
    // read and wherever it is upgraded. The ids in instances of the scene follow from it, so how it is made never changes.
    static EntityID RootIdFor(const Json& entities)
    {
        static const AssetID kNamespace = AssetID::FromString("6f0c1b52-8f0e-4b57-9d5c-0a3f5d2e7c41");

        std::string first;
        if (entities.is_array() && !entities.empty() && entities[0].is_object())
        {
            if (const auto id = entities[0].find("id"); id != entities[0].end() && id->is_string())
                first = id->get<std::string>();
        }

        return { AssetID::FromName(kNamespace, first) };
    }

    void SceneEntitiesUnderRoot(Json& file)
    {
        Json entities = Json::array();

        if (const auto found = file.find("entities"); found != file.end())
        {
            entities = std::move(*found);
            file.erase(found);
        }

        Json& root = file["root"];
        root["id"] = RootIdFor(entities).ToString();

        // One that is no list is refused when it is read
        if (!entities.is_array() || !entities.empty())
            root["children"] = std::move(entities);
    }
}
