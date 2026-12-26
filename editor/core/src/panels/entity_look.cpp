#include "crimson/editor/panels/entity_look.hpp"

#include <filesystem>
#include <utility>

#include <crimson/scene/component_types.hpp>
#include <crimson/scene/components.hpp>

#include "crimson/editor/panels/component_fields.hpp"
#include "crimson/editor/project_session.hpp"

namespace crimson::editor
{
    KindLook EntityLook(const ProjectSession& session, ConstEntity entity)
    {
        const EntityKind kind = entity == session.GetTop() ? EntityKind::Scene : KindOf(entity);
        KindLook look = LookOf(kind);

        if (kind == EntityKind::Light)
        {
            const ConstAnyPtr light = entity.Find(TypeOf<LightComponent>());
            if (const char* icon = TypeIcon(TypeOf<LightComponent>(), light))
                look.Icon = icon;
        }

        return look;
    }

    static std::string NameOr(ConstEntity entity, std::string whenNone)
    {
        const auto* name = entity.TryGet<NameComponent>();
        return name ? name->Name : std::move(whenNone);
    }

    std::string NameWhenNone(const ProjectSession& session, ConstEntity entity)
    {
        if (entity == session.GetTop())
        {
            if (const AssetInfo* info = session.GetAssets().Database().GetInfo(session.GetSceneAsset()))
                return std::filesystem::path(info->Path).stem().string();
        }

        return "Unnamed";
    }

    std::string EntityName(const ProjectSession& session, ConstEntity entity)
    {
        return NameOr(entity, NameWhenNone(session, entity));
    }

    std::string EntityPath(const ProjectSession& session, ConstEntity entity)
    {
        const SceneEntities& entities = *entity.GetEntities();
        const auto parentOf = [&](ConstEntity of) { return entities.GetEntity(of.Get<RelationshipComponent>().Parent); };

        std::string path;

        for (ConstEntity above = parentOf(entity); above && above != session.GetTop() && above != entities.GetRoot(); above = parentOf(above))
            path = NameOr(above, "Unnamed") + (path.empty() ? "" : " / ") + path;

        return path;
    }

    std::string EntityLocation(const ProjectSession& session, ConstEntity entity)
    {
        const std::string path = EntityPath(session, entity);
        return path.empty() ? path : "in " + path;
    }
}
