#include "crimson/asset_manager/formats/file_format.hpp"

#include <string>
#include <utility>

namespace crimson
{
    namespace
    {
        // Keeps its own copy of the new file, for it to outlive the text it was described with
        class DescribedFormat final : public AssetFormat
        {
        public:
            explicit DescribedFormat(FileFormat format)
                : m_extensions(std::move(format.Extensions)), m_defaultSettings(std::move(format.DefaultSettings)), m_newFile(format.NewFile)
            {
            }

            std::span<const std::string_view> Extensions() const override { return m_extensions; }
            nlohmann::json DefaultSettings() const override { return m_defaultSettings; }
            std::optional<std::string> NewFile(const nlohmann::ordered_json&, const ResolvedRefs&) const override { return m_newFile.empty() ? std::nullopt : std::optional(m_newFile); }
        private:
            std::vector<std::string_view> m_extensions;
            nlohmann::json m_defaultSettings;
            std::string m_newFile;
        };
    }

    std::unique_ptr<AssetFormat> MakeAssetFormat(FileFormat format)
    {
        return std::make_unique<DescribedFormat>(std::move(format));
    }
}
