#include "jolt_runtime.hpp"

#include <Jolt/Jolt.h>

#include <array>
#include <cstdarg>
#include <cstdio>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/Memory.h>
#include <Jolt/RegisterTypes.h>

#include "crimson/core/log.hpp"

namespace crimson
{
    static void LogTrace(const char* format, ...)
    {
        std::array<char, 1024> text{};

        va_list arguments;
        va_start(arguments, format);
        std::vsnprintf(text.data(), text.size(), format, arguments);
        va_end(arguments);

        LOG_WARN("[Jolt] {}", text.data());
    }

#ifdef JPH_ENABLE_ASSERTS
    static bool LogAssert(const char* expression, const char* message, const char* file, JPH::uint line)
    {
        LOG_ERROR("[Jolt] {}:{}: {} {}", file, line, expression, message ? message : "");
        return true;
    }
#endif

    void StartJolt()
    {
        static const bool s_started = []
        {
            JPH::RegisterDefaultAllocator();
            JPH::Trace = LogTrace;
            JPH_IF_ENABLE_ASSERTS(JPH::AssertFailed = LogAssert;)

            JPH::Factory::sInstance = new JPH::Factory();
            JPH::RegisterTypes();
            return true;
        }();

        static_cast<void>(s_started);
    }
}
