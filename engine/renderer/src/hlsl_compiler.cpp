#include "crimson/renderer/shader_compiler.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <regex>
#include <string>
#include <utility>

#include <SPIRV/GlslangToSpv.h>
#include <spirv-tools/libspirv.hpp>
#include <spirv-tools/optimizer.hpp>
#include <glslang/Public/ResourceLimits.h>
#include <glslang/Public/ShaderLang.h>

#include "crimson/core/embedded_resource.hpp"
#include "crimson/core/log.hpp"

namespace crimson
{
    namespace
    {
        // Includes resolve relative to the shader's folder, then to the engine's shaders. A shader without a folder or a
        // reader only sees the engine's.
        std::optional<ShaderInclude> ResolveInclude(const std::filesystem::path& directory, const ShaderIncludeReader& reader, std::span<const EmbeddedFile> engineFiles, std::string_view headerName)
        {
            if (!directory.empty() && reader)
            {
                const std::filesystem::path file = directory / headerName;
                if (std::optional<std::string> text = reader(file))
                    return ShaderInclude{ std::string(headerName), file, {}, std::move(*text) };
            }

            std::string enginePath = std::string("shaders/") + std::string(headerName);
            if (const EmbeddedFile* file = FindEmbeddedFile(engineFiles, enginePath))
                return ShaderInclude{ std::string(headerName), {}, std::move(enginePath), std::string(file->Text()) };

            return std::nullopt;
        }

        // Each include is added to the log once
        class ShaderIncluder final : public glslang::TShader::Includer
        {
        public:
            ShaderIncluder(std::filesystem::path directory, const ShaderIncludeReader& reader, std::span<const EmbeddedFile> engineFiles, std::vector<ShaderInclude>& log)
                : m_directory(std::move(directory)), m_reader(reader), m_engineFiles(engineFiles), m_log(log) {}

            IncludeResult* includeLocal(const char* headerName, const char*, size_t) override
            {
                auto resolved = ResolveInclude(m_directory, m_reader, m_engineFiles, headerName);
                if (!resolved)
                    return nullptr;

                IncludeResult* result = MakeResult(headerName, resolved->Text);

                if (std::ranges::find(m_log, headerName, &ShaderInclude::Name) == m_log.end())
                    m_log.push_back(std::move(*resolved));

                return result;
            }

            IncludeResult* includeSystem(const char* headerName, const char* includerName, size_t depth) override
            {
                return includeLocal(headerName, includerName, depth);
            }

            void releaseInclude(IncludeResult* result) override
            {
                if (result)
                {
                    delete static_cast<std::string*>(result->userData);
                    delete result;
                }
            }

        private:
            static IncludeResult* MakeResult(const char* headerName, std::string contents)
            {
                auto* source = new std::string(std::move(contents));
                return new IncludeResult(headerName, source->data(), source->size(), source);
            }

            std::filesystem::path m_directory;
            const ShaderIncludeReader& m_reader;
            std::span<const EmbeddedFile> m_engineFiles;
            std::vector<ShaderInclude>& m_log;
        };

        // What the compile is set to, which is also in shader_compiler::Version, as a different one makes different SPIR-V
        constexpr int kDefaultVersion = 100;
        constexpr EShMessages kMessages = static_cast<EShMessages>(EShMsgSpvRules | EShMsgVulkanRules | EShMsgReadHlsl);
        constexpr glslang::EShTargetClientVersion kClientVersion = glslang::EShTargetVulkan_1_3;
        constexpr glslang::EShTargetLanguageVersion kSpirvVersion = glslang::EShTargetSpv_1_5;
        constexpr spv_target_env kTarget = SPV_ENV_VULKAN_1_3;
        constexpr const char* kEntryPoint = "main";
        constexpr bool kAutoMapLocations = true;

        // Which resources are shifted by how much. StructuredBuffers use t registers but count as storage buffers here.
        struct BindingShift
        {
            glslang::TResourceType Resource;
            uint32_t Shift;
        };

        constexpr std::array<BindingShift, 5> kBindingShifts = { {
            { glslang::EResTexture, shader_bindings::kTextureShift },
            { glslang::EResSsbo, shader_bindings::kTextureShift },
            { glslang::EResSampler, shader_bindings::kSamplerShift },
            { glslang::EResImage, shader_bindings::kStorageShift },
            { glslang::EResUav, shader_bindings::kStorageShift }
        } };

        // The one place the passes are chosen, as their names are part of shader_compiler::Version
        void RegisterPasses(spvtools::Optimizer& optimizer)
        {
            optimizer.RegisterLegalizationPasses();
        }


        void InitializeGlslang()
        {
            // The process stays initialized for the whole run, as shaders can be compiled at any time
            [[maybe_unused]] static const bool initialized = glslang::InitializeProcess();
        }

        // What a stage compiles to: the SPIR-V as glslang emits it, and the same legalized and validated for running
        struct CompiledStage
        {
            std::vector<uint32_t> Interface;
            std::vector<uint32_t> Code;
        };

        // glslang copies a texture passed to a function into a local variable, which Vulkan doesn't allow and which
        // SPIRV-Cross then can't name after the texture. Inlining and copy propagation remove those copies.
        std::optional<std::vector<uint32_t>> Legalize(const std::string& name, const std::vector<uint32_t>& spirv)
        {
            spvtools::Optimizer optimizer(kTarget);
            optimizer.SetMessageConsumer([&name](spv_message_level_t level, const char*, const spv_position_t&, const char* message)
            {
                if (level <= SPV_MSG_ERROR)
                    LOG_ERROR("[Shader] {}: {}", name, message);
            });
            RegisterPasses(optimizer);

            // The input is what is invalid, so only the result is validated, below
            spvtools::OptimizerOptions options;
            options.set_run_validator(false);

            std::vector<uint32_t> legalized;
            if (!optimizer.Run(spirv.data(), spirv.size(), &legalized, options))
            {
                LOG_ERROR("[Shader] Failed to legalize the SPIR-V of '{}'", name);
                return std::nullopt;
            }

            spvtools::SpirvTools tools(kTarget);
            tools.SetMessageConsumer([&name](spv_message_level_t, const char*, const spv_position_t&, const char* message)
            {
                LOG_ERROR("[Shader] {}: {}", name, message);
            });

            if (!tools.Validate(legalized))
            {
                LOG_ERROR("[Shader] The SPIR-V of '{}' is not valid for Vulkan", name);
                return std::nullopt;
            }

            return legalized;
        }

        std::optional<CompiledStage> CompileStage(const std::string& name, const std::string& source, const std::filesystem::path& includeDirectory, std::span<const EmbeddedFile> engineFiles, const ShaderIncludeReader& reader, std::vector<ShaderInclude>& includes, EShLanguage stage, const char* entryPoint)
        {
            const char* sourceData = source.data();
            const int sourceLength = static_cast<int>(source.size());
            const char* sourceName = name.c_str();

            glslang::TShader shader(stage);
            shader.setStringsWithLengthsAndNames(&sourceData, &sourceLength, &sourceName, 1);
            shader.setEnvInput(glslang::EShSourceHlsl, stage, glslang::EShClientVulkan, kDefaultVersion);
            shader.setEnvClient(glslang::EShClientVulkan, kClientVersion);
            // Not 1.6, where discard and clip become a demote to a helper invocation, which GLSL for OpenGL can't do
            shader.setEnvTarget(glslang::EShTargetSpv, kSpirvVersion);
            shader.setEntryPoint(kEntryPoint);
            shader.setSourceEntryPoint(entryPoint);
            shader.setAutoMapLocations(kAutoMapLocations);

            for (const auto& [resource, shift] : kBindingShifts)
                shader.setShiftBinding(resource, shift);

            ShaderIncluder includer(includeDirectory, reader, engineFiles, includes);

            if (!shader.parse(GetDefaultResources(), kDefaultVersion, false, kMessages, includer))
            {
                LOG_ERROR("[Shader] {}", shader.getInfoLog());
                return std::nullopt;
            }

            glslang::TProgram program;
            program.addShader(&shader);

            if (!program.link(kMessages) || !program.mapIO())
            {
                LOG_ERROR("[Shader] {}", program.getInfoLog());
                return std::nullopt;
            }

            CompiledStage compiled;
            glslang::GlslangToSpv(*program.getIntermediate(stage), compiled.Interface);

            auto legalized = Legalize(name, compiled.Interface);
            if (!legalized)
                return std::nullopt;

            compiled.Code = std::move(*legalized);
            return compiled;
        }
    }

    namespace shader_compiler
    {
        std::string_view Version()
        {
            static const std::string version = [] {
                const glslang::Version compiler = glslang::GetVersion();
                std::string text = std::format("glslang {}.{}.{} {}; {}; input {}, messages {}, client {}, spirv {}, target {}, entry {}, auto map {}",
                                                  compiler.major, compiler.minor, compiler.patch, compiler.flavor ? compiler.flavor : "",
                                                  spvSoftwareVersionDetailsString(), kDefaultVersion, static_cast<int>(kMessages),
                                                  static_cast<int>(kClientVersion), static_cast<int>(kSpirvVersion),
                                                  static_cast<int>(kTarget), kEntryPoint, kAutoMapLocations);

                for (const auto& [resource, shift] : kBindingShifts)
                    text += std::format("; binding {} {}", static_cast<int>(resource), shift);

                // The passes the legalization runs, as they are part of what it makes
                spvtools::Optimizer optimizer(kTarget);
                RegisterPasses(optimizer);
                for (const char* pass : optimizer.GetPassNames())
                    text += std::format("; pass {}", pass);

                return text;
            }();

            return version;
        }

        std::optional<ShaderBinary> Compile(const std::string& name, const std::string& source, const std::filesystem::path& includeDirectory, std::span<const EmbeddedFile> engineFiles, const ShaderIncludeReader& reader, std::vector<ShaderInclude>* includes)
        {
            InitializeGlslang();

            std::vector<ShaderInclude> included;
            auto vertex = CompileStage(name, source, includeDirectory, engineFiles, reader, included, EShLangVertex, "VSMain");
            auto pixel = CompileStage(name, source, includeDirectory, engineFiles, reader, included, EShLangFragment, "PSMain");

            // Only when it is there, as glslang reports a missing entry point as an error
            static const std::regex kDepthEntryPoint(R"(\bvoid\s+PSDepth\s*\()");
            std::optional<CompiledStage> pixelDepth = CompiledStage();
            if (std::regex_search(source, kDepthEntryPoint))
                pixelDepth = CompileStage(name, source, includeDirectory, engineFiles, reader, included, EShLangFragment, "PSDepth");

            if (includes)
                *includes = std::move(included);

            if (!vertex || !pixel || !pixelDepth)
                return std::nullopt;

            return ShaderBinary{
                std::move(vertex->Code), std::move(pixel->Code), ParseAnnotations(source), std::move(pixelDepth->Code),
                std::move(vertex->Interface), std::move(pixel->Interface), std::move(pixelDepth->Interface)
            };
        }
    }
}
