#pragma once
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <glm/vec3.hpp>

#include <crimson/asset_manager/asset_database.hpp>
#include <crimson/asset_manager/asset_manager.hpp>
#include <crimson/renderer/resource_handles.hpp>

#include "crimson_editor/ui/types.hpp"

namespace crimson::editor
{
    struct EditorContext;
    class AssetThumbnails;

    template <typename T>
    class AssetTypeBuilder;

    // What a section of an asset's view draws from, for one frame
    template <typename T>
    struct AssetDraw
    {
        EditorContext& Context;
        const AssetInfo& Info;
        TypedAssetID<T> Id;

        // Null when the asset didn't import
        const T* Asset;

        // This frame's copy of the document, which the sections edit, and the view takes if one of them says it changed. Null
        // when Asset is, and for a kind whose document can't be copied, like a scene's.
        typename AssetTraits<T>::Document* Document;
    };

    // One section of an asset's Inspector, which keeps whatever state its UI has, such as the size of the image it shows
    template <typename T>
    class AssetSection
    {
    public:
        virtual ~AssetSection() = default;

        [[nodiscard]] virtual std::string_view Title() const = 0;

        // Whether it is drawn at all, which is when the asset imported unless it says otherwise
        [[nodiscard]] virtual bool Visible(const AssetDraw<T>& draw) const { return draw.Asset != nullptr; }

        // Whether it changes the asset, so a read-only one is drawn disabled. One that only selects something isn't.
        [[nodiscard]] virtual bool EditsAsset() const { return true; }

        // Returns whether it changed the document
        virtual bool Draw(AssetDraw<T>& draw) = 0;
    };

    // The Inspector's view of one asset, whatever its kind: made for the asset and kept for as long as it is drawn, as its
    // sections keep state
    class AssetView
    {
    public:
        virtual ~AssetView() = default;

        [[nodiscard]] virtual AssetID Asset() const = 0;

        // Every section, without a header
        virtual void Draw(EditorContext& context) = 0;

        // Finishes an edit that is waiting for the asset picker to close, before the view goes
        virtual void Leave(EditorContext& context) = 0;

        // The titles of the sections it has, in the order it draws them
        [[nodiscard]] virtual std::vector<std::string_view> SectionTitles() const = 0;
    };

    // How an asset of a type is made, from the menu of the Assets panel
    struct AssetCreate
    {
        std::string Name;      // "Material"
        std::string Extension; // ".mat"

        // Makes the asset's file at the path, which is relative to the asset folder. Gives nothing if it can't.
        std::function<AssetID(AssetManager& assets, const std::string& path)> Make;
    };

    // Everything the editor knows about one type of asset that the engine doesn't: how it looks, how it is shown in the
    // Inspector and what can be done with it
    struct EditorAssetType
    {
        AssetType Type;
        const char* Icon = nullptr;
        ui::Color Color;

        // Makes the view of an asset of the type, which is bound to it
        std::function<std::unique_ptr<AssetView>(const AssetDatabase& assets, AssetID id)> MakeView;

        // Set for a type that can be made from the Assets panel
        std::optional<AssetCreate> Create;

        // A double click, and Open in the menu. Not set for a type that is only edited in the Inspector.
        std::function<void(EditorContext& context, AssetID id)> Open;

        // A picture of the asset, or none for an icon. Loaded where it is first drawn.
        std::function<TextureHandle(AssetThumbnails& thumbnails, const AssetDatabase& assets, AssetID id)> Thumbnail;

        // What dropping the asset on the Scene view does, at the point on the ground it was dropped on. Not set for a type
        // whose drop is what its fields say (an entity made from it, or a field set to it).
        std::function<void(EditorContext& context, AssetID id, const glm::vec3& position)> ViewportDrop;
    };

    // The types of assets, described once where they are registered (editor_asset_types.cpp), and asked by everything that
    // would otherwise switch on the type
    class AssetTypeRegistry
    {
    public:
        // Describes the type, a call for each thing the editor knows about it. Defined in asset_view.hpp.
        template <typename T>
        AssetTypeBuilder<T> Register();

        // Null for a type that isn't registered
        [[nodiscard]] const EditorAssetType* Find(AssetType type) const;

        // In the order they were registered, which is the order of menus and lists
        [[nodiscard]] const std::deque<EditorAssetType>& Types() const { return m_types; }

        // What tells the types apart, for those that aren't registered too
        [[nodiscard]] const char* IconOf(AssetType type) const;
        [[nodiscard]] ui::Color ColorOf(AssetType type) const;

        // Null for an asset that isn't there
        [[nodiscard]] std::unique_ptr<AssetView> MakeView(const AssetDatabase& assets, AssetID id) const;
    private:
        std::deque<EditorAssetType> m_types;
    };

    // Opens the asset's file in the program the system has for it. Does nothing for one with no file, like the engine's.
    void OpenOutside(EditorContext& context, AssetID id);

    // The editor's types of assets, made the first time they are asked for
    [[nodiscard]] const AssetTypeRegistry& EditorAssetTypes();
}
