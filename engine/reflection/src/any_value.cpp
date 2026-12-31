#include "crimson/reflection/any_value.hpp"

#include "crimson/core/log.hpp"
#include "crimson/reflection/type_info.hpp"

namespace crimson
{
    AnyValue AnyValue::New(const TypeInfo& type)
    {
        if (type.Object.New)
            return type.Object.New();

        LOG_ERROR("[Types] A {} can't be made", type.Name);
        return {};
    }

    AnyValue AnyValue::CopyOf(ConstAnyPtr object)
    {
        if (!object)
            return {};

        if (object.Type()->Object.Clone)
            return object.Type()->Object.Clone(object);

        LOG_ERROR("[Types] A {} can't be copied", object.Type()->Name);
        return {};
    }
}
