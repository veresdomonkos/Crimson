#pragma once
#include <functional>
#include <optional>
#include <string_view>

#include <nlohmann/json.hpp>

#include "crimson/reflection/type_info.hpp"

// How a value is a file's JSON, by its kind. What a whole file holds is read and written with documents, which these are for.

namespace crimson
{
    class AssetDatabase;
    class TypeRegistry;

    using Json = nlohmann::ordered_json;

    // What reading a value needs besides its JSON: the assets its references name, and the file and the place in it that
    // warnings report, which is the key a value is under
    struct ReadPlace
    {
        const AssetDatabase& Assets;
        std::string_view File;
        std::string_view Key;
    };

    // Into a value that has its default. False for one that can't be used, like an unknown enum key, which was logged. Throws
    // on a wrong JSON type, which fails the file.
    bool ReadValue(const Json& json, MutAnyPtr value, const ReadPlace& at);

    // Nothing for a value that is left out of a file: an unset entity, and a map with nothing in it
    [[nodiscard]] std::optional<Json> WriteValue(ConstAnyPtr value, const AssetDatabase& assets);

    // Reads each field of the struct from its key. One whose key isn't there keeps what it was.
    void ReadFields(const Json& object, MutAnyPtr owner, const ReadPlace& at);

    // Adds each field of the struct to the object, under its key
    void WriteFields(Json& object, ConstAnyPtr owner, const AssetDatabase& assets);

    // Gets one reference in a file, the type of asset it is expected to be, and the key of the map it is in, which is empty
    // outside one. Returns whether it changed the reference.
    using RefVisitor = std::function<bool(Json& ref, const TypeInfo& expected, std::string_view place)>;

    // Visits the references in the JSON of a value of the type. Returns whether any visit changed one. A list, map or struct
    // that is of another JSON type has nothing in it. For a whole file, whose entities are no value, documents::WalkReferences.
    bool WalkValueReferences(const TypeInfo& type, Json& json, const RefVisitor& visit);

    // The assets the value refers to. Those of a scene are in its entities too.
    void ForEachReference(ConstAnyPtr value, const TypeRegistry& types, const std::function<void(AssetID)>& visit);

    // A float as the shortest number that reads back the same, as its exact value as a double has many digits
    [[nodiscard]] double ShortNumber(float value);
}
