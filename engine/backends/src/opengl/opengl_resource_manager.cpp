#include "opengl_resource_manager.hpp"

#include <algorithm>
#include <string_view>

#include "spirv_to_glsl.hpp"
#include "utils.hpp"
#include "crimson/core/log.hpp"
#include "crimson/renderer/update_validation.hpp"

namespace crimson::opengl
{
    namespace
    {
        // Deletes what a retired object owns
        struct GlRelease
        {
            void operator()(OpenGLVertexBuffer& buffer) const { glDeleteBuffers(1, &buffer.GLHandle); }
            void operator()(OpenGLIndexBuffer& buffer) const { glDeleteBuffers(1, &buffer.GLHandle); }

            void operator()(OpenGLShader& shader) const
            {
                glDeleteProgram(shader.Main.GLHandle);
                glDeleteProgram(shader.Depth.GLHandle);
            }

            void operator()(OpenGLMaterial& material) const
            {
                if (material.GLBufferHandle != 0)
                    glDeleteBuffers(1, &material.GLBufferHandle);
            }

            void operator()(OpenGLTexture& texture) const { glDeleteTextures(1, &texture.GLHandle); }

            // Its attachments were retired as textures
            void operator()(OpenGLRenderTarget& target) const { glDeleteFramebuffers(1, &target.FrameBufferHandle); }
        };
    }

    // The rows of the data are tightly packed, whatever their width, which the default row alignment of 4 would break
    static void UploadTexels(const OpenGLTexture& texture, const TextureRegion& region, const void* data)
    {
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

        glTextureSubImage2D(
            texture.GLHandle, 0,
            static_cast<GLint>(region.X), static_cast<GLint>(region.Y),
            static_cast<GLsizei>(region.Width), static_cast<GLsizei>(region.Height),
            utils::GetGLUploadFormat(texture.Info.Format),
            utils::GetGLUploadType(texture.Info.Format),
            data
        );

        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    }

    // Gives the buffer new storage before writing to it, so a draw that still reads the old one isn't waited for
    static void ReplaceBufferContents(GLuint buffer, size_t size, BufferUsage usage, std::span<const std::byte> data)
    {
        if (const auto error = ValidateBufferUpdate(usage, size, data.size()))
        {
            LOG_ERROR("[OpenGL] {}", *error);
            return;
        }

        glNamedBufferData(buffer, static_cast<GLsizeiptr>(size), nullptr, utils::GetGLBufferUsage(usage));
        glNamedBufferSubData(buffer, 0, static_cast<GLsizeiptr>(data.size()), data.data());
    }

    OpenGLResourceManager::OpenGLResourceManager()
    {
        const auto createSampler = [](GLint filter, GLint addressMode, bool compare)
        {
            GLuint sampler = 0;
            glCreateSamplers(1, &sampler);
            glSamplerParameteri(sampler, GL_TEXTURE_MIN_FILTER, filter == GL_LINEAR ? GL_LINEAR_MIPMAP_LINEAR : GL_NEAREST_MIPMAP_NEAREST);
            glSamplerParameteri(sampler, GL_TEXTURE_MAG_FILTER, filter);
            glSamplerParameteri(sampler, GL_TEXTURE_WRAP_S, addressMode);
            glSamplerParameteri(sampler, GL_TEXTURE_WRAP_T, addressMode);
            glSamplerParameteri(sampler, GL_TEXTURE_WRAP_R, addressMode);

            if (compare)
            {
                glSamplerParameteri(sampler, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
                glSamplerParameteri(sampler, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
            }

            return sampler;
        };

        m_linearWrapSampler = createSampler(GL_LINEAR, GL_REPEAT, false);
        m_linearClampSampler = createSampler(GL_LINEAR, GL_CLAMP_TO_EDGE, false);
        m_pointClampSampler = createSampler(GL_NEAREST, GL_CLAMP_TO_EDGE, false);
        m_shadowCompareSampler = createSampler(GL_LINEAR, GL_CLAMP_TO_EDGE, true);

        constexpr uint32_t white = 0xFFFFFFFF;

        const TextureInfo defaultInfo{ .Width = 1, .Height = 1, .Format = TextureFormat::RGBA8, .Usage = TextureUsage::Sampled };
        m_defaultTexture = CreateTexture(defaultInfo, &white);
    }

    GLuint OpenGLResourceManager::GetSharedSampler(std::string_view name) const
    {
        if (name == "LinearClamp") return m_linearClampSampler;
        if (name == "PointClamp") return m_pointClampSampler;
        if (name == "ShadowCompare") return m_shadowCompareSampler;
        return m_linearWrapSampler;
    }

    VertexBufferHandle OpenGLResourceManager::CreateVertexBuffer(const VertexBufferInfo &info, const void* data)
    {
        OpenGLVertexBuffer vbo {
            .Layout = info.Layout,
            .Size = info.Size,
            .Usage = info.Usage,
        };

        glCreateBuffers(1, &vbo.GLHandle);
        glNamedBufferData(vbo.GLHandle, static_cast<GLsizeiptr>(info.Size), data, utils::GetGLBufferUsage(vbo.Usage));

        return m_vertexBuffers.Register(vbo);
    }

    void OpenGLResourceManager::UpdateVertexBuffer(VertexBufferHandle handle, std::span<const std::byte> data)
    {
        const OpenGLVertexBuffer* vbo = m_vertexBuffers.Find(handle);

        if (!vbo)
        {
            LOG_ERROR("[OpenGL] The vertex buffer to update doesn't exist");
            return;
        }

        ReplaceBufferContents(vbo->GLHandle, vbo->Size, vbo->Usage, data);
    }

    void OpenGLResourceManager::DestroyVertexBuffer(VertexBufferHandle handle)
    {
        std::erase_if(m_vertexArrays, [&](const auto& entry)
        {
            if (entry.first.VertexBuffer != handle)
                return false;

            glDeleteVertexArrays(1, &entry.second);
            return true;
        });

        Retire(m_vertexBuffers, handle);
    }

    IndexBufferHandle OpenGLResourceManager::CreateIndexBuffer(const IndexBufferInfo &info, const void *data)
    {
        OpenGLIndexBuffer ibo {
            .Size = info.Size,
            .Usage = info.Usage,
            .Type = info.Type,
        };

        glCreateBuffers(1, &ibo.GLHandle);
        glNamedBufferData(ibo.GLHandle, static_cast<GLsizeiptr>(info.Size), data, utils::GetGLBufferUsage(ibo.Usage));

        return m_indexBuffers.Register(ibo);
    }

    void OpenGLResourceManager::UpdateIndexBuffer(IndexBufferHandle handle, std::span<const std::byte> data)
    {
        const OpenGLIndexBuffer* ibo = m_indexBuffers.Find(handle);

        if (!ibo)
        {
            LOG_ERROR("[OpenGL] The index buffer to update doesn't exist");
            return;
        }

        ReplaceBufferContents(ibo->GLHandle, ibo->Size, ibo->Usage, data);
    }

    void OpenGLResourceManager::DestroyIndexBuffer(IndexBufferHandle handle)
    {
        std::erase_if(m_vertexArrays, [&](const auto& entry)
        {
            if (entry.first.IndexBuffer != handle)
                return false;

            glDeleteVertexArrays(1, &entry.second);
            return true;
        });

        Retire(m_indexBuffers, handle);
    }

    GLuint OpenGLResourceManager::GetOrCreateVertexArray(VertexBufferHandle vertexBufferHandle, IndexBufferHandle indexBufferHandle)
    {
        auto [it, inserted] = m_vertexArrays.try_emplace(VertexArrayKey{ vertexBufferHandle, indexBufferHandle }, 0);

        if (!inserted)
            return it->second;

        GLuint vao = 0;
        glCreateVertexArrays(1, &vao);
        it->second = vao;

        auto& vertexBuffer = m_vertexBuffers.Get(vertexBufferHandle);
        auto& indexBuffer = m_indexBuffers.Get(indexBufferHandle);

        glVertexArrayElementBuffer(vao,indexBuffer.GLHandle);

        uint32_t location = 0;

        for (const auto& element : vertexBuffer.Layout)
        {
            glEnableVertexArrayAttrib(vao,location);

            const bool isBytes = element.Type == ShaderDataType::UByte4Norm;
            const ShaderScalar scalar = shader_data::Scalar(element.Type);

            if (!isBytes && scalar != ShaderScalar::Float)
            {
                // Integers stay integers for the shader
                glVertexArrayAttribIFormat(
                    vao,
                    location,
                    static_cast<GLint>(element.ComponentCount()),
                    scalar == ShaderScalar::Int ? GL_INT : GL_UNSIGNED_INT,
                    element.Offset
                );
            }
            else
            {
                glVertexArrayAttribFormat(
                    vao,
                    location,
                    static_cast<GLint>(element.ComponentCount()),
                    isBytes ? GL_UNSIGNED_BYTE : GL_FLOAT,
                    isBytes ? GL_TRUE : GL_FALSE,
                    element.Offset
                );
            }

            glVertexArrayVertexBuffer(
                vao,
                0,
                vertexBuffer.GLHandle,
                0,
                static_cast<GLsizei>(vertexBuffer.Layout.GetStride())
            );

            glVertexArrayAttribBinding(
                vao,
                location,
                0
            );

            location++;
        }

        return vao;
    }

    std::optional<OpenGLProgram> OpenGLResourceManager::LinkProgram(std::span<const uint32_t> vertexSpirv, std::span<const uint32_t> pixelSpirv) const
    {
        std::vector<GlslTextureUnit> textureUnits;

        const auto vertexSource = TranslateSpirvToGlsl(vertexSpirv, textureUnits);
        if (!vertexSource) return std::nullopt;

        // No pixel stage is fine for a depth program, as depth comes from the vertex shader
        std::optional<std::string> fragmentSource;
        if (!pixelSpirv.empty())
        {
            fragmentSource = TranslateSpirvToGlsl(pixelSpirv, textureUnits);
            if (!fragmentSource) return std::nullopt;
        }

        std::vector<GLuint> stages;
        const auto deleteStages = [&stages] { for (const GLuint stage : stages) glDeleteShader(stage); };

        stages.push_back(CompileShader(GL_VERTEX_SHADER, *vertexSource));
        if (fragmentSource)
            stages.push_back(CompileShader(GL_FRAGMENT_SHADER, *fragmentSource));

        if (std::ranges::contains(stages, 0u))
        {
            deleteStages();
            return std::nullopt;
        }

        GLuint program = glCreateProgram();
        for (const GLuint stage : stages)
            glAttachShader(program, stage);
        glLinkProgram(program);
        deleteStages();

        GLint success = 0;
        glGetProgramiv(program, GL_LINK_STATUS, &success);
        if (!success)
        {
            char log[2048];
            glGetProgramInfoLog(program, sizeof(log), nullptr, log);
            LOG_ERROR("Shader link error: {}", log);

            glDeleteProgram(program);
            return std::nullopt;
        }

        OpenGLProgram result{ .GLHandle = program };
        result.ObjectIndexLocation = glGetUniformLocation(program, fmt::format("{}.ObjectIndex", kDrawUniformName).c_str());
        result.ViewIndexLocation = glGetUniformLocation(program, fmt::format("{}.ViewIndex", kDrawUniformName).c_str());

        for (const GlslTextureUnit& unit : textureUnits)
        {
            result.TextureUnits.push_back({
                .Texture = PropertyId(unit.Texture),
                .Sampler = GetSharedSampler(unit.Sampler),
                .Unit = unit.Unit,
                .IsShadowAtlas = unit.Texture == "ShadowAtlas"
            });
        }

        return result;
    }

    ShaderHandle OpenGLResourceManager::CreateShader(const ShaderBinary& binary)
    {
        auto shaderInterface = ReflectShaderInterface(binary);
        if (!shaderInterface) return ShaderHandle::Invalid();

        std::optional<OpenGLProgram> main = LinkProgram(binary.Vertex, binary.Pixel);
        if (!main) return ShaderHandle::Invalid();

        std::optional<OpenGLProgram> depth = LinkProgram(binary.Vertex, binary.PixelDepth);
        if (!depth)
        {
            glDeleteProgram(main->GLHandle);
            return ShaderHandle::Invalid();
        }

        OpenGLShader shader{ .Main = std::move(*main), .Depth = std::move(*depth) };
        shader.Interface = std::move(*shaderInterface);

        return m_shaders.Register(std::move(shader));
    }

    void OpenGLResourceManager::DestroyShader(ShaderHandle handle)
    {
        Retire(m_shaders, handle);
    }

    MaterialHandle OpenGLResourceManager::CreateMaterial(ShaderHandle shaderHandle, const MaterialSettings& settings)
    {
        const OpenGLShader& shader = m_shaders.Get(shaderHandle);
        if (!shader.Main.GLHandle)
        {
            LOG_ERROR("Cannot create material form invalid ShaderHandle!");
            return MaterialHandle::Invalid();
        }

        OpenGLMaterial mat;
        mat.Shader = shaderHandle;
        mat.Settings = settings;
        mat.UniformDataSize = shader.Interface.MaterialBlockSize;

        if (mat.UniformDataSize > 0)
        {
            glCreateBuffers(1, &mat.GLBufferHandle);
            glNamedBufferData(mat.GLBufferHandle, static_cast<GLsizeiptr>(mat.UniformDataSize), nullptr, GL_DYNAMIC_DRAW);
            mat.UniformData = std::make_unique<std::byte[]>(mat.UniformDataSize);
        }

        return m_materials.Register(std::move(mat));
    }

    void OpenGLResourceManager::DestroyMaterial(MaterialHandle handle)
    {
        Retire(m_materials, handle);
    }

    void OpenGLResourceManager::SetMaterialTexture(MaterialHandle material, std::string_view name, TextureHandle texture)
    {
        OpenGLMaterial& mat = m_materials.Get(material);
        if (mat.Shader == ShaderHandle::Invalid())
        {
            LOG_WARN("Invalid MaterialHandle in SetMaterialTexture!");
            return;
        }

        const OpenGLShader& shader = m_shaders.Get(mat.Shader);
        auto it = shader.Interface.Textures.find(PropertyId(name));
        if (it == shader.Interface.Textures.end())
        {
            LOG_WARN("Texture property '{}' not found in Shader!", name);
            return;
        }

        if (texture)
            mat.Textures.insert_or_assign(it->first, texture);
        else
            mat.Textures.erase(it->first);
    }

    void OpenGLResourceManager::SetMaterialPropertyByNameImpl(MaterialHandle handle, std::string_view name, std::span<const std::byte> data)
    {
        OpenGLMaterial& mat = m_materials.Get(handle);
        if (mat.Shader == ShaderHandle::Invalid())
        {
            LOG_WARN("Invalid MaterialHandle in SetMaterialPropertyByNameImpl!");
            return;
        }

        const OpenGLShader& shader = m_shaders.Get(mat.Shader);

        auto it = shader.Interface.Properties.find(PropertyId(name));
        if (it == shader.Interface.Properties.end())
        {
            LOG_WARN("Uniform property '{}' not found in Shader!", name);
            return;
        }

        const auto& propInfo = it->second;

        if (data.size() > propInfo.Size)
        {
            LOG_WARN("Data size ({}) exceeds property size ({}) for '{}'!", data.size(), propInfo.Size, name);
            return;
        }

        if (!mat.UniformData || (propInfo.Offset + data.size() > mat.UniformDataSize))
        {
            LOG_ERROR("Material buffer overflow writing property '{}'!", name);
            return;
        }

        std::copy_n(data.data(), data.size(), mat.UniformData.get() + propInfo.Offset);
        mat.IsDirty = true;
    }

    GLuint OpenGLResourceManager::CompileShader(GLenum type, std::string_view source)
    {
        GLuint shader = glCreateShader(type);

        const char* src = source.data();
        GLint length = static_cast<GLint>(source.size());
        glShaderSource(shader,1, &src, &length);
        glCompileShader(shader);
        GLint success = 0;
        glGetShaderiv(shader, GL_COMPILE_STATUS, &success);

        if (!success)
        {
            char log[2048];
            glGetShaderInfoLog(
                shader,
                sizeof(log),
                nullptr,
                log
            );

            glDeleteShader(shader);
            LOG_ERROR("Shader compile error: {}", log);
            return 0;
        }

        return shader;
    }

    TextureHandle OpenGLResourceManager::CreateTexture(const TextureInfo& info, const void* data)
    {
        OpenGLTexture tex{};
        tex.InternalFormat = utils::GetGLInternalFormat(info.Format);
        tex.Info = info;

        glCreateTextures(GL_TEXTURE_2D, 1, &tex.GLHandle);

        const auto mipLevels = static_cast<GLsizei>(info.MipLevels > 0 ? info.MipLevels : 1);
        glTextureStorage2D(tex.GLHandle, mipLevels, tex.InternalFormat, static_cast<GLsizei>(info.Width), static_cast<GLsizei>(info.Height));

        if (data != nullptr)
        {
            UploadTexels(tex, TextureRegion{ 0, 0, info.Width, info.Height }, data);

            if (mipLevels > 1)
                glGenerateTextureMipmap(tex.GLHandle);
        }

        glTextureParameteri(tex.GLHandle, GL_TEXTURE_MIN_FILTER, mipLevels > 1 ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
        glTextureParameteri(tex.GLHandle, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTextureParameteri(tex.GLHandle, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTextureParameteri(tex.GLHandle, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

        return m_textures.Register(tex);
    }

    void OpenGLResourceManager::UpdateTexture(TextureHandle handle, const TextureRegion& region, const void* data)
    {
        const OpenGLTexture* texture = m_textures.Find(handle);

        if (!texture)
        {
            LOG_ERROR("[OpenGL] The texture to update doesn't exist");
            return;
        }

        if (const auto error = ValidateTextureUpdate(texture->Info, region))
        {
            LOG_ERROR("[OpenGL] {}", *error);
            return;
        }

        if (region.IsEmpty())
            return;

        UploadTexels(*texture, region, data);
    }

    void OpenGLResourceManager::DestroyTexture(TextureHandle handle)
    {
        Retire(m_textures, handle);
    }

    std::vector<std::byte> OpenGLResourceManager::ReadColorPixels(TextureHandle handle)
    {
        const OpenGLTexture& tex = m_textures.Get(handle);

        if (tex.InternalFormat != GL_RGBA8 && tex.InternalFormat != GL_SRGB8_ALPHA8)
        {
            LOG_ERROR("[OpenGL] Only RGBA8 textures can be read back");
            return {};
        }

        std::vector<std::byte> pixels(static_cast<size_t>(tex.Info.Width) * tex.Info.Height * 4);
        glGetTextureImage(tex.GLHandle, 0, GL_RGBA, GL_UNSIGNED_BYTE, static_cast<GLsizei>(pixels.size()), pixels.data());
        return pixels;
    }

    RenderTargetHandle OpenGLResourceManager::CreateRenderTarget(const RenderTargetInfo& info)
    {
        OpenGLRenderTarget rt{};
        rt.Width  = info.Width;
        rt.Height = info.Height;

        glCreateFramebuffers(1, &rt.FrameBufferHandle);

        std::vector<GLenum> drawBuffers;
        drawBuffers.reserve(info.ColorFormats.size());

        for (std::size_t i = 0; i < info.ColorFormats.size(); ++i)
        {
            const TextureInfo colorInfo {
                .Width = info.Width, .Height = info.Height,
                .Format = info.ColorFormats[i],
                .Usage = TextureUsage::ColorAttachment | TextureUsage::Sampled,
                .MipLevels = 1,
            };

            const TextureHandle colorHandle = CreateTexture(colorInfo, nullptr);
            rt.ColorAttachments.push_back(colorHandle);

            const GLenum attachment = GL_COLOR_ATTACHMENT0 + static_cast<GLenum>(i);
            glNamedFramebufferTexture(rt.FrameBufferHandle, attachment, m_textures.Get(colorHandle).GLHandle, 0);
            drawBuffers.push_back(attachment);
        }

        if (info.DepthFormat)
        {
            const TextureInfo depthInfo {
                .Width = info.Width, .Height = info.Height,
                .Format = *info.DepthFormat,
                .Usage = TextureUsage::DepthStencilAttachment,
                .MipLevels = 1,
            };

            const TextureHandle depthHandle = CreateTexture(depthInfo, nullptr);
            rt.DepthAttachment = depthHandle;

            const GLenum attachment = utils::HasStencil(*info.DepthFormat) ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT;
            glNamedFramebufferTexture(rt.FrameBufferHandle, attachment, m_textures.Get(depthHandle).GLHandle, 0);
        }

        if (drawBuffers.empty())
        {
            glNamedFramebufferDrawBuffer(rt.FrameBufferHandle, GL_NONE);
            glNamedFramebufferReadBuffer(rt.FrameBufferHandle, GL_NONE);
        }
        else
        {
            glNamedFramebufferDrawBuffers(rt.FrameBufferHandle, static_cast<GLsizei>(drawBuffers.size()), drawBuffers.data());
        }

        if (glCheckNamedFramebufferStatus(rt.FrameBufferHandle, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        {
            LOG_ERROR("Framebuffer incomplete!");
            for (auto h : rt.ColorAttachments) DestroyTexture(h);
            if (rt.DepthAttachment) DestroyTexture(rt.DepthAttachment);
            glDeleteFramebuffers(1, &rt.FrameBufferHandle);
            return RenderTargetHandle::Invalid();
        }

        return m_renderTargets.Register(std::move(rt));
    }

    void OpenGLResourceManager::DestroyRenderTarget(RenderTargetHandle handle)
    {
        const OpenGLRenderTarget* rt = m_renderTargets.Find(handle);

        if (!rt)
            return;

        for (auto h : rt->ColorAttachments) DestroyTexture(h);
        if (rt->DepthAttachment) DestroyTexture(rt->DepthAttachment);

        Retire(m_renderTargets, handle);
    }

    TextureHandle OpenGLResourceManager::GetColorAttachment(RenderTargetHandle handle, uint32_t index) const
    {
        return m_renderTargets.Get(handle).ColorAttachments.at(index);
    }

    std::optional<TextureHandle> OpenGLResourceManager::GetDepthAttachment(RenderTargetHandle handle) const
    {
        return m_renderTargets.Get(handle).DepthAttachment;
    }

    OpenGLResourceManager::~OpenGLResourceManager()
    {
        // The backend is destroyed before its window, so the context is still current
        ReleaseAllRetired(GlRelease{});
    }

    void OpenGLResourceManager::ReleaseRetired()
    {
        ReleaseAllRetired(GlRelease{});
    }
}
