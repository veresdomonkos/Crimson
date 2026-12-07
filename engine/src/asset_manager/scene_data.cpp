#include "crimson/asset_manager/scene_data.hpp"

#include <algorithm>
#include <unordered_map>

namespace crimson
{
    bool SceneNode::operator==(const SceneNode&) const = default;

    const SceneComponent* SceneNode::FindComponent(std::string_view type) const
    {
        const auto found = std::ranges::find(Components, type, &SceneComponent::Type);
        return found != Components.end() ? &*found : nullptr;
    }

    static void GiveNodeIds(SceneNode& node, std::unordered_map<AssetID, AssetID>& renamed)
    {
        const AssetID id = AssetID::Generate();
        renamed.emplace(node.Id, id);
        node.Id = id;

        for (SceneNode& child : node.Children)
            GiveNodeIds(child, renamed);
    }

    namespace scene_data
    {
        void GiveNewIds(SceneData& data)
        {
            std::unordered_map<AssetID, AssetID> renamed;

            for (SceneNode& root : data.Roots)
                GiveNodeIds(root, renamed);

            if (const auto camera = renamed.find(data.Settings.MainCamera); camera != renamed.end())
                data.Settings.MainCamera = camera->second;
        }
    }
}
