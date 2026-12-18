#include "crimson/asset_manager/meta_file.hpp"
#include <fstream>
#include <exception>
#include "crimson/core/log.hpp"
#include "crimson/types/type_registry.hpp"
#include <crimson/core/file_write.hpp>

namespace crimson::meta
{
    std::filesystem::path PathFor(const std::filesystem::path& src)
    {
        auto p = src;
        p += ".meta";
        return p;
    }

    // The list under a key, if it is one. A malformed entry is skipped rather than thrown on, as that would make the whole
    // meta corrupt and give the file a new id.
    template <typename Read>
    static void ReadList(const nlohmann::json& j, const char* key, const std::filesystem::path& metaPath, Read&& read)
    {
        const auto list = j.find(key);
        if (list == j.end() || !list->is_array())
            return;

        for (const nlohmann::json& entry : *list)
        {
            try
            {
                read(entry);
            }
            catch (const std::exception&)
            {
                LOG_WARN("[Assets] Skipped an entry of '{}' in {} that has no name or no type", key, metaPath.string());
            }
        }
    }

    std::optional<AssetInfo> Read(const std::filesystem::path& metaPath, AssetType type, const TypeRegistry& types)
    {
        std::ifstream file(metaPath);
        if (!file) return std::nullopt;

        try
        {
            nlohmann::json j = nlohmann::json::parse(file);

            AssetInfo m;
            m.Id = AssetID::FromString(j.at("guid").get<std::string>());

            // The importer decides what the file is, so a meta that says otherwise is only worth a warning
            const std::string written = j.at("type").get<std::string>();
            const TypeRegistration* registration = types.Find(type);
            const std::string_view made = registration ? std::string_view(registration->Id) : types.NameOf(type);

            if (written != made)
                LOG_WARN("[Assets] {} says it is a {}, but its importer makes {}, which it is taken for", metaPath.string(), written, made);

            m.Type = type;
            m.ImporterVersion = j.value("importerVersion", 1u);
            m.Settings = j.value("settings", nlohmann::json::object());

            // What the last import made, by name. Each one's id comes from the source's and its name, so none is written.
            ReadList(j, "outputs", metaPath, [&](const nlohmann::json& entry)
            {
                const std::string name = entry.at("name").get<std::string>();
                const std::string id = entry.at("type").get<std::string>();
                const TypeRegistration* outputType = types.Find(id);

                if (!outputType || !outputType->Asset)
                {
                    LOG_WARN("[Assets] Skipped the output '{}' in {}, as '{}' isn't a type of asset", name, metaPath.string(), id);
                    return;
                }

                m.Outputs.push_back({ name, outputType->Key });
            });

            return m;
        }
        catch (const std::exception& e)
        {
            LOG_ERROR("[Assets] Corrupt meta file {}: {}", metaPath.string(), e.what());
            return std::nullopt;
        }
    }

    bool Write(const std::filesystem::path& metaPath, const AssetInfo& m, const TypeRegistry& types)
    {
        const TypeRegistration* registration = types.Find(m.Type);

        nlohmann::json j;
        j["guid"] = m.Id.ToString();
        j["type"] = registration ? registration->Id : std::string(types.NameOf(m.Type));
        j["importerVersion"]= m.ImporterVersion;
        j["settings"] = m.Settings;

        // Only when there are some, so every other meta stays as it was
        if (!m.Outputs.empty())
        {
            j["outputs"] = nlohmann::json::array();
            for (const ImportedOutput& output : m.Outputs)
            {
                const TypeRegistration* outputType = types.Find(output.Type);
                j["outputs"].push_back({ { "name", output.Name }, { "type", outputType ? outputType->Id : std::string(types.NameOf(output.Type)) } });
            }
        }

        return WriteFileSafely(metaPath, j.dump(2));
    }
}
