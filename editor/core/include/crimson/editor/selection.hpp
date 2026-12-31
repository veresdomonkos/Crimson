#pragma once
#include <crimson/scene/entity.hpp>
#include <crimson/reflection/asset_id.hpp>

namespace crimson::editor
{
    // The one thing that is selected in the editor: an entity of the open scene or an asset. Selecting one clears the other.
    class Selection
    {
    public:
        [[nodiscard]] ConstEntity GetEntity() const { return m_entity; }
        [[nodiscard]] AssetID GetAsset() const { return m_asset; }

        // An entity that was destroyed isn't selected any more
        [[nodiscard]] bool IsEmpty() const { return !m_entity && !m_asset; }

        void Select(ConstEntity entity)
        {
            m_entity = entity;
            m_asset = {};
        }

        void Select(AssetID asset)
        {
            m_entity = {};
            m_asset = asset;
        }

        void Clear() { *this = {}; }
    private:
        ConstEntity m_entity;
        AssetID m_asset;
    };
}
