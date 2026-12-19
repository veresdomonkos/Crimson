#pragma once
#include <cstddef>
#include <functional>
#include <unordered_set>

#include "crimson/renderer/property_id.hpp"

namespace crimson
{
    // Which properties of an owner, such as a shader or a material, were warned about, so that a value that is set on every
    // frame or every move of a slider says its problem once. It belongs to the code that warns, on the thread that code runs on.
    template <typename OwnerId, typename OwnerHash = std::hash<OwnerId>>
    class PropertyWarnings
    {
    public:
        // True only the first time it is asked about the owner and the property
        [[nodiscard]] bool First(OwnerId owner, PropertyId property)
        {
            return m_warned.insert(Key{ owner, property }).second;
        }

        // Forgets an owner that is gone, for it to warn again if it is made again
        void Forget(OwnerId owner)
        {
            std::erase_if(m_warned, [&](const Key& key) { return key.Owner == owner; });
        }
    private:
        struct Key
        {
            OwnerId Owner;
            PropertyId Property;

            bool operator==(const Key&) const = default;
        };

        struct KeyHash
        {
            std::size_t operator()(const Key& key) const
            {
                return OwnerHash{}(key.Owner) ^ (PropertyIdHash{}(key.Property) * 0x9e3779b97f4a7c15ull);
            }
        };

        std::unordered_set<Key, KeyHash> m_warned;
    };
}
