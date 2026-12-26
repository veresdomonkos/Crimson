#include "crimson/editor/panels/console_panel.hpp"
#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/input.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/widgets.hpp"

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
    ConsolePanel::ConsolePanel()
        : ui::Panel({ .Title = "Console", .Icon = ui::icons::kInfo, .Slot = ui::DockSlot::Bottom, .TabOrder = 1 })
    {
        m_LogSubscription = Logger::Subscribe([this](LogLevel level, const std::string& message)
        {
            AddLog(level, message);
        });
    }

    ConsolePanel::~ConsolePanel()
    {
        Logger::Unsubscribe(m_LogSubscription);
    }

    void ConsolePanel::AddLog(LogLevel level, const std::string& message, const std::string& stackTrace)
    {
        auto now = std::chrono::system_clock::now();
        auto time_t_now = std::chrono::system_clock::to_time_t(now);
        std::stringstream ss;

        // Under the lock too, as localtime shares one buffer
        const std::lock_guard lock(m_PendingMutex);
        ss << std::put_time(std::localtime(&time_t_now), "%H:%M:%S");
        m_Pending.push_back({ level, message, stackTrace, ss.str(), 1 });
    }

    void ConsolePanel::DrainPending()
    {
        std::vector<LogEntry> pending;
        {
            const std::lock_guard lock(m_PendingMutex);
            pending.swap(m_Pending);
        }

        for (LogEntry& entry : pending)
        {
            switch (entry.Level)
            {
                case LogLevel::Info:    m_InfoCount++; break;
                case LogLevel::Warn: m_WarningCount++; break;
                case LogLevel::Error:   m_ErrorCount++; break;
            }

            m_RawLogs.push_back(entry);

            if (!m_CollapsedLogs.empty() &&
                m_CollapsedLogs.back().Level == entry.Level &&
                m_CollapsedLogs.back().Message == entry.Message)
            {
                m_CollapsedLogs.back().Count++;
            }
            else
            {
                m_CollapsedLogs.push_back(std::move(entry));
            }
        }
    }

    int ConsolePanel::WarningCount()
    {
        DrainPending();
        return m_WarningCount;
    }

    int ConsolePanel::ErrorCount()
    {
        DrainPending();
        return m_ErrorCount;
    }

    void ConsolePanel::Clear()
    {
        m_RawLogs.clear();
        m_CollapsedLogs.clear();
        m_InfoCount = 0;
        m_WarningCount = 0;
        m_ErrorCount = 0;
        m_SelectedIndex = -1;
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
            default:              return ui::theme::TextMuted;
        }
    }

    void ConsolePanel::Draw()
    {
        DrainPending();
        DrawToolbar();

        const std::vector<LogEntry>& logs = m_Collapse ? m_CollapsedLogs : m_RawLogs;

        std::vector<int> visible;
        visible.reserve(logs.size());

        for (int i = 0; i < static_cast<int>(logs.size()); ++i)
        {
            const LogEntry& log = logs[i];

            if (log.Level == LogLevel::Info && !m_ShowInfo) continue;
            if (log.Level == LogLevel::Warn && !m_ShowWarnings) continue;
            if (log.Level == LogLevel::Error && !m_ShowErrors) continue;
            if (!m_Filter.Matches(log.Message)) continue;

            visible.push_back(i);
        }

        const bool hasSelection = m_SelectedIndex >= 0 && m_SelectedIndex < static_cast<int>(logs.size());

        // The details only take room while there is something to show in them
        const float detailsHeight = hasSelection ? ui::LineHeightWithSpacing() * 4.0f + ui::FrameHeightWithSpacing() : 0.0f;
        const float listHeight = std::max(ui::Available().y - detailsHeight, ui::FrameHeight() * 3.0f);

        DrawLogList(logs, visible, listHeight);

        // Clicking in the list can change the selection, so it is checked again
        if (m_SelectedIndex >= 0 && m_SelectedIndex < static_cast<int>(logs.size()))
            DrawDetails(logs[m_SelectedIndex]);
    }

    void ConsolePanel::DrawToolbar()
    {
        const std::string info = std::string(ui::icons::kInfo) + " " + std::to_string(m_InfoCount) + "##Info";
        const std::string warnings = std::string(ui::icons::kWarning) + " " + std::to_string(m_WarningCount) + "##Warnings";
        const std::string errors = std::string(ui::icons::kError) + " " + std::to_string(m_ErrorCount) + "##Errors";

        // The level toggles go on the right, sized to what they say, and the search takes what is left between
        const float togglesWidth = ui::ButtonWidth(info) + ui::ButtonWidth(warnings) + ui::ButtonWidth(errors) + ui::ItemSpacing().x * 2.0f;

        const auto drawToggles = [&](ui::Row& row)
        {
            row.PushRight(togglesWidth);

            if (ui::TintedToggle(info, m_ShowInfo, LevelColor(LogLevel::Info)))
                m_ShowInfo = !m_ShowInfo;
            ui::Tooltip(m_ShowInfo ? "Hide messages" : "Show messages");

            if (ui::TintedToggle(warnings, m_ShowWarnings, LevelColor(LogLevel::Warn)))
                m_ShowWarnings = !m_ShowWarnings;
            ui::Tooltip(m_ShowWarnings ? "Hide warnings" : "Show warnings");

            if (ui::TintedToggle(errors, m_ShowErrors, LevelColor(LogLevel::Error)))
                m_ShowErrors = !m_ShowErrors;
            ui::Tooltip(m_ShowErrors ? "Hide errors" : "Show errors");
        };

        bool oneLine = false;

        {
            ui::Row row;

            if (ui::Button("Clear"))
                Clear();

            // Repeats of the same message in a row go into one line, with how many there were
            if (ui::ToggleButton("Group", m_Collapse))
            {
                m_Collapse = !m_Collapse;
                m_SelectedIndex = -1;
            }
            ui::Tooltip("Show repeats of the same message as one line");

            const float searchWidth = ui::AvailableAfterItem() - togglesWidth - ui::ItemSpacing().x;
            oneLine = searchWidth >= ui::FontSize() * 6.0f;

            if (oneLine)
                ui::NextItemWidth(searchWidth);
            else
                ui::NextItemFills();

            ui::SearchBox("##Search", m_Filter, "Search");

            if (oneLine)
                drawToggles(row);
        }

        // A narrow panel puts the toggles on a line of their own, at its right, rather than past its edge
        if (!oneLine)
        {
            ui::Row row;
            drawToggles(row);
        }
    }

    void ConsolePanel::DrawLogList(const std::vector<LogEntry>& logs, const std::vector<int>& visible, float height)
    {
        const ui::Region list("##Logs", glm::vec2(0.0f, height));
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

            // Selecting it again closes the details
            if (ui::ListRow("##Row", { .Icon = LevelIcon(log.Level), .IconColor = LevelColor(log.Level), .Before = log.Timestamp,
                                       .Text = firstLine, .TextColor = color, .Count = m_Collapse ? log.Count : 0,
                                       .Selected = m_SelectedIndex == index }).Clicked)
                m_SelectedIndex = m_SelectedIndex == index ? -1 : index;
        });

        if (atBottom)
            ui::ScrollHere(1.0f);
    }

    void ConsolePanel::DrawDetails(const LogEntry& log)
    {
        ui::Spacing();

        {
            ui::Row row;
            ui::Text(LevelIcon(log.Level), LevelColor(log.Level));
            ui::Text(log.Timestamp, ui::TextStyle::Muted);

            row.PushRight(ui::ButtonWidth("Copy"));
            if (ui::Button("Copy"))
                ui::input::SetClipboard(log.Message);
        }

        if (const ui::Region details("##Details", {}, true); details)
        {
            ui::WrappedText(log.Message, ui::theme::Text);

            if (!log.StackTrace.empty())
            {
                ui::Separator();
                ui::WrappedText(log.StackTrace, ui::theme::TextMuted);
            }
        }
    }
}
