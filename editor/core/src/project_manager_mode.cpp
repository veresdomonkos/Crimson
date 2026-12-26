#include "crimson/editor/project_manager_mode.hpp"

#include <algorithm>
#include <chrono>
#include <format>
#include <fstream>
#include <iterator>
#include <span>
#include <system_error>
#include <utility>

#include <crimson/assets/gpu/texture_upload.hpp>
#include <crimson/assets/texture.hpp>
#include <crimson/renderer/resource_manager.hpp>
#include <crimson/scene/project/project.hpp>

#include "crimson/editor/editor_paths.hpp"
#include "crimson/editor/file_dialog.hpp"
#include "crimson/editor/project_preview.hpp"
#include "crimson/editor/system_shell.hpp"
#include "crimson/editor/recent_projects.hpp"
#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/input.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/menus.hpp"
#include "crimson/editor/ui/widgets.hpp"
#include "crimson/editor/ui/window.hpp"

namespace fs = std::filesystem;

namespace crimson::editor
{
    static std::string HowLongAgo(int64_t seconds)
    {
        const int64_t now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        const int64_t days = std::max<int64_t>(now - seconds, 0) / (60 * 60 * 24);

        const auto ago = [](int64_t count, const char* unit) { return std::format("{} {}{} ago", count, unit, count == 1 ? "" : "s"); };

        if (days == 0)
            return "Today";
        if (days == 1)
            return "Yesterday";
        if (days < 14)
            return ago(days, "day");
        if (days < 60)
            return ago(days / 7, "week");

        return ago(days / 30, "month");
    }

    // As the project file says, which is read without the assets that would tell where a moved scene went
    static std::string MainSceneName(const fs::path& root)
    {
        const auto project = Project::Load(root);
        if (!project)
            return "Unknown";

        const auto& settings = project->GetSettings();
        const auto found = settings.find("mainScene");
        if (found == settings.end())
            return "None";

        const auto& reference = found->is_object() && found->contains("path") ? (*found)["path"] : *found;
        return reference.is_string() ? fs::path(reference.get<std::string>()).stem().string() : "None";
    }

    ProjectManagerMode::ProjectManagerMode(EditorServices& services, std::string error)
        : m_services(services), m_error(std::move(error))
    {
        RefreshList();
    }

    ProjectManagerMode::~ProjectManagerMode()
    {
        // Frames still in flight show them
        m_services.Graphics.Device->WaitIdle();

        for (const auto& [project, picture] : m_pictures)
            m_services.Graphics.GPUResources->DestroyTexture(picture.Texture);
    }

    void ProjectManagerMode::Update(float)
    {
        if (!std::exchange(m_loadPictures, false))
            return;

        for (const ListedProject& project : m_projects)
        {
            if (project.Missing || m_pictures.contains(project.Path))
                continue;

            std::ifstream file(project.Path / ".crimson" / kPreviewFile, std::ios::binary);
            if (!file)
                continue;

            const std::string bytes{ std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
            std::optional<Texture> decoded = textures::Decode(std::as_bytes(std::span(bytes)));
            if (!decoded)
                continue;

            // As the UI draws it as it is
            decoded->Srgb = false;
            decoded->Mips = false;

            if (const TextureHandle texture = gpu_textures::Create(*m_services.Graphics.GPUResources, *decoded))
                m_pictures[project.Path] = { texture, { decoded->Width, decoded->Height } };
        }
    }

    ui::start::Picture ProjectManagerMode::PictureOf(const fs::path& project) const
    {
        const auto found = m_pictures.find(project);
        return found != m_pictures.end() ? found->second : ui::start::Picture{};
    }

    void ProjectManagerMode::RefreshList()
    {
        m_projects.clear();
        m_loadPictures = true;

        // Once here and not every frame, as it touches the disk
        for (const RecentProjects::Entry& entry : m_services.Recents.GetEntries())
        {
            std::error_code error;
            const bool exists = fs::exists(entry.Path / Project::kFileName, error);

            m_projects.push_back({ .Name = entry.Name, .Path = entry.Path, .PathText = PathToUtf8(entry.Path),
                                   .LastOpened = HowLongAgo(entry.LastOpened), .MainScene = exists ? MainSceneName(entry.Path) : std::string(),
                                   .Missing = !exists });
        }

        const bool stillListed = std::ranges::any_of(m_projects, [this](const ListedProject& project) { return project.Path == m_selected; });
        if (!stillListed)
            m_selected = m_projects.empty() ? fs::path() : m_projects.front().Path;
    }

    void ProjectManagerMode::DrawUI()
    {
        const ui::WindowScope window("Project Manager", ui::WindowKind::Fullscreen);

        DrawSidebar();
        DrawDetails();
        DrawNewProjectPopup();
    }

    void ProjectManagerMode::DrawSidebar()
    {
        bool open = false;

        {
            const ui::start::Sidebar sidebar;
            ui::SearchBox("##Search", m_filter, "Search projects");

            {
                const ui::start::List list;

                if (m_projects.empty())
                    ui::WrappedText("No projects yet. Create a new one, or open an existing one.", ui::theme::TextMuted);

                for (const ListedProject& project : m_projects)
                {
                    if (!m_filter.Matches(project.Name) && !m_filter.Matches(project.PathText))
                        continue;

                    const ui::start::LineResult line = ui::start::Line(project.PathText, { .Name = project.Name,
                        .Note = project.Missing ? "Folder not found" : project.LastOpened, .Bad = project.Missing,
                        .Picture = PictureOf(project.Path), .Selected = project.Path == m_selected });

                    if (line.Clicked || line.DoubleClicked)
                        m_selected = project.Path;

                    open |= line.DoubleClicked && !project.Missing;
                }
            }

            if (ui::start::FooterButton("New Project"))
                BeginNewProject();

            if (ui::start::FooterButton("Open Folder..."))
                Import();
        }

        if (open)
            OpenSelected();
    }

    void ProjectManagerMode::DrawDetails()
    {
        const auto selected = std::ranges::find(m_projects, m_selected, &ListedProject::Path);
        const bool any = selected != m_projects.end();

        bool open = false;
        bool find = false;
        bool remove = false;

        {
            ui::start::Details details(any ? std::string_view(selected->Name) : std::string_view(), any && !selected->Missing ? PictureOf(m_selected) : ui::start::Picture{});

            if (any)
            {
                details.Fact("Folder", selected->PathText);
                details.Fact("Last opened", selected->LastOpened);
                details.Fact("Main scene", selected->Missing ? "The folder was moved or deleted" : selected->MainScene, selected->Missing);

                if (selected->Missing)
                {
                    find = details.Button("Find Folder...", true);
                }
                else
                {
                    open = details.Button("Open", true);

                    if (details.Button(shell::RevealInFileManagerLabel()))
                        shell::RevealInFileManager(m_selected / Project::kFileName);
                }

                remove = details.Button("Remove from List");
                ui::Tooltip("The project's files stay on disk");
            }

            if (!m_error.empty())
                ui::WrappedText(m_error, ui::theme::Error);
        }

        if (open)
            OpenSelected();
        if (find)
            FindSelected();
        if (remove)
            RemoveSelected();
    }

    void ProjectManagerMode::BeginNewProject()
    {
        const auto recents = m_services.Recents.GetEntries();
        const fs::path parent = recents.empty() ? paths::DefaultProjectsFolder() : recents.front().Path.parent_path();

        m_newName.clear();
        m_newParent = parent.string();

        UpdateNewProjectProblem();
        m_creating = true;
    }

    void ProjectManagerMode::UpdateNewProjectProblem()
    {
        m_newProblem = Project::ValidateName(m_newName);

        if (!m_newProblem.empty())
            return;

        if (m_newParent.empty())
        {
            m_newProblem = "Choose a location";
            return;
        }

        std::error_code error;
        const fs::path target = fs::path(m_newParent) / fs::path(m_newName);
        if (fs::exists(target, error) && !fs::is_empty(target, error))
            m_newProblem = "That folder already exists and isn't empty";
    }

    void ProjectManagerMode::DrawNewProjectPopup()
    {
        const ui::Modal modal("New Project", "NewProject", [this] { return m_creating; }, ui::ModalOptions{ .ScreenWidth = 0.7f });
        if (!modal)
            return;

        ui::Text("Name");
        ui::NextItemFills();
        if (ui::InputText("##Name", m_newName, ui::InputOptions{ .Focus = modal.IsAppearing() }))
            UpdateNewProjectProblem();

        ui::Text("Location");
        ui::NextItemFills(ui::ButtonWidth("Browse") + ui::ItemSpacing().x);

        {
            const ui::Row row;

            if (ui::InputText("##Location", m_newParent))
                UpdateNewProjectProblem();

            if (ui::Button("Browse"))
            {
                if (const auto folder = PickFolder(m_services.AppWindow, fs::path(m_newParent)))
                {
                    m_newParent = folder->string();
                    UpdateNewProjectProblem();
                }
            }
        }

        ui::Spacing();

        if (m_newProblem.empty())
            ui::Text("Creates " + (fs::path(m_newParent) / fs::path(m_newName)).string(), ui::TextStyle::Muted);
        else
            ui::Text(m_newProblem, ui::theme::Error);

        ui::Spacing();

        bool create = false;
        bool cancel = false;

        {
            const ui::Row row;

            {
                const ui::Disabled disabled(!m_newProblem.empty());
                create = ui::PrimaryButton("Create and Open");
            }

            cancel = ui::Button("Cancel") || ui::input::KeyPressed(Key::Escape);
        }

        if (cancel)
            m_creating = false;

        if (create || (m_newProblem.empty() && ui::input::KeyPressed(Key::Enter)))
        {
            CreateNewProject();
            m_creating = false;
        }
    }

    void ProjectManagerMode::CreateNewProject()
    {
        auto project = Project::Create(fs::path(m_newParent), m_newName);
        if (!project)
        {
            m_error = project.error();
            return;
        }

        m_error.clear();
        m_services.OpenProject(std::move(*project));
    }

    void ProjectManagerMode::Import()
    {
        const auto recents = m_services.Recents.GetEntries();
        const fs::path start = recents.empty() ? paths::DefaultProjectsFolder() : recents.front().Path.parent_path();

        const auto folder = PickFolder(m_services.AppWindow, start);
        if (!folder)
            return;

        const auto project = Project::Load(*folder);
        if (!project)
        {
            m_error = project.error();
            return;
        }

        m_error.clear();
        m_services.Recents.Add(*project);
        m_selected = project->Root();
        RefreshList();
    }

    void ProjectManagerMode::FindSelected()
    {
        const auto folder = PickFolder(m_services.AppWindow, m_selected.parent_path());
        if (!folder)
            return;

        const auto project = Project::Load(*folder);
        if (!project)
        {
            m_error = project.error();
            return;
        }

        m_error.clear();
        m_services.Recents.Remove(m_selected);
        m_services.Recents.Add(*project);
        m_selected = project->Root();
        RefreshList();
    }

    void ProjectManagerMode::OpenSelected()
    {
        auto project = Project::Load(m_selected);
        if (!project)
        {
            // It may have been moved or fixed since the list was made
            m_error = project.error();
            RefreshList();
            return;
        }

        m_error.clear();
        m_services.OpenProject(std::move(*project));
    }

    void ProjectManagerMode::RemoveSelected()
    {
        m_services.Recents.Remove(m_selected);
        m_selected.clear();
        m_error.clear();
        RefreshList();
    }
}
