#include "pictures/stage.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <crimson/editor/editor_paths.hpp>
#include <crimson/editor/recent_projects.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/scene/entity.hpp>

#include "support/imgui_items.hpp"

namespace fs = std::filesystem;

namespace crimson::pictures
{
    OpenedWindow Stage::NotingDesktop::OpenWindow(const WindowData& data)
    {
        OpenedWindow opened = m_desktop.OpenWindow(data);
        m_surface = opened.Surface;
        return opened;
    }

    Stage::Stage(backends::SDLDesktop& desktop, const fs::path& folder, glm::uvec2 size)
        : m_desktop(desktop), m_folder(folder), m_size(size)
    {
        fs::remove_all(m_folder);
        fs::create_directories(m_folder);
    }

    void Stage::ShowProjectManager(std::initializer_list<Sample> recent)
    {
        editor::RecentProjects projects(editor::paths::UserConfigFolder() / "recent_projects.json");

        for (const Sample sample : recent)
        {
            const auto project = Project::Load(MakeProject(sample, m_folder));
            if (!project)
                throw std::runtime_error(project.error());

            projects.Add(*project);
        }

        Start({});
    }

    void Stage::OpenProject(Sample sample)
    {
        Start(MakeProject(sample, m_folder));
    }

    void Stage::CloseProject()
    {
        m_app->Services().CloseProject();
        RunFrames(1);

        // The project manager sized the window for itself
        Resize(m_size);
    }

    Stage::Gallery::Gallery(NotingDesktop& desktop, const fs::path& layoutFile, glm::uvec2 size, void (*draw)())
        : Opened(desktop.OpenWindow({ "Crimson gallery", size.x, size.y })),
          Ui(*Opened.Window, desktop.Gpu(), layoutFile, GetEngineResources()), Draw(draw)
    {
        Opened.Window->SetEventCallback([this](Event& event) { Ui.OnEvent(event); });
    }

    void Stage::ShowGallery(void (*draw)())
    {
        m_gallery.emplace(m_desktop, m_folder / "imgui.ini", m_size, draw);
        RunFrames(3);

        if (m_gallery->Opened.Window->PixelSize() != m_size)
            throw std::runtime_error(std::format("The window can't be {}x{} on this screen", m_size.x, m_size.y));
    }

    void Stage::Start(const fs::path& project)
    {
        m_app.emplace(m_desktop, GetEngineResources(), project);

        // The editor sized the window for itself, and this is before the first frame, which lays the panels out
        Window& window = m_app->Services().AppWindow;
        window.Restore();

        // Some window managers ignore the editor's smallest size, and what a smaller window shows is pictured too
        window.SetMinimumSize(0, 0);
        RunFrames(1);
        Resize(m_size);
    }

    void Stage::Resize(glm::uvec2 size)
    {
        Window& window = m_app->Services().AppWindow;
        window.SetSize(size.x, size.y);
        RunFrames(3);

        if (window.PixelSize() != size)
            throw std::runtime_error(std::format("The window can't be {}x{} on this screen", size.x, size.y));

        m_size = size;
    }

    editor::ProjectSessionMode& Stage::Session()
    {
        auto* session = m_app ? dynamic_cast<editor::ProjectSessionMode*>(&m_app->CurrentMode()) : nullptr;
        if (!session)
            throw std::runtime_error("No project is open");

        return *session;
    }

    void Stage::SelectEntity(std::string_view name)
    {
        editor::ProjectSession& session = Session().GetSession();
        std::vector<ConstEntity> open{ session.GetTop() };

        while (!open.empty())
        {
            const ConstEntity entity = open.back();
            open.pop_back();

            if (const auto* named = entity.TryGet<NameComponent>(); named && named->Name == name)
            {
                session.SelectEntity(entity);
                RunFrames(3);
                return;
            }

            for (const entt::entity child : entity.Get<RelationshipComponent>().Children)
                open.emplace_back(child, entity.GetEntities());
        }

        throw std::runtime_error(std::format("The scene has no entity named {}", name));
    }

    AssetID Stage::FindAsset(std::string_view path)
    {
        const AssetID id = Session().GetSession().GetAssets().Database().FindId(path);
        if (!id)
            throw std::runtime_error(std::format("The project has no asset {}", path));

        return id;
    }

    void Stage::SelectAsset(std::string_view path)
    {
        Session().GetSession().SelectAsset(FindAsset(path));
        RunFrames(3);
    }

    void Stage::ShowAsset(std::string_view path)
    {
        Session().GetContext().ShowAsset(FindAsset(path));

        // The highlight it puts on the asset lasts 1.5 s. Settle waits for its end, so what a scenario does next counts too.
        m_highlightEnd = std::chrono::steady_clock::now() + std::chrono::milliseconds(1600);
        RunFrames(3);
    }

    void Stage::ShowPanel(std::string_view title)
    {
        const auto panels = Session().GetWorkspace().Panels();
        const auto found = std::ranges::find_if(panels, [title](const auto& panel) { return panel->Info().Title == title; });
        if (found == panels.end())
            throw std::runtime_error(std::format("There is no panel {}", title));

        (*found)->Show();
        RunFrames(3);
    }

    void Stage::Point(ImGuiID item)
    {
        ImGuiContext& context = *ImGui::GetCurrentContext();
        ImGuiWindow* const focused = context.NavWindow;
        const ImGuiID focusedItem = context.NavId;

        // ImGui only keeps where an item is for the focused one of a window, so the item is focused in each window until one
        // of them has it
        for (ImGuiWindow* window : std::vector<ImGuiWindow*>(context.Windows.begin(), context.Windows.end()))
        {
            if (!window->Active)
                continue;

            for (ImRect& rect : window->NavRectRel)
                rect = ImRect();

            ImGui::SetFocusID(item, window);
            RunFrames(1);

            for (const ImRect& rect : window->NavRectRel)
            {
                if (rect.GetWidth() <= 0.0f)
                    continue;

                const ImVec2 center = ImGui::WindowRectRelToAbs(window, rect).GetCenter();
                context.NavWindow = focused;
                context.NavId = focusedItem;

                ImGui::GetIO().AddMousePosEvent(center.x, center.y);
                RunFrames(3);

                if (context.HoveredId != item)
                    throw std::runtime_error("The item to point at is covered");

                return;
            }
        }

        throw std::runtime_error("There is no item to point at");
    }

    void Stage::PointAt(glm::vec2 position)
    {
        ImGui::GetIO().AddMousePosEvent(position.x, position.y);
        RunFrames(3);
    }

    void Stage::SetPanelWidth(std::string_view title, float width)
    {
        const std::string name(title);
        const ImGuiWindow* panel = ImGui::FindWindowByName(name.c_str());
        if (!panel || !panel->DockNode)
            throw std::runtime_error(std::format("There is no docked panel {}", title));

        // Up to the node that stands beside the others, which is what the width is of
        ImGuiDockNode* column = panel->DockNode;
        while (column->ParentNode && column->ParentNode->SplitAxis != ImGuiAxis_X)
            column = column->ParentNode;

        ImGui::DockBuilderSetNodeSize(column->ID, ImVec2(width, column->Size.y));
        RunFrames(3);

        if (std::abs(panel->Size.x - width) > 1.0f)
            throw std::runtime_error(std::format("The panel {} can't be {} wide", title, width));
    }

    void Stage::DragOnto(ImGuiID item, ImGuiID target, ImVec2 offset)
    {
        ImGuiIO& io = ImGui::GetIO();

        Point(target);
        const ImVec2 to(io.MousePos.x + offset.x, io.MousePos.y + offset.y);

        Point(item);
        const ImVec2 from = io.MousePos;

        io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        RunFrames(2);

        constexpr int kSteps = 8;
        for (int step = 1; step <= kSteps; ++step)
        {
            const float t = static_cast<float>(step) / kSteps;
            io.AddMousePosEvent(from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t);
            RunFrames(1);
        }

        RunFrames(3);
    }

    void Stage::RightClick(ImGuiID item)
    {
        Point(item);

        for (const bool down : { true, false })
        {
            ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Right, down);
            RunFrames(3);
        }
    }

    void Stage::Press(ImGuiID item, std::string_view what)
    {
        ImGui::ActivateItemByID(item);
        RunFrames(1);

        // ImGui says nothing about an id that no item has
        if (ImGui::GetCurrentContext()->LastActiveId != item)
            throw std::runtime_error(std::format("There is nothing to press: {}", what));

        RunFrames(3);
    }

    void Stage::RunFrames(int count)
    {
        for (int i = 0; i < count; ++i)
        {
            m_desktop.PollEvents();

            if (m_gallery)
            {
                Renderer& renderer = *m_desktop.Graphics().Renderer;
                m_gallery->Ui.Build(1.0f / 60.0f, m_gallery->Draw);

                FrameRecorder frame = renderer.BeginRecording();
                m_gallery->Ui.RecordPass(frame, frame.Present(m_desktop.LastSurface(), m_size, VSync::Off));
                renderer.Submit(std::move(frame));
            }
            else
            {
                m_app->RunFrame();
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }

    void Stage::Run(float seconds)
    {
        const auto end = std::chrono::steady_clock::now() + std::chrono::duration<float>(seconds);

        while (std::chrono::steady_clock::now() < end)
            RunFrames(1);
    }

    void Stage::Settle()
    {
        Run(0.5f);

        while (std::chrono::steady_clock::now() < m_highlightEnd)
            RunFrames(1);
    }

    Picture Stage::Capture()
    {
        GraphicsBackend& graphics = m_desktop.Graphics();

        // Only to be given the back buffer, so this frame is never submitted
        FrameRecorder frame = graphics.Renderer->BeginRecording();
        const TextureHandle backBuffer = frame.Present(m_desktop.LastSurface(), m_size, VSync::Off);

        Picture picture{ m_size, graphics.GPUResources->ReadColorPixels(backBuffer) };
        TurnUpright(picture);
        return picture;
    }

    Area Stage::PanelArea(std::string_view title)
    {
        const ImGuiWindow& panel = tests::WindowNamed(title);
        return { { panel.Pos.x, panel.Pos.y }, { panel.Size.x, panel.Size.y } };
    }
}
