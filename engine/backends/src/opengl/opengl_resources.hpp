#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>
#include <new>
#include <glad/glad.h>

#include "crimson/renderer/buffers.hpp"
#include "crimson/renderer/buffer_layout.hpp"
#include "crimson/renderer/frame_recorder.hpp"
#include "crimson/renderer/material_settings.hpp"
#include "crimson/renderer/resource_handles.hpp"
#include "crimson/renderer/shader_variant.hpp"
#include "crimson/renderer/texture.hpp"
#include "crimson/renderer/shader_property_info.hpp"
#include "crimson/renderer/draw_material.hpp"
#include "crimson/renderer/shader_reflection.hpp"

namespace crimson::opengl
{
    struct OpenGLTexture
    {
        GLuint GLHandle = 0; // none for the window's back buffer, which GL has no texture for
        GLenum InternalFormat = GL_RGBA8;

        // What it was created with: its size, and what decides if it can be updated
        TextureInfo Info;

        SurfaceHandle Surface; // that it is the back buffer of, if any
    };

    struct OpenGLVertexBuffer
    {
        BufferLayout Layout;
        size_t Size{};
        GLuint GLHandle{};
        BufferUsage Usage{};
    };

    struct OpenGLIndexBuffer
    {
        size_t Size{};
        GLuint GLHandle{};
        BufferUsage Usage{};
        IndexType Type{};
    };

    // A texture unit the shader samples from, with what has to be bound to it
    struct OpenGLShaderTextureUnit
    {
        PropertyId Texture;
        GLuint Sampler = 0;
        uint32_t Unit = 0;
        bool IsShadowAtlas = false;
    };

    struct OpenGLProgram
    {
        GLuint GLHandle = 0;
        GLint ObjectIndexLocation = -1;
        GLint ViewIndexLocation = -1; // also -1 for a shader that doesn't use the view
        std::vector<OpenGLShaderTextureUnit> TextureUnits;
    };

    struct OpenGLShader
    {
        OpenGLProgram Main;
        OpenGLProgram Depth; // VSMain with PSDepth, or alone, for the passes that only need depth

        ShaderInterface Interface;

        [[nodiscard]] const OpenGLProgram& For(ShaderVariant pass) const { return pass == ShaderVariant::Depth ? Depth : Main; }
    };

    struct OpenGLMaterial
    {
        ShaderHandle Shader = ShaderHandle::Invalid();
        MaterialSettings Settings;

        // The material as the shader's block, and what goes into the buffer when it is dirty
        std::vector<std::byte> Block;
        GLuint GLBufferHandle = 0;
        // The textures it has, by slot
        MaterialTextures Textures;
        bool IsDirty = true;
    };

    // What a window is presented through: the context on the window, and showing what was drawn there
    struct OpenGLSurface
    {
        // Both empty for a window that is never shown, whose back buffer is an ordinary texture
        std::function<void()> MakeCurrent;
        std::function<void(VSync)> Swap;
        TextureHandle BackBuffer;
    };

    struct OpenglResourceTraits
    {
        using VertexBuffer = OpenGLVertexBuffer;
        using IndexBuffer = OpenGLIndexBuffer;
        using Shader = OpenGLShader;
        using Material = OpenGLMaterial;
        using Texture = OpenGLTexture;
        using Surface = OpenGLSurface;

        // What waits for the next frame before it is freed
        using RetiredObject = std::variant<VertexBuffer, IndexBuffer, Shader, Material, Texture>;
    };
}
