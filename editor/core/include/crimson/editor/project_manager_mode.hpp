#pragma once
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "crimson/editor/app_mode.hpp"
#include "crimson/editor/ui/start_page.hpp"
#include "crimson/editor/ui/widgets.hpp"

namespace crimson::editor
{
    // The first thing shown: lists the recent projects, and opens, creates or imports one
    class ProjectManagerMode final : public AppMode
    {
    public:
        // The error is shown right away, for when a project couldn't be opened before getting here
        ProjectManagerMode(EditorServices& services, std::string error = {});
        ~ProjectManagerMode() override;

        void DrawUI() override;
        // Loads the projects' pictures, which can't be done while the UI is built
        void Update(float deltaTime) override;
    private:
        struct ListedProject
        {
            std::string Name;
            std::filesystem::path Path;
            std::string PathText;
            std::string LastOpened; // how long ago
            std::string MainScene;  // by its name, or that there is none
            bool Missing = false;
        };

        void RefreshList();

        void DrawSidebar();
        void DrawDetails();
        // What the project's picture is, if it was loaded
        [[nodiscard]] ui::start::Picture PictureOf(const std::filesystem::path& project) const;
        void DrawNewProjectPopup();

        void BeginNewProject();
        void UpdateNewProjectProblem();
        void CreateNewProject();

        void Import();
        // Lists the project again from where it was moved to
        void FindSelected();
        void OpenSelected();
        void RemoveSelected();

        EditorServices& m_services;

        std::vector<ListedProject> m_projects;
        std::map<std::filesystem::path, ui::start::Picture> m_pictures; // by project
        bool m_loadPictures = false;
        std::filesystem::path m_selected;
        ui::SearchFilter m_filter;
        std::string m_error;

        bool m_creating = false;
        std::string m_newName;
        std::string m_newParent;
        std::string m_newProblem;
    };
}
