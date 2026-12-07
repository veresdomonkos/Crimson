#include "crimson/asset_manager/asset_format.hpp"

#include "crimson/core/log.hpp"

namespace crimson
{
    std::string ReferenceWalk::Dump(const nlohmann::ordered_json& file) const
    {
        return file.dump(2) + "\n";
    }

    std::optional<nlohmann::ordered_json> ReadJsonObject(std::string_view text, std::string_view name)
    {
        nlohmann::ordered_json file;

        try
        {
            file = nlohmann::ordered_json::parse(text);
        }
        catch (const nlohmann::json::exception& e)
        {
            LOG_ERROR("[Assets] Invalid JSON in '{}': {}", name, e.what());
            return std::nullopt;
        }

        if (!file.is_object())
        {
            LOG_ERROR("[Assets] '{}': expected an object", name);
            return std::nullopt;
        }

        return file;
    }
}
