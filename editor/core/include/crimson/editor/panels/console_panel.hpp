#pragma once
#include <functional>
#include <mutex>
#include <vector>
#include <string>

#include "crimson/core/log.hpp"
#include "crimson/editor/ui/panel.hpp"
#include "crimson/editor/ui/types.hpp"
#include "crimson/editor/ui/widgets.hpp"

namespace crimson::editor
{
    struct LogEntry
    {
        LogLevel Level;
        std::string Message;
        std::string StackTrace;
        std::string Timestamp;
        int Count = 1;
    };

    // What was logged in a list, and the selected message in full beside it, or under it in a narrow panel
    class ConsolePanel : public ui::Panel
    {
    public:
        // Opens a file of the project at a line, by its path in the project
        using OpenLine = std::function<void(const std::string& path, int line)>;

        explicit ConsolePanel(OpenLine openLine);
        ~ConsolePanel() override;

        // From any thread. The entry shows up in the Console the next time it is drawn.
        void AddLog(LogLevel level, const std::string& message, const std::string& stackTrace = "");
        void Clear();

        // Logged since it was last cleared, also while the Console is closed. On the main thread.
        [[nodiscard]] int WarningCount();
        [[nodiscard]] int ErrorCount();
        // What is shown of the messages, and the width of the details in pixels at 100%
        struct View
        {
            bool Messages = true;
            bool Warnings = true;
            bool Errors = true;
            bool Group = false;
            float DetailsWidth = 0.0f;
        };

        [[nodiscard]] View GetView() const { return { m_showInfo, m_showWarnings, m_showErrors, m_collapse, m_detailsWidth }; }
        void SetView(const View& view);
    protected:
        void Draw() override;
    private:
        // Moves what AddLog was given into the lists, on the main thread
        void DrainPending();
        void DrawToolbar();
        void DrawBody(const std::vector<LogEntry>& logs, const std::vector<int>& visible);
        void DrawLogList(const std::vector<LogEntry>& logs, const std::vector<int>& visible, const ui::Rect& area);
        void DrawDetails(const LogEntry& log, const ui::Rect& area) const;
    private:
        OpenLine m_openLine;
        uint64_t m_logSubscription = 0;

        std::mutex m_pendingMutex;
        std::vector<LogEntry> m_pending;

        std::vector<LogEntry> m_rawLogs;
        std::vector<LogEntry> m_collapsedLogs;

        ui::SearchFilter m_filter;
        int m_selectedIndex = -1;
        float m_detailsWidth = 340.0f; // at 100%

        bool m_collapse = false;
        bool m_showInfo = true;
        bool m_showWarnings = true;
        bool m_showErrors = true;

        int m_infoCount = 0;
        int m_warningCount = 0;
        int m_errorCount = 0;
    };
}
