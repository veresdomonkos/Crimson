#include <catch2/catch_test_macros.hpp>

#include <concepts>
#include <string>
#include <type_traits>

#include <crimson/types/type_builder.hpp>
#include <crimson/types/type_registry.hpp>

#include "support/log_counter.hpp"

namespace
{
    struct Gem
    {
        int Facets = 4;
    };

    struct Pearl
    {
        float Luster = 1.0f;
    };

    // Not described, so it has no TypeInfo and no pointer of this kind can be made of it
    struct Rock {};
}

namespace crimson
{
    template <>
    struct TypeDescription<Gem>
    {
        static constexpr std::string_view kId = "test.gem";
        static constexpr std::string_view kName = "Gem";
    };

    template <>
    struct TypeDescription<Pearl>
    {
        static constexpr std::string_view kId = "test.pearl";
        static constexpr std::string_view kName = "Pearl";
    };
}

using namespace crimson;
using crimson::tests::LogCounter;

namespace
{
    template <typename T>
    concept HasTypeInfo = requires { TypeOf<T>(); };

    template <typename T>
    concept MakesConstPtr = std::constructible_from<ConstAnyPtr, T*>;

    template <typename T>
    concept MakesMutPtr = std::constructible_from<MutAnyPtr, T*>;
}

static_assert(HasTypeInfo<Gem>);
static_assert(!HasTypeInfo<Rock>);
static_assert(MakesConstPtr<Gem>);
static_assert(MakesConstPtr<const Gem>);
static_assert(!MakesConstPtr<Rock>);

// A mutable one can't be made from a pointer to const, and a const one can't be changed back
static_assert(MakesMutPtr<Gem>);
static_assert(!MakesMutPtr<const Gem>);
static_assert(std::convertible_to<MutAnyPtr, ConstAnyPtr>);
static_assert(!std::convertible_to<ConstAnyPtr, MutAnyPtr>);

// No pointer of either kind comes from a raw one
static_assert(!std::constructible_from<ConstAnyPtr, void*>);
static_assert(!std::constructible_from<MutAnyPtr, void*>);

TEST_CASE("A described type has one TypeInfo, for every registry", "[any ptr]")
{
    CHECK(&TypeOf<Gem>() == &TypeOf<Gem>());
    CHECK(&TypeOf<Gem>() != &TypeOf<Pearl>());
    CHECK(TypeOf<Gem>().Id == "test.gem");
    CHECK(TypeOf<Gem>().Name == "Gem");

    TypeRegistry first;
    TypeRegistry second;

    CHECK(first.Register<Gem>() == &TypeOf<Gem>());
    CHECK(second.Register<Gem>() == &TypeOf<Gem>());
}

TEST_CASE("A pointer gives the object back as its type, and null as another", "[any ptr]")
{
    Gem gem;
    const ConstAnyPtr pointer = &gem;

    REQUIRE(pointer);
    CHECK(pointer.Type() == &TypeOf<Gem>());
    CHECK(pointer.TryAs<Gem>() == &gem);
    CHECK(&pointer.As<Gem>() == &gem);
    CHECK_FALSE(pointer.TryAs<Pearl>());

    const MutAnyPtr mutablePointer = &gem;
    mutablePointer.As<Gem>().Facets = 8;
    CHECK(gem.Facets == 8);
    CHECK_FALSE(mutablePointer.TryAs<Pearl>());
}

TEST_CASE("An empty pointer has no type, and gives nothing back", "[any ptr]")
{
    const ConstAnyPtr none;
    CHECK_FALSE(none);
    CHECK_FALSE(none.Type());
    CHECK_FALSE(none.TryAs<Gem>());

    // A null typed pointer is an empty one
    const Gem* missing = nullptr;
    const ConstAnyPtr fromNull = missing;
    CHECK_FALSE(fromNull);
    CHECK_FALSE(fromNull.Type());

    const MutAnyPtr mutableNone;
    CHECK_FALSE(mutableNone.TryAs<Gem>());
}

TEST_CASE("A mutable pointer is a const one too, with the same object", "[any ptr]")
{
    Gem gem;
    const MutAnyPtr changing = &gem;
    const ConstAnyPtr reading = changing;

    CHECK(reading.Type() == changing.Type());
    CHECK(reading.TryAs<Gem>() == &gem);
}

TEST_CASE("A pointer to a runtime type is never taken as a C++ type", "[any ptr]")
{
    TypeRegistry types;
    TypeInfo* script = types.RegisterRuntimeType("test.script", "Script");
    REQUIRE(script);

    // Made only by what registers the type, from what holds its values
    Gem values;
    const ConstAnyPtr pointer = detail::ErasedAccess::Make(*script, &values);

    CHECK(pointer.Type() == script);
    CHECK_FALSE(pointer.TryAs<Gem>());
    CHECK(detail::ErasedAccess::Data(pointer, *script) == &values);
}

TEST_CASE("Data gives nothing and logs for a type that isn't the expected one", "[any ptr]")
{
    const LogCounter errors(LogLevel::Error, "Gem");

    Pearl pearl;
    CHECK_FALSE(detail::ErasedAccess::Data(ConstAnyPtr(&pearl), TypeOf<Gem>()));
    CHECK(errors.Count() == 1);

    CHECK_FALSE(detail::ErasedAccess::Data(ConstAnyPtr(), TypeOf<Gem>()));
    CHECK(errors.Count() == 2);
}
