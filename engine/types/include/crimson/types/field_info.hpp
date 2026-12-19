#pragma once
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

#include "crimson/types/facet_table.hpp"

namespace crimson
{
    struct FieldWidgets;

    // What reading one value needs besides the JSON: the document it is part of, which is whatever its kind of file needs
    // (the assets and types its references and entities name, for the engine's), and the file and the place in it that
    // warnings report (the key a value is under, or a map's slot)
    struct FieldReadContext
    {
        ConstAnyPtr Document;
        std::string_view File;
        std::string_view Place;
    };

    // One field of a struct, by what every kind of use of the field needs: reading and writing JSON, drawing it and comparing
    // it. The closures are made by FieldBuilder from the member and its hints, so the member's C++ type is what picks them
    // (FieldTraits). The target they take is a pointer to the struct the field is of, which they check is the type that
    // owns the field. What a library does with the field besides is a facet it attached (FieldTraits::Attach).
    struct FieldInfo
    {
        std::string Key;     // in files, like "innerCone"
        std::string Label;   // in the Inspector, like "Inner Cone"
        std::string Tooltip; // shown after its row in the Inspector, if there is one

        // The type whose fields it is one of, set when it is added to them
        const TypeInfo* Owner = nullptr;

        // Whether it means anything with the target's other values, like a light's range with a directional one.
        // Always when not set.
        std::function<bool(ConstAnyPtr target)> Visible;

        // Throws on a value of the wrong JSON type. Returns false for one to leave out, which keeps what the member was made as,
        // and for a target that isn't of the owner's type.
        std::function<bool(const nlohmann::ordered_json& value, MutAnyPtr target, const FieldReadContext& context)> Read;

        // Nothing for a value that is left out of a file: an unset entity id, and a map with nothing in it
        std::function<std::optional<nlohmann::ordered_json>(ConstAnyPtr target, ConstAnyPtr document)> Write;

        // Draws it as the widgets it needs, and returns whether it changed. Fields of what is only in files draw nothing.
        std::function<bool(MutAnyPtr target, const FieldWidgets& widgets)> Draw;

        // Whether the field is the same in two targets
        std::function<bool(ConstAnyPtr a, ConstAnyPtr b)> Equal;

        FacetTable Facets;
    };
}

#include "crimson/types/type_info.hpp"
