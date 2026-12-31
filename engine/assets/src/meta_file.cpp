#include "crimson/assets/meta_file.hpp"
#include <fstream>
#include <exception>
#include "crimson/assets/asset_builder.hpp"
#include "crimson/core/log.hpp"
#include "crimson/reflection/type_registry.hpp"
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

    std::optional<MetaFile> Read(const std::filesystem::path& metaPath, const TypeInfo& type, const TypeRegistry& types)
    {
        std::ifstream stream(metaPath);
        if (!stream) return std::nullopt;

        try
        {
            nlohmann::json j = nlohmann::json::parse(stream);

            MetaFile file;
            AssetInfo& m = file.Info;
            m.Id = AssetID::FromString(j.at("guid").get<std::string>());

            // The importer decides what the file is, so a meta that says otherwise is only worth a warning
            const std::string written = j.at("type").get<std::string>();
            if (written != type.Id)
                LOG_WARN("[Assets] {} says it is a {}, but its importer makes {}, which it is taken for", metaPath.string(), written, type.Id);

            m.Type = &type;
            m.ImporterVersion = j.value("importerVersion", 1u);
            file.Settings = j.value("settings", nlohmann::json::object());

            // What the last import made, by name. Each one's id comes from the source's and its name, so none is written.
            ReadList(j, "outputs", metaPath, [&](const nlohmann::json& entry)
            {
                const std::string name = entry.at("name").get<std::string>();
                const std::string id = entry.at("type").get<std::string>();
                const TypeInfo* outputType = types.Find(id);

                if (!outputType || !AssetOf(*outputType))
                {
                    LOG_WARN("[Assets] Skipped the output '{}' in {}, as '{}' isn't a type of asset", name, metaPath.string(), id);
                    return;
                }

                m.Outputs.push_back({ name, outputType });
            });

            return file;
        }
        catch (const std::exception& e)
        {
            LOG_ERROR("[Assets] Corrupt meta file {}: {}", metaPath.string(), e.what());
            return std::nullopt;
        }
    }

    bool Write(const std::filesystem::path& metaPath, const AssetInfo& m, const nlohmann::json& settings)
    {
        nlohmann::json j;
        j["guid"] = m.Id.ToString();
        j["type"] = m.Type->Id;
        j["importerVersion"]= m.ImporterVersion;
        j["settings"] = settings;

        // Only when there are some, so every other meta stays as it was
        if (!m.Outputs.empty())
        {
            j["outputs"] = nlohmann::json::array();
            for (const ImportedOutput& output : m.Outputs)
            {
                j["outputs"].push_back({ { "name", output.Name }, { "type", output.Type->Id } });
            }
        }

        return WriteFileSafely(metaPath, j.dump(2));
    }
}
