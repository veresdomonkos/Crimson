#include "crimson/editor/panels/entity_look.hpp"

#include <crimson/scene/component_types.hpp>

#include "crimson/editor/panels/component_fields.hpp"
#include "crimson/editor/ui/icons.hpp"

namespace crimson::editor
{
    const char* EntityIcon(ConstEntity entity, const TypeRegistry& types)
    {
        if (entity.Has<SceneInstanceComponent>())
            return ui::icons::kSceneInstance;

        // The first component with an icon, in the order they were registered, which puts a light before a mesh
        for (const TypeInfo& type : Components(types))
        {
            if (type.InlineInFile)
                continue;

            if (const ConstAnyPtr component = entity.Find(type))
            {
                if (const char* icon = TypeIcon(type, component))
                    return icon;
            }
        }

        return ui::icons::kEntity;
    }

    std::string EntityPath(ConstEntity entity)
    {
        std::string path;

        for (ConstEntity above = entity.GetEntities()->GetEntity(entity.Get<RelationshipComponent>().Parent); above;
             above = above.GetEntities()->GetEntity(above.Get<RelationshipComponent>().Parent))
        {
            path = std::string(DisplayName(above)) + (path.empty() ? "" : " / ") + path;
        }

        return path;
    }

    std::string EntityLocation(ConstEntity entity)
    {
        const std::string path = EntityPath(entity);
        return path.empty() ? path : "in " + path;
    }
}
