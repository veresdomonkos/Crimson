#pragma once
#include <functional>
#include <unordered_map>
#include <utility>

#include "crimson/assets/asset_id.hpp"
#include "crimson/core/log.hpp"
#include "crimson/types/any_value.hpp"

namespace crimson
{
    // The assets of one type, found by id. The manager keeps one for each type that is registered, made by the type's own
    // facet, so a type that is only data, like a script's, can keep them its own way. Only here is a type erased.
    class IAssetStore
    {
    public:
        virtual ~IAssetStore() = default;

        [[nodiscard]] virtual const TypeInfo& Type() const = 0;
        [[nodiscard]] virtual bool Contains(AssetID id) const = 0;

        // The asset, which is empty if there is none
        [[nodiscard]] virtual ConstAnyPtr Find(AssetID id) const = 0;

        // Changes the asset through a pointer that lasts for the call, if there is one
        virtual void Patch(AssetID id, const std::function<void(MutAnyPtr asset)>& change) = 0;

        // Takes the value, which is logged and refused, with nothing taken, if it is of another type
        virtual bool Insert(AssetID id, AnyValue&& value) = 0;
        virtual bool Erase(AssetID id) = 0;
    };

    // The store of a C++ type, which code that knows the type uses through Get and Set
    template <typename T>
    class AssetStore final : public IAssetStore
    {
    public:
        [[nodiscard]] const TypeInfo& Type() const override { return TypeOf<T>(); }
        [[nodiscard]] bool Contains(AssetID id) const override { return m_assets.contains(id); }

        [[nodiscard]] ConstAnyPtr Find(AssetID id) const override { return Get(id); }

        void Patch(AssetID id, const std::function<void(MutAnyPtr asset)>& change) override
        {
            if (T* asset = Get(id))
                change(asset);
        }

        bool Insert(AssetID id, AnyValue&& value) override
        {
            T* typed = value.TryAs<T>();
            if (!typed)
            {
                LOG_ERROR("[Assets] A {} can't be put in the assets of type {}", value.Type() ? value.Type()->Name : "value with no type", TypeOf<T>().Name);
                return false;
            }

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
