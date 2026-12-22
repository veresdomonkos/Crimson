#include "crimson/types/type_builder.hpp"

#include "crimson/core/log.hpp"

namespace crimson
{
    RuntimeStructBuilder& RuntimeStructBuilder::Field(std::string key, const TypeInfo& type, FieldInfo::FindValue find)
    {
        // What Serializable is for a C++ field
        const TypeInfo& held = ElementOf(type);

        if (held.Component || held.Asset || held.Importer)
        {
            LOG_ERROR("[Types] The field '{}' of {} can't be a {}, which isn't a value", key, m_type.Name, held.Name);
            return *this;
        }

        m_type.Fields.emplace_back(std::move(key), m_type, type, std::move(find));
        return *this;
    }
}
