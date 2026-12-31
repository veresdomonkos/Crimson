#pragma once
#include <functional>
#include <string>
#include <type_traits>

#include "crimson/reflection/asset_id.hpp"

namespace crimson
{
    template <typename T>
    class AssetChangeReader;

    template <typename T>
    class TypeBuilder;

    template <typename T>
    class TypedAssetID;

    // In asset_fields.hpp, and declared here to be the friend that sets one
    template <typename T>
    void Describe(TypeBuilder<TypedAssetID<T>>& type);

    // An AssetID known to be of one type, so code wanting a shader can't be given a texture by mistake.
    // Only AssetDatabase and AssetManager make one from an AssetID, after checking the type (As and TryAs), and so does what sets
    // a field to an asset of any type (AssetIdAccess::Set). Forgetting the type is always fine.
    // Being of the right type doesn't make it importable: its file can still be broken.
    template <typename T>
    class TypedAssetID
    {
    public:
        TypedAssetID() = default;

        operator AssetID() const { return m_id; }
        explicit operator bool() const { return static_cast<bool>(m_id); }
        bool operator==(const TypedAssetID&) const = default;

        // Both would turn into AssetIDs and compare, though a texture is never a mesh
        template <typename U> requires (!std::is_same_v<U, T>)
        bool operator==(const TypedAssetID<U>&) const = delete;

        [[nodiscard]] std::string ToString() const { return m_id.ToString(); }
    private:
        friend class AssetDatabase;
        friend class AssetManager;
        friend class AssetChangeReader<T>; // the ids it reads were logged for T, by a store or the manager
        friend void Describe<T>(TypeBuilder<TypedAssetID>& type);
        explicit TypedAssetID(AssetID id) : m_id(id) {}

        AssetID m_id;
    };
}

template <typename T>
struct std::hash<crimson::TypedAssetID<T>>
{
    size_t operator()(const crimson::TypedAssetID<T>& id) const noexcept
    {
        return std::hash<crimson::AssetID>{}(id);
    }
};
