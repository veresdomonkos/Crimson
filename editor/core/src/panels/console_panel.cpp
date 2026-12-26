#include "crimson/editor/panels/console_panel.hpp"

#include "crimson/editor/shader_error.hpp"
#include "crimson/editor/ui/bars.hpp"
#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/input.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/menus.hpp"
#include "crimson/editor/ui/split_view.hpp"
#include "crimson/editor/ui/widgets.hpp"

#include <glm/common.hpp>

#include <algorithm>
#include <chrono>
#include <ctime>
#include <iomanip>
#include <optional>
#include <sstream>
#include <string>
#include <utility>

namespace crimson::editor
{
    ConsolePanel::ConsolePanel(OpenLine openLine)
        : ui::Panel({ .Title = "Console", .Icon = ui::icons::kInfo, .Slot = ui::DockSlot::Bottom, .TabOrder = 1, .Flush = true }),
          m_openLine(std::move(openLine))
    {
        m_logSubscription = Logger::Subscribe([this](LogLevel level, const std::string& message)
        {
            AddLog(level, message);
        });
    }

    ConsolePanel::~ConsolePanel()
    {
        Logger::Unsubscribe(m_logSubscription);
    }

    void ConsolePanel::AddLog(LogLevel level, const std::string& message, const std::string& stackTrace)
    {
        auto now = std::chrono::system_clock::now();
        auto time_t_now = std::chrono::system_clock::to_time_t(now);
        std::stringstream ss;

        // Under the lock too, as localtime shares one buffer
        const std::lock_guard lock(m_pendingMutex);
        ss << std::put_time(std::localtime(&time_t_now), "%H:%M:%S");
        m_pending.push_back({ level, message, stackTrace, ss.str(), 1 });
    }

    void ConsolePanel::DrainPending()
    {
        std::vector<LogEntry> pending;
        {
            const std::lock_guard lock(m_pendingMutex);
            pending.swap(m_pending);
        }

        for (LogEntry& entry : pending)
        {
            switch (entry.Level)
            {
                case LogLevel::Info:    m_infoCount++; break;
                case LogLevel::Warn: m_warningCount++; break;
                case LogLevel::Error:   m_errorCount++; break;
            }

            m_rawLogs.push_back(entry);

            if (!m_collapsedLogs.empty() &&
                m_collapsedLogs.back().Level == entry.Level &&
                m_collapsedLogs.back().Message == entry.Message)
            {
                m_collapsedLogs.back().Count++;
            }
            else
            {
                m_collapsedLogs.push_back(std::move(entry));
            }
        }
    }

    int ConsolePanel::WarningCount()
    {
        DrainPending();
        return m_warningCount;
    }

    int ConsolePanel::ErrorCount()
    {
        DrainPending();
        return m_errorCount;
    }

    void ConsolePanel::Clear()
    {
        m_rawLogs.clear();
        m_collapsedLogs.clear();
        m_infoCount = 0;
        m_warningCount = 0;
        m_errorCount = 0;
        m_selectedIndex = -1;
    }

    static const char* LevelIcon(LogLevel level)
    {
        switch (level)
        {
            case LogLevel::Warn:  return ui::icons::kWarning;
            case LogLevel::Error: return ui::icons::kError;
            default:              return ui::icons::kInfo;
        }
    }

    static ui::Color LevelColor(LogLevel level)
    {
        switch (level)
        {
            case LogLevel::Warn:  return ui::theme::Warning;
            case LogLevel::Error: return ui::theme::Error;
            default:              return ui::theme::Text;
        }
    }

    void ConsolePanel::Draw()
    {
        DrainPending();
        DrawToolbar();

        const std::vector<LogEntry>& logs = m_collapse ? m_collapsedLogs : m_rawLogs;

        std::vector<int> visible;
        visible.reserve(logs.size());

        for (int i = 0; i < static_cast<int>(logs.size()); ++i)
        {
            const LogEntry& log = logs[i];

            if (log.Level == LogLevel::Info && !m_showInfo) continue;
            if (log.Level == LogLevel::Warn && !m_showWarnings) continue;
            if (log.Level == LogLevel::Error && !m_showErrors) continue;
            if (!m_filter.Matches(log.Message)) continue;

            visible.push_back(i);
        }

        DrawBody(logs, visible);
    }

    void ConsolePanel::DrawToolbar()
    {
        constexpr float kLeastSearch = 80.0f;

        ui::Toolbar bar;

        const std::string info = std::string(ui::icons::kInfo) + " " + std::to_string(m_infoCount) + "###Info";
        const std::string warnings = std::string(ui::icons::kWarning) + " " + std::to_string(m_warningCount) + "###Warnings";
        const std::string errors = std::string(ui::icons::kError) + " " + std::to_string(m_errorCount) + "###Errors";

        if (ui::IconButton(std::string(ui::icons::kClear) + "###Clear"))
            Clear();
        ui::Tooltip("Clear");

        // Repeats of the same message in a row go into one line, with how many there were
        bar.Gap();
        if (ui::ToolButton(std::string(ui::icons::kGroupRepeats) + "###Group", m_collapse, ui::theme::Text))
        {
            m_collapse = !m_collapse;
            m_selectedIndex = -1;
        }
        ui::Tooltip("Show repeats of the same message as one line");

        const float togglesWidth = ui::TintedToggleWidth(info) + ui::TintedToggleWidth(warnings) + ui::TintedToggleWidth(errors)
            + ui::theme::Scaled(ui::theme::SpaceS) * 2.5f;

        bar.Gap();
        const float searchWidth = ui::Available().x - togglesWidth - bar.Padding() - ui::theme::Scaled(ui::theme::SpaceS);
        const bool oneLine = searchWidth >= ui::theme::Scaled(kLeastSearch);

        // A narrow panel puts the toggles on a line of their own rather than past its edge
        ui::NextItemWidth(oneLine ? searchWidth : ui::Available().x - bar.Padding());
        ui::SearchBox("##Search", m_filter, "Search");

        if (oneLine)
            bar.Gap();
        else
            bar.Wrap();

        const auto toggle = [](const std::string& label, bool& shown, LogLevel level, std::string_view what)
        {
            if (ui::TintedToggle(label, shown, LevelColor(level)))
                shown = !shown;

            ui::Tooltip(std::string(shown ? "Hide " : "Show ") + std::string(what));
        };

        toggle(info, m_showInfo, LogLevel::Info, "messages");
        bar.Gap();
        toggle(warnings, m_showWarnings, LogLevel::Warn, "warnings");
        bar.Gap();
        toggle(errors, m_showErrors, LogLevel::Error, "errors");
    }

    void ConsolePanel::SetView(const View& view)
    {
        m_showInfo = view.Messages;
        m_showWarnings = view.Warnings;
        m_showErrors = view.Errors;
        m_collapse = view.Group;

        if (view.DetailsWidth > 0.0f)
            m_detailsWidth = view.DetailsWidth;
    }

    void ConsolePanel::DrawBody(const std::vector<LogEntry>& logs, const std::vector<int>& visible)
    {
        constexpr float kLeastList = 280.0f; // of messages that can still be told apart
        constexpr float kLeastDetails = 180.0f;

        const ui::Rect area{ ui::Cursor(), ui::Cursor() + ui::Available() };
        const float unit = ui::theme::Scaled(1.0f);
        const float width = area.Size().x / unit;
        const bool selected = m_selectedIndex >= 0 && m_selectedIndex < static_cast<int>(logs.size());

        // Under the list, the details only take room while there is something to show in them
        if (!selected && width < kLeastList + kLeastDetails)
        {
            DrawLogList(logs, visible, area);
            return;
        }

        float listWidth = width - m_detailsWidth - ui::theme::BorderSize;
        const float asked = listWidth;
        const ui::SplitPanes panes = ui::Split("##Split", area, listWidth, kLeastList, kLeastDetails, 0.6f);

        if (listWidth != asked)
            m_detailsWidth = width - listWidth - ui::theme::BorderSize;

        DrawLogList(logs, visible, panes.First);

        // Clicking in the list can change the selection, so it is checked again
        if (m_selectedIndex >= 0 && m_selectedIndex < static_cast<int>(logs.size()))
            DrawDetails(logs[m_selectedIndex], panes.Second);
    }

    void ConsolePanel::DrawLogList(const std::vector<LogEntry>& logs, const std::vector<int>& visible, const ui::Rect& area)
    {
        const glm::vec2 above(0.0f, ui::theme::Scaled(ui::theme::SpaceXS));
        ui::SetCursor(area.Min + above);

        const ui::Region list("##Logs", glm::max(area.Size() - above, glm::vec2(1.0f)));
        if (!list)
            return;

        // Stays at the newest message, unless scrolled up to read an older one
        const bool atBottom = ui::IsScrolledToBottom();

        ui::ForVisibleRows(static_cast<int>(visible.size()), [&](int row)
        {
            const int index = visible[row];
            const LogEntry& log = logs[index];

            const ui::IdScope scope(index);

            // The first line only, the details have all of it
            const std::string_view firstLine = std::string_view(log.Message).substr(0, log.Message.find('\n'));
            const std::optional<ui::Color> color = log.Level == LogLevel::Info ? std::nullopt : std::optional(LevelColor(log.Level));

            const ui::ListRowResult result = ui::ListRow("##Row", { .Icon = LevelIcon(log.Level), .IconColor = LevelColor(log.Level),
                .Before = log.Timestamp, .Text = firstLine, .TextColor = color, .Count = m_collapse ? log.Count : 0,
                .Selected = m_selectedIndex == index, .Roomy = true });

            if (result.Clicked)
                m_selectedIndex = index;

            if (result.DoubleClicked)
            {
                if (const std::optional<SourcePlace> place = FindShaderError(log.Message))
                    m_openLine(place->Path, place->Line);
            }

            if (const ui::ContextMenu menu; menu)
            {
                if (ui::MenuItem("Copy Message"))
                    ui::input::SetClipboard(log.Message);
            }
        });

        if (atBottom)
            ui::ScrollHere(1.0f);
    }

    void ConsolePanel::DrawDetails(const LogEntry& log, const ui::Rect& area) const
    {
        const glm::vec2 inset(ui::theme::Scaled(ui::theme::SpaceM));
        ui::SetCursor(area.Min + inset);

        const ui::Region details("##Details", glm::max(area.Size() - inset * 2.0f, glm::vec2(1.0f)));
        if (!details)
            return;

        const size_t lineEnd = log.Message.find('\n');

        {
            const ui::BoldScope bold;
            ui::Paragraph(std::string_view(log.Message).substr(0, lineEnd), LevelColor(log.Level));
        }

        if (lineEnd != std::string::npos)
            ui::Paragraph(std::string_view(log.Message).substr(lineEnd + 1), ui::theme::TextMuted);

        if (!log.StackTrace.empty())
            ui::Paragraph(log.StackTrace, ui::theme::TextMuted);

        if (FindShaderError(log.Message))
        {
            ui::Spacing();
            ui::Paragraph("Double-click to open the line", ui::theme::TextMuted);
        }
    }
}
