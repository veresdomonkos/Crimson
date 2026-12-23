#include "crimson/editor/panels/inspector_panel.hpp"

#include <algorithm>
#include <cassert>
#include <string>

#include "crimson/editor/panels/asset_drag.hpp"
#include "crimson/editor/panels/component_fields.hpp"
#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/menus.hpp"
#include "crimson/editor/ui/property_fields.hpp"
#include "crimson/editor/ui/widgets.hpp"

namespace crimson::editor
{
    void InspectorPanel::Draw()
    {
        const ConstEntity shownEntity = m_context.Session.GetSelected();
        const AssetID shownAsset = m_context.Session.GetSelectedAsset();

        // Angles stay as they were typed only while what they are of is selected
        if (shownEntity != m_shownEntity || shownAsset != m_shownAsset)
            m_context.Angles.reset();

        m_shownEntity = shownEntity;
        m_shownAsset = shownAsset;

        // Each selection's fields have ids of their own, so what the asset picker chose for one can't reach another's
        if (m_context.Session.GetSelectedAsset())
        {
            const ui::IdScope scope(m_context.Session.GetSelectedAsset().ToString());
            m_assetInspector.Draw(m_context.Session.GetSelectedAsset());
        }
        else if (const ConstEntity entity = m_context.Session.GetSelected())
        {
            m_assetInspector.Leave();

            const ui::IdScope scope(entity.Get<IdComponent>().Id.ToString());

            {
                // What comes from an instance's scene is only changed by opening that scene
                const ui::Disabled disabled(entity.Has<InstancedComponent>());

                DrawHeader(entity);
                DrawComponents(entity);
                DrawUnknownComponents(entity);

                // An instance's own components wouldn't be saved
                if (!entity.Has<SceneInstanceComponent>())
                    DrawAddComponent(entity);
            }

            DrawSceneInstance(entity);
        }
        else
        {
            m_assetInspector.Leave();
            ui::EmptyHint("Select an entity in the Hierarchy or the Scene view, or an asset in the Assets panel");
        }
    }

    const TypeInfo* HeaderType(const TypeRegistry& types, HeaderSlot slot)
    {
        assert(slot != HeaderSlot::None && "Every component without a slot is in the None one");

        const TypeInfo* found = nullptr;

        for (const TypeInfo& type : Components(types))
        {
            if (ComponentOf(type)->Header != slot)
                continue;

            assert(!found && "Two components are in the same slot of the header");
            found = &type;
        }

        return found;
    }

    void InspectorPanel::DrawHeader(ConstEntity entity)
    {
        const TypeRegistry& types = m_context.Session.GetTypes();

        // The slots in the order of HeaderSlot, so the toggle is left of the title whatever order the types were registered in
        const ui::Row row;

        if (const TypeInfo* toggle = HeaderType(types, HeaderSlot::Toggle))
        {
            // The toggle is a tag that switches the entity off, so it is checked while the entity doesn't have it
            bool active = !entity.Has(*toggle);

            if (ui::Checkbox("##Toggle", active))
            {
                if (active)
                    m_context.Session.GetSceneEditor().Remove(entity, *toggle, "Enable");
                else
                    m_context.Session.GetSceneEditor().Put(entity, AnyValue::New(*toggle), "Disable");
            }
        }

        if (const TypeInfo* title = HeaderType(types, HeaderSlot::Title))
        {
            if (!m_titleView || !m_titleView->IsFor(*title, entity))
            {
                if (m_titleView)
                    m_titleView->Leave();

                m_titleView = std::make_unique<InspectorView>(m_context, *title, entity);
            }

            if (entity.Has(*title))
            {
                m_titleView->DrawInHeader();
            }
            else
            {
                ui::NextItemFills();
                ui::Text(std::string(DisplayName(entity)), ui::TextStyle::Muted);
            }
        }
    }

    void InspectorPanel::DrawComponents(ConstEntity entity)
    {
        const TypeRegistry& types = m_context.Session.GetTypes();

        // A view is of one entity's component of a type, so they are made again for another entity or for other types
        if (entity != m_viewedEntity || m_viewedTypes != types.Version())
        {
            for (const std::unique_ptr<InspectorView>& view : m_componentViews)
                view->Leave();

            m_componentViews.clear();

            // What the header draws has no section
            for (const TypeInfo& type : Components(types))
            {
                if (ComponentOf(type)->Header == HeaderSlot::None)
                    m_componentViews.push_back(std::make_unique<InspectorView>(m_context, type, entity));
            }

            m_viewedEntity = entity;
            m_viewedTypes = types.Version();
        }

        for (const std::unique_ptr<InspectorView>& view : m_componentViews)
            view->Draw();
    }

    void InspectorPanel::DrawUnknownComponents(ConstEntity entity)
    {
        const auto* unknown = entity.TryGet<UnknownComponents>();
        if (!unknown)
            return;

        // Like one from a script that isn't loaded. It can't be shown, but the scene keeps it.
        for (const UnknownComponent& component : unknown->Components)
        {
            ui::Text(std::string(ui::icons::kWarning) + "  " + component.TypeId, ui::TextStyle::Muted);
            ui::Tooltip("A component this editor doesn't know. It stays as it is when the scene is saved.");
        }
    }

    void InspectorPanel::DrawSceneInstance(ConstEntity entity)
    {
        const auto* instance = entity.TryGet<SceneInstanceComponent>();
        if (!instance)
            return;

        ui::Spacing();

        const std::string label = "Instance of " + AssetLabel(m_context.Session.GetAssets().Database(), instance->Scene);

        if (m_context.Session.GetAssets().Database().IsMissing(instance->Scene))
        {
            ui::Text(label, ui::theme::Warning);
            ui::Text("It shows again once the file is back and the scene is opened again", ui::TextStyle::Muted);
            return;
        }

        ui::Text(label, ui::TextStyle::Muted);

        if (m_context.Session.GetAssets().CanSave(instance->Scene))
        {
            if (ui::Button("Open Source", ui::ButtonSize::Fill))
                m_context.Session.OpenScene(instance->Scene);
        }
        else
        {
            ui::Text("It is made by importing its file, so change it there", ui::TextStyle::Muted);
        }
    }

    void InspectorPanel::DrawAddComponent(ConstEntity entity)
    {
        ui::Spacing();

        if (ui::Button("Add Component", ui::ButtonSize::Fill))
            ui::Popup::Open("AddComponent");

        if (const ui::Popup popup("AddComponent"); popup)
        {
            for (const TypeInfo& type : Components(m_context.Session.GetTypes()))
            {
                if (!ComponentOf(type)->Addable)
                    continue;

                // Between frames, as adding a component can move the others, which this frame's panels still point to
                if (ui::MenuItem(type.Name, {}, !entity.Has(type)))
                {
                    m_context.Deferred.emplace_back([this, &type, entity]
                    {
                        if (entity && !entity.Has(type))
                            m_context.Session.GetSceneEditor().Put(entity, AnyValue::New(type));
                    });
                }
            }
        }
    }
}
