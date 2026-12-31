#pragma once
#include <filesystem>
#include <functional>
#include <memory>
#include <span>

#include <crimson/core/embedded_resource.hpp>
#include <crimson/core/events.hpp>
#include <crimson/core/window.hpp>
#include <crimson/renderer/frame_recorder.hpp>
#include <crimson/renderer/resource_manager.hpp>

namespace crimson::editor::ui
{
    // The UI's life in the editor: it owns what draws and feeds the UI, so nothing else has to know what that is. It
    // needs the window and the GPU to outlive it.
    class Host
    {
    public:
        // The theme is applied at the scale, and the layout is kept in the file. The UI's shader
        // includes engine headers, which are in engineResources.
        Host(Window& window, GpuResourceManager& gpu, const std::filesystem::path& layoutFile, std::span<const EmbeddedFile> engineResources,
             float scale = 1.0f);
        ~Host();

        Host(const Host&) = delete;
        Host& operator=(const Host&) = delete;

        // Draws the UI at this scale from the next Build on, with the layout's sizes following it
        void SetScale(float scale);

        // Doesn't mark the event handled, as the rest of the editor wants the same events
        void OnEvent(WindowEvent& event);

        // Builds the UI of a frame: draw is called once, and everything it draws is kept for RecordPass
        void Build(float deltaTime, const std::function<void()>& draw);

        // Records what the last Build drew as a pass of the frame, which clears the target first
        void RecordPass(FrameRecorder& frame, TextureHandle target);
    private:
        struct Impl;
        std::unique_ptr<Impl> m_impl;
    };
}
