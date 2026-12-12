#pragma once
#include <cctype>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <crimson/asset_manager/field_builder.hpp>

#include "crimson_editor/asset_edits.hpp"
#include "crimson_editor/editor_context.hpp"
#include "crimson_editor/panels/asset_type_registry.hpp"
#include "crimson_editor/ui/layout.hpp"
#include "crimson_editor/ui/widgets.hpp"

namespace crimson::editor
{
    // The fields of a document as the rows of a props table, those that mean something with its other values. Returns
    // whether any changed.
    bool DrawDocumentFields(EditorContext& context, const char* tableId, std::span<const FieldInfo> fields, void* document);

    // Apply and Revert, for an asset imported from a file, which are enabled once its settings were changed
    void DrawImportButtons(EditorContext& context, const AssetInfo& info);

    // A data kind's fields, drawn in place: a material is edited here, and saved with the rest
    template <typename T>
    class FieldsSection final : public AssetSection<T>
    {
    public:
        FieldsSection() : m_fields(documents::FieldsOf<T>()) {}

        [[nodiscard]] std::string_view Title() const override { return AssetTraits<T>::Name; }

        bool Draw(AssetDraw<T>& draw) override
        {
            return DrawDocumentFields(draw.Context, "##Fields", m_fields, draw.Document);
        }
    private:
        std::vector<FieldInfo> m_fields;
    };

    // What an imported kind is imported with. The settings are an edit of the asset, which Apply saves and imports it again
    // with, and Revert goes back from, so nothing is kept here.
    template <typename T>
    class ImportSettingsSection final : public AssetSection<T>
    {
    public:
        ImportSettingsSection() : m_fields(documents::FieldsOf<T>()) {}

        [[nodiscard]] std::string_view Title() const override { return "Import Settings"; }

        // Also when it didn't import, to say why there is nothing to change
        [[nodiscard]] bool Visible(const AssetDraw<T>&) const override { return true; }

        bool Draw(AssetDraw<T>& draw) override
        {
            // Settings are of what was imported, which a file that never did has none of
            if (!draw.Asset)
            {
                ui::Text("The source file has to import to change how, see the console", ui::TextStyle::Muted);
                return false;
            }

            bool changed = false;

            if (m_fields.empty())
                ui::Text("No settings", ui::TextStyle::Muted);
            else
                changed = DrawDocumentFields(draw.Context, "##ImportSettings", m_fields, draw.Document);

            DrawImportButtons(draw.Context, draw.Info);
            return changed;
        }
    private:
        std::vector<FieldInfo> m_fields;
    };

    // How a kind's view is made, as its registration says
    template <typename T>
    struct AssetViewSpec
    {
        using Document = typename AssetTraits<T>::Document;

        std::vector<std::function<std::unique_ptr<AssetSection<T>>()>> Sections;
        std::function<bool(Document&, const AssetManager&)> Constrain;
    };

    // The view of one asset of a kind: its fields or import settings, which the kind's traits say it has, and the sections
    // its registration adds. It draws them in the style of the component inspector, disabled for a read-only asset, and
    // gives the edits to AssetEdits.
    //
    // An edit loads what it refers to, then constrains the document (like a material dropping what its shader lacks), which
    // waits for the asset picker to close if it is open, so cancelling it can put back everything the field had.
    template <typename T>
    class TypedAssetView final : public AssetView
    {
    public:
        using Document = typename AssetTraits<T>::Document;

        TypedAssetView(std::shared_ptr<const AssetViewSpec<T>> spec, TypedAssetID<T> id)
            : m_id(id), m_spec(std::move(spec)), m_fields(documents::FieldsOf<T>())
        {
            // A kind with its own file edits its fields where they are, if its document can be edited that way
            if constexpr (AssetTraits<T>::Stored == DocumentFile::Asset && EditableDocument<Document>)
                m_sections.push_back(std::make_unique<FieldsSection<T>>());

            for (const auto& make : m_spec->Sections)
                m_sections.push_back(make());

            if constexpr (AssetTraits<T>::Stored == DocumentFile::Meta)
                m_sections.push_back(std::make_unique<ImportSettingsSection<T>>());
        }

        [[nodiscard]] AssetID Asset() const override { return m_id; }

        void Draw(EditorContext& context) override
        {
            // Two views of different assets, side by side, don't share the widgets they draw
            const ui::IdScope scope(std::hash<TypedAssetID<T>>{}(m_id));

            AssetManager& assets = context.Session.GetAssets();
            const AssetInfo* info = assets.Database().GetInfo(m_id);
            if (!info)
                return;

            if (m_constrainPending && !context.Picker.IsOpenFor(m_pickerOwner))
                ApplyConstrain(context);

            const T* asset = assets.Find(m_id);
            if (!asset)
                ui::Text("This " + Lowered(info->Type.Name()) + " can't be imported, see the console", ui::TextStyle::Muted);

            // The sections edit a copy, which an edit hands back whole
            std::optional<Document> document;

            if constexpr (EditableDocument<Document>)
            {
                if (asset)
                    document.emplace(AssetTraits<T>::DocumentOf(*asset));
            }

            AssetDraw<T> draw{ context, *info, m_id, asset, document ? &*document : nullptr };
            bool changed = false;

            for (const std::unique_ptr<AssetSection<T>>& section : m_sections)
                changed = DrawSection(*section, draw) || changed;

            if constexpr (EditableDocument<Document>)
            {
                if (changed && document)
                    Commit(context, *document);
            }
        }

        void Leave(EditorContext& context) override
        {
            if (m_constrainPending)
                ApplyConstrain(context);
        }

        [[nodiscard]] std::vector<std::string_view> SectionTitles() const override
        {
            std::vector<std::string_view> titles;
            for (const std::unique_ptr<AssetSection<T>>& section : m_sections)
                titles.push_back(section->Title());

            return titles;
        }
    private:
        static std::string Lowered(std::string_view text)
        {
            std::string lowered(text);
            for (char& c : lowered)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

            return lowered;
        }

        // A section stays foldable when it is disabled, as that is only its content
        static bool DrawSection(AssetSection<T>& section, AssetDraw<T>& draw)
        {
            if (!section.Visible(draw))
                return false;

            const ui::Section header(section.Title());
            if (!header)
                return false;

            const ui::Disabled disabled(draw.Info.ReadOnly && section.EditsAsset());
            return section.Draw(draw);
        }

        void Commit(EditorContext& context, Document& document)
        {
            AssetManager& assets = context.Session.GetAssets();

            // To know what it has, like a shader for the properties and textures that go with it
            const DocumentContext documentContext = assets.Context();
            for (const FieldInfo& field : m_fields)
                field.ForEachReference(&document, documentContext, [&assets](AssetID reference) { assets.Load(reference); });

            if (m_spec->Constrain)
            {
                // While the picker is open the edit is kept as it is, so Escape can put back the old choice with everything
                // it had. A drop has no picker to wait for.
                if (context.Picker.IsOpen())
                {
                    m_pickerOwner = context.Picker.Owner();
                    m_constrainPending = true;
                }
                else
                {
                    m_spec->Constrain(document, assets);
                }
            }

            context.Session.GetAssetEdits().Set(m_id, document);
            context.Session.MarkEdited(); // a drop or a choice from a list is a step right away, a drag only when it is let go
        }

        // The picker was closed, by Enter or a click outside, or by Escape and the old choice is back, or the asset isn't
        // drawn any more. Constrains the edit as it is now.
        void ApplyConstrain(EditorContext& context)
        {
            m_constrainPending = false;

            if constexpr (EditableDocument<Document>)
            {
                AssetEdits& edits = context.Session.GetAssetEdits();
                const T* current = edits.Get(m_id);
                if (!current || !m_spec->Constrain)
                    return;

                Document document = AssetTraits<T>::DocumentOf(*current);
                if (!m_spec->Constrain(document, context.Session.GetAssets()))
                    return;

                edits.Set(m_id, document);
                context.Session.MarkEdited();
            }
        }
    private:
        TypedAssetID<T> m_id;
        std::shared_ptr<const AssetViewSpec<T>> m_spec;
        std::vector<FieldInfo> m_fields;
        std::vector<std::unique_ptr<AssetSection<T>>> m_sections;

        bool m_constrainPending = false;
        ui::WidgetId m_pickerOwner = 0; // the field whose picker the constrain waits for
    };

    // Describes a type of asset to the registry, a call for each thing the editor knows about it, as ComponentBuilder does
    // for components. A kind's own fields, import settings and buttons come from its traits, so only what is special to the
    // type is said here.
    //
    //   registry.Register<Material>()
    //       .Icon(ui::icons::kMaterial).Color(ui::theme::AssetMaterial)
    //       .Section<MaterialPropertiesSection>()
    //       .Create("Material", ".mat", makeMaterial);
    template <typename T>
    class AssetTypeBuilder
    {
    public:
        using Document = typename AssetTraits<T>::Document;

        explicit AssetTypeBuilder(EditorAssetType& type) : m_type(type), m_spec(std::make_shared<AssetViewSpec<T>>())
        {
            m_type.Type = AssetType::Of<T>();
            m_type.MakeView = [spec = m_spec](const AssetDatabase& assets, AssetID id) -> std::unique_ptr<AssetView>
            {
                return std::make_unique<TypedAssetView<T>>(spec, assets.As<T>(id));
            };
        }

        AssetTypeBuilder& Icon(const char* icon)
        {
            m_type.Icon = icon;
            return *this;
        }

        AssetTypeBuilder& Color(ui::Color color)
        {
            m_type.Color = color;
            return *this;
        }

        // A section the kind has besides what its traits give it, in the order they are added. It is made for each view.
        template <typename S>
        AssetTypeBuilder& Section()
        {
            m_spec->Sections.push_back([] { return std::make_unique<S>(); });
            return *this;
        }

        // Runs after an edit, to keep the document consistent, like a material dropping the properties its shader lacks.
        // Returns whether it changed it.
        AssetTypeBuilder& Constrain(std::function<bool(Document&, const AssetManager&)> constrain)
        {
            m_spec->Constrain = std::move(constrain);
            return *this;
        }

        AssetTypeBuilder& Create(std::string name, std::string extension, std::function<AssetID(AssetManager&, const std::string&)> make)
        {
            m_type.Create = AssetCreate{ .Name = std::move(name), .Extension = std::move(extension), .Make = std::move(make) };
            return *this;
        }

        AssetTypeBuilder& Open(std::function<void(EditorContext&, AssetID)> open)
        {
            m_type.Open = std::move(open);
            return *this;
        }

        AssetTypeBuilder& Thumbnail(std::function<TextureHandle(AssetThumbnails&, const AssetDatabase&, AssetID)> thumbnail)
        {
            m_type.Thumbnail = std::move(thumbnail);
            return *this;
        }

        AssetTypeBuilder& ViewportDrop(std::function<void(EditorContext&, AssetID, const glm::vec3&)> drop)
        {
            m_type.ViewportDrop = std::move(drop);
            return *this;
        }
    private:
        EditorAssetType& m_type;
        std::shared_ptr<AssetViewSpec<T>> m_spec;
    };

    template <typename T>
    AssetTypeBuilder<T> AssetTypeRegistry::Register()
    {
        return AssetTypeBuilder<T>(m_types.emplace_back());
    }
}
