#pragma once
#include <unordered_map>
#include <utility>

#include <entt/core/any.hpp>

#include "crimson/asset_manager/asset_id.hpp"

namespace crimson
{
    // The assets of one type, found by id. The manager keeps one for each type that is registered, made by the type's own
    // registration, so a type that is only data, like a script's, can keep them its own way. Only here is a type erased.
    class IAssetStore
    {
    public:
        virtual ~IAssetStore() = default;

        [[nodiscard]] virtual AssetType Type() const = 0;
        [[nodiscard]] virtual bool Contains(AssetID id) const = 0;

        // A reference to the asset, which is empty if there is none
        [[nodiscard]] virtual entt::any Find(AssetID id) = 0;
        [[nodiscard]] virtual entt::any Find(AssetID id) const = 0;

        // Takes the value, which is false and nothing taken if it is of another type
        virtual bool Insert(AssetID id, entt::any&& value) = 0;
        virtual bool Erase(AssetID id) = 0;
    };

    // The store of a C++ type, which code that knows the type uses through Get and Set
    template <typename T>
    class AssetStore final : public IAssetStore
    {
    public:
        [[nodiscard]] AssetType Type() const override { return AssetType::Of<T>(); }
        [[nodiscard]] bool Contains(AssetID id) const override { return m_assets.contains(id); }

        [[nodiscard]] entt::any Find(AssetID id) override
        {
            T* asset = Get(id);
            return asset ? entt::forward_as_any(*asset) : entt::any{};
        }

        [[nodiscard]] entt::any Find(AssetID id) const override
        {
            const T* asset = Get(id);
            return asset ? entt::forward_as_any(*asset) : entt::any{};
        }

        bool Insert(AssetID id, entt::any&& value) override
        {
            T* typed = entt::any_cast<T>(&value);
            if (!typed)
                return false;

            Set(id, std::move(*typed));
            return true;
        }

        bool Erase(AssetID id) override { return m_assets.erase(id) != 0; }

        [[nodiscard]] T* Get(AssetID id)
        {
            const auto found = m_assets.find(id);
            return found != m_assets.end() ? &found->second : nullptr;
        }

        [[nodiscard]] const T* Get(AssetID id) const
        {
            const auto found = m_assets.find(id);
            return found != m_assets.end() ? &found->second : nullptr;
        }

        void Set(AssetID id, T value) { m_assets.insert_or_assign(id, std::move(value)); }
    private:
        std::unordered_map<AssetID, T> m_assets;
    };
}
