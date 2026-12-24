#pragma once
#include <vector>

#include <crimson/scene/entity.hpp>
#include <crimson/scene/scene.hpp>

#include "crimson/editor/scene_editor.hpp"

namespace crimson::editor
{
    // A scene the editor can show: what is in it, and the one way to change that
    struct EditorScene
    {
        EditorScene(EditHistory& history, AssetManager& assets, Selection& selection) : Editor(Content, history, assets, selection) {}

        // Where new entities go: the scene's root, or what stands for it in a running scene, whose own root is the engine's.
        // The game can have destroyed that, and then it is the engine's.
        [[nodiscard]] ConstEntity Top() const
        {
            const ConstEntity top = Content.FindEntity(TopId);
            return top ? top : Content.GetRoot();
        }

        // What the Hierarchy and the entity picker start from: the root, or what is under it where it is the engine's
        [[nodiscard]] std::vector<ConstEntity> Listed() const
        {
            const ConstEntity root = Content.GetRoot();
            if (!TopId)
                return { root };

            std::vector<ConstEntity> listed;
            for (const entt::entity child : root.Get<RelationshipComponent>().Children)
                listed.push_back(Content.GetEntity(child));

            return listed;
        }

        Scene Content;
        SceneEditor Editor;
        EntityID TopId; // empty where the top is the root
    };
}
