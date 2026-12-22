#include <memory>
#include <string>
#include <vector>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/assets/material.hpp>
#include <crimson/assets/mesh.hpp>
#include <crimson/scene/components.hpp>

#include "crimson/editor/panels/component_fields.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/property_fields.hpp"
#include "crimson/editor/ui/widgets.hpp"
#include "plugins.hpp"

namespace crimson::editor
{
    namespace
    {
        // The slots of the renderer's mesh. Without a mesh, one per material it holds.
        std::vector<std::string> MaterialSlots(const MeshRendererComponent& renderer, const AssetManager& assets)
        {
            if (const Mesh* mesh = assets.Find(renderer.MeshAsset))
                return mesh->MaterialSlots;

            std::vector<std::string> slots;
            for (size_t index = 0; index < renderer.MaterialAssets.size(); ++index)
                slots.push_back("Material " + std::to_string(index));

            return slots;
        }

        // Gives each slot of a newly assigned mesh the material its model hands out for it, replacing what was picked. A
        // slot whose material is none, or is gone, stays empty. With no mesh, or one that doesn't load, the list is left as
        // it is, so a mistaken clear loses nothing.
        void MeshDefaults(MeshRendererComponent& renderer, const AssetManager& assets)
        {
            const Mesh* mesh = assets.Find(renderer.MeshAsset);
            if (!mesh)
                return;

            renderer.MaterialAssets.assign(mesh->MaterialSlots.size(), {});

            // A mesh that is a sub-asset has its slots made by its source's import, as one output of it, like its materials
            const AssetInfo* info = assets.Database().GetInfo(renderer.MeshAsset);
            const AssetID owner = info && info->IsSubAsset() ? info->Source : AssetID(renderer.MeshAsset);

            for (size_t slot = 0; slot < mesh->MaterialSlots.size(); ++slot)
            {
                // What the model hands out for the slot: its sub-asset, or what its row says, which is none for an empty one
                const AssetID output = assets.Database().Output(owner, mesh->MaterialSlots[slot]);
                if (assets.Database().GetInfo(output))
                    renderer.MaterialAssets[slot] = assets.Database().TryAs<Material>(output).value_or(MaterialID{});
            }
        }

        // The materials of a mesh renderer are one per slot of its mesh, which its fields alone can't tell
        class MeshRendererAddon final : public InspectorAddon
        {
        public:
            void Sections(SectionList& sections, InspectorDraw& draw) override
            {
                const std::vector<std::string> slots = MaterialSlots(draw.Target.As<MeshRendererComponent>(), draw.Editor.Session.GetAssets());
                sections.Add("Materials", true, [slots, &draw] { DrawMaterials(slots, draw); });
            }
        private:
            // One row per slot, where an empty one shows the default material, as that is what it draws
            static void DrawMaterials(const std::vector<std::string>& slots, InspectorDraw& draw)
            {
                // The field has no row of its own, so nothing else would say that it is there
                if (slots.empty())
                {
                    ui::Text("No material slots", ui::TextStyle::Muted);
                    return;
                }

                if (!ui::props::BeginTable("##MaterialSlots"))
                    return;

                AssetManager& assets = draw.Editor.Session.GetAssets();
                std::vector<MaterialID>& materials = draw.Target.As<MeshRendererComponent>().MaterialAssets;
                const MaterialID whenEmpty = engine_materials::Default(assets.Database());

                for (size_t slot = 0; slot < slots.size(); ++slot)
                {
                    // The rows' widgets don't share an id
                    const ui::IdScope scope(static_cast<int>(slot));
                    AssetID picked = slot < materials.size() ? materials[slot] : MaterialID{};

                    if (!DrawAssetRow(draw.Editor, slots[slot], TypeOf<Material>(), picked, { .WhenEmpty = whenEmpty }))
                        continue;

                    // Sized to the slots only now, so looking at them changes nothing
                    materials.resize(slots.size());
                    materials[slot] = assets.Database().As<Material>(picked);

                    assets.Load(picked);
                    draw.Changed = true;
                }

                ui::props::EndTable();
            }
        };

        class MeshRendererPlugin final : public TypePlugin
        {
        public:
            bool Handles(const TypeInfo& type) const override { return &type == &TypeOf<MeshRendererComponent>(); }
            bool DrawsField(const FieldInfo& field) const override { return field.Key == "materials"; }
            std::unique_ptr<InspectorAddon> MakeAddon() const override { return std::make_unique<MeshRendererAddon>(); }

            void FieldAssigned(const FieldInfo& field, MutAnyPtr owner, const AssetManager& assets) const override
            {
                if (field.Key == "mesh")
                    MeshDefaults(owner.As<MeshRendererComponent>(), assets);
            }
        };
    }

    std::unique_ptr<TypePlugin> MakeMeshRendererPlugin()
    {
        return std::make_unique<MeshRendererPlugin>();
    }
}
