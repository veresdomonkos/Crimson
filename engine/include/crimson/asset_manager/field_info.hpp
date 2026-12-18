#pragma once
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

#include "crimson/asset_manager/asset_id.hpp"
#include "crimson/scene/entity_id.hpp"

namespace crimson
{
    class AssetManager;
    struct DocumentContext;
    struct FieldWidgets;
    class TypeRegistry;

    // Gets one reference of a document, the type it is expected to be, and where in the document it sits (like a texture's
    // slot, empty if the field has no more than one place for it). Returns whether it changed the reference.
    using RefVisitor = std::function<bool(nlohmann::ordered_json& ref, AssetType expected, std::string_view place)>;

    // Gives the asset a reference should refer to from now on, which is the one it is given when that stays as it is
    using RefRetarget = std::function<AssetID(AssetID)>;

    // Gives the entity a reference should refer to from now on. An unset id clears the reference.
    using EntityRetarget = std::function<EntityID(EntityID)>;

    // What reading one value needs besides the JSON: the assets and components its references and entities name, and the
    // file and the place in it that warnings report (the key a value is under, or a map's slot)
    struct FieldReadContext
    {
        const DocumentContext& Document;
        std::string_view File;
        std::string_view Place;
    };

    // What dropping an asset of a type on the scene does with a field that holds one: makes an entity with this component
    // (SpawnsFrom), or sets it on the entity under the mouse (DropTarget, the first entry of a list)
    struct AssetDrop
    {
        AssetType Type;
        bool SpawnsFrom = false;
        bool DropTarget = false;

        // Sets the object's field to the asset. A list is sized to its entries first, and one without any has nowhere to
        // put it, which returns false.
        std::function<bool(void* object, AssetID asset, const AssetManager& assets)> Assign;
    };

    // One field of a struct, by what every kind of use of the field needs: reading and writing JSON, the references it
    // holds, drawing it, and comparing it. The closures are made by FieldBuilder from the member and its hints, so the
    // member's C++ type is what picks them (FieldTraits). The object they take is a pointer to the struct the field is of.
    struct FieldInfo
    {
        std::string Key;     // in files, like "innerCone"
        std::string Label;   // in the Inspector, like "Inner Cone"
        std::string Tooltip; // shown after its row in the Inspector, if there is one

        // Whether it means anything with the object's other values, like a light's range with a directional one.
        // Always when not set.
        std::function<bool(const void* object)> Visible;

        // Throws on a value of the wrong JSON type. Returns false for one to leave out, which keeps what the member was made as.
        std::function<bool(const nlohmann::ordered_json& value, void* object, const FieldReadContext& context)> Read;

        // Nothing for a value that is left out of a file: an unset entity id, and a map with nothing in it
        std::function<std::optional<nlohmann::ordered_json>(const void* object, const DocumentContext& context)> Write;

        // On the JSON of the field's value: visits the references in it, and gives the ids it needs to stay the same across
        // loads. Both return whether they changed or visited anything.
        std::function<bool(nlohmann::ordered_json& value, const DocumentContext& context, const RefVisitor& visit)> WalkReferences;
        std::function<bool(nlohmann::ordered_json& value)> FillIds;

        // The assets the object's value refers to
        std::function<void(const void* object, const DocumentContext& context, const std::function<void(AssetID)>& visit)> ForEachReference;

        // Points the references the object's value holds at what retarget gives for each. Returns whether any changed. The
        // twin of ForEachReference, for what is held in memory when the asset it refers to is replaced.
        std::function<bool(void* object, const DocumentContext& context, const RefRetarget& retarget)> RetargetReferences;

        // Points the entity ids the object's value holds at what retarget gives for each, an unset id for no entity. Returns
        // whether any changed. The types are for the entities of a scene, whose components it goes through.
        std::function<bool(void* object, const TypeRegistry& types, const EntityRetarget& retarget)> RetargetEntities;

        // Draws it as the widgets it needs, and returns whether it changed. Fields of what is only in files draw nothing.
        std::function<bool(void* object, const FieldWidgets& widgets)> Draw;

        // Set for the fields of components only, which are compared
        std::function<bool(const void* a, const void* b)> Equal;

        // Set for a field that holds an asset, or a list of them
        std::optional<AssetDrop> Drop;
    };
}
