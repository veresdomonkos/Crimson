#include <array>
#include <cstdio>
#include <string>

#include <crimson/asset_manager/assets/mesh.hpp>

#include "crimson_editor/ui/property_fields.hpp"
#include "plugins.hpp"

namespace crimson::editor
{
    namespace
    {
        class MeshAddon final : public InspectorAddon
        {
        public:
            void Sections(SectionList& sections, InspectorDraw& draw) override
            {
                sections.Add("Details", false, [&draw] { DrawDetails(draw); });
            }
        private:
            static void DrawDetails(InspectorDraw& draw)
            {
                const AssetManager& assets = draw.Editor.Session.GetAssets();
                const Mesh* mesh = assets.Find(assets.Database().As<Mesh>(draw.Asset->Id));
                if (!mesh)
                    return;

                uint64_t indices = 0;
                for (const SubMesh& subMesh : mesh->SubMeshes)
                    indices += subMesh.IndexCount;

                if (!ui::props::BeginTable("##MeshDetails"))
                    return;

                const auto vector = [](const glm::vec3& v)
                {
                    std::array<char, 64> text{};
                    std::snprintf(text.data(), text.size(), "%.2f, %.2f, %.2f", v.x, v.y, v.z);
                    return std::string(text.data());
                };

                ui::props::Text("Triangles", std::to_string(indices / 3).c_str());
                ui::props::Text("Sub-meshes", std::to_string(mesh->SubMeshes.size()).c_str());
                ui::props::Text("Bounds Min", vector(mesh->Bounds.Min).c_str());
                ui::props::Text("Bounds Max", vector(mesh->Bounds.Max).c_str());

                ui::props::EndTable();
            }
        };

        class MeshPlugin final : public TypePlugin
        {
        public:
            bool Handles(const TypeRegistration& type) const override { return type.Key.Is<Mesh>(); }
            std::unique_ptr<InspectorAddon> MakeAddon() const override { return std::make_unique<MeshAddon>(); }

            bool HasOpen() const override { return true; }

            bool CanOpen(const AssetInfo& asset, EditorContext& editor) const override
            {
                return !editor.Session.GetAssets().Database().GetFilePath(asset.Id).empty();
            }

            void Open(const AssetInfo& asset, EditorContext& editor) const override { OpenOutside(asset, editor); }
        };
    }

    std::unique_ptr<TypePlugin> MakeMeshPlugin()
    {
        return std::make_unique<MeshPlugin>();
    }
}
