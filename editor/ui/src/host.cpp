#include "crimson/editor/ui/host.hpp"

#include <span>
#include <string>

#include <imgui.h>
#include <ImGuizmo.h>

#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/workspace.hpp"
#include "drag_label.hpp"
#include "imgui_platform.hpp"
#include "imgui_renderer.hpp"
#include "rescale.hpp"
#include "theme_style.hpp"
#include "window_resize.hpp"

namespace crimson::editor::ui
{
    struct Host::Impl
    {
        // Owns the ImGui context
        struct ContextOwner
        {
            ContextOwner()
            {
                IMGUI_CHECKVERSION();
                ImGui::CreateContext();
            }

            ~ContextOwner() { ImGui::DestroyContext(); }
            ContextOwner(const ContextOwner&) = delete;
            ContextOwner& operator=(const ContextOwner&) = delete;
        };

        Impl(Window& window, GpuResourceManager& gpu, const std::filesystem::path& layoutFile, std::span<const EmbeddedFile> engineResources,
             float scale)
            : IniPath(layoutFile.string()), Platform(window), Renderer(gpu, engineResources), Scale(scale)
        {
            ImGui::GetIO().IniFilename = IniPath.c_str();
            theme::Apply(scale);
        }

        // ImGui only keeps a pointer to this, so it has to outlive the context
        std::string IniPath;

        // The renderer goes first, while the GPU and the context are there, and the context goes last
        ContextOwner Context;
        ImGuiPlatform Platform;
        ImGuiRenderer Renderer;

        ImVec2 DisplaySize{ 0.0f, 0.0f }; // of the last frame
        float Scale;
    };

    Host::Host(Window& window, GpuResourceManager& gpu, const std::filesystem::path& layoutFile, std::span<const EmbeddedFile> engineResources,
               float scale)
        : m_impl(std::make_unique<Impl>(window, gpu, layoutFile, engineResources, scale))
    {
    }

    Host::~Host() = default;

    void Host::SetScale(float scale)
    {
        if (scale == m_impl->Scale)
            return;

        theme::SetScale(scale);
        RescaleLayout(scale / m_impl->Scale);
        m_impl->Scale = scale;
    }

    void Host::OnEvent(WindowEvent& event)
    {
        m_impl->Platform.OnEvent(event);
    }

    void Host::Build(float deltaTime, const std::function<void()>& draw)
    {
        m_impl->Platform.NewFrame(deltaTime);
        NewFrame();
        FollowWindowSize(m_impl->DisplaySize);
        ImGuizmo::BeginFrame();

        // Before anything takes a drop, so a cancelled drag drops nothing
        drag_drop::CancelOnEscape();
        draw();

        // After everything that can take a drop has said so
        drag_drop::DrawLabel();
        ImGui::Render();
    }

    void Host::RecordPass(FrameRecorder& frame, TextureHandle target)
    {
        // Everything the draw data holds is copied while recording
        m_impl->Renderer.Record(frame, *ImGui::GetDrawData(), PassInfo{
            .Name = "UI",
            .Colors = { target },
            .Clear = { .Flags = ClearFlags::Color,
                       .Color = glm::vec4(theme::AppBackground.R, theme::AppBackground.G, theme::AppBackground.B, 1.0f) }
        });
    }
}
