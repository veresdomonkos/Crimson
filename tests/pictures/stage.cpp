#include "pictures/stage.hpp"

#include <algorithm>
#include <chrono>
#include <format>
#include <stdexcept>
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

    void Stage::Start(const fs::path& project)
    {
        m_app.emplace(m_desktop, GetEngineResources(), project);

        // The editor sized the window for itself, and this is before the first frame, which lays the panels out
        Window& window = m_app->Services().AppWindow;
        window.Restore();
        window.SetSize(m_size.x, m_size.y);
        RunFrames(3);

        if (window.PixelSize() != m_size)
            throw std::runtime_error(std::format("The window can't be {}x{} on this screen", m_size.x, m_size.y));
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

        // Until the highlight it puts on the asset is gone
        Run(2.0f);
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
            m_app->RunFrame();
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }

    void Stage::Run(float seconds)
    {
        const auto end = std::chrono::steady_clock::now() + std::chrono::duration<float>(seconds);

        while (std::chrono::steady_clock::now() < end)
            RunFrames(1);
    }

    Picture Stage::Capture()
    {
        GraphicsBackend& graphics = m_desktop.Graphics();

        // Only to be given the back buffer, so this frame is never submitted
        FrameRecorder frame = graphics.Renderer->BeginRecording();
        const TextureHandle backBuffer = frame.Present(m_desktop.LastSurface(), m_size);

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
