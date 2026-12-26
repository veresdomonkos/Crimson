#include "crimson/editor/panels/notifications.hpp"

#include <algorithm>
#include <string>
#include <utility>

#include "crimson/editor/ui/cards.hpp"
#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/input.hpp"

namespace crimson::editor
{
    constexpr size_t kMaxShown = 5;
    constexpr float kFadeSeconds = 0.6f;

    // Problems stay up long enough to be read, news only briefly
    static float Lifetime(Notifications::Kind kind)
    {
        switch (kind)
        {
            case Notifications::Kind::Error:   return 8.0f;
            case Notifications::Kind::Warning: return 6.0f;
            default:                           return 3.0f;
        }
    }

    static const char* Icon(Notifications::Kind kind)
    {
        switch (kind)
        {
            case Notifications::Kind::Error:   return ui::icons::kError;
            case Notifications::Kind::Warning: return ui::icons::kWarning;
            case Notifications::Kind::Success: return ui::icons::kSuccess;
            default:                           return ui::icons::kInfo;
        }
    }

    static ui::Color KindColor(Notifications::Kind kind)
    {
        switch (kind)
        {
            case Notifications::Kind::Error:   return ui::theme::Error;
            case Notifications::Kind::Warning: return ui::theme::Warning;
            case Notifications::Kind::Success: return ui::theme::Success;
            default:                           return ui::theme::TextMuted;
        }
    }

    Notifications::Notifications(std::function<void()> showDetails)
        : m_showDetails(std::move(showDetails))
    {
        // Subscribing hands over what was logged before, which isn't news anymore
        m_subscribing = true;
        m_logSubscription = Logger::Subscribe([this](LogLevel level, const std::string& message)
        {
            if (!m_subscribing && level == LogLevel::Error)
                Push(Kind::Error, message);
        });
        m_subscribing = false;
    }

    Notifications::~Notifications()
    {
        Logger::Unsubscribe(m_logSubscription);
    }

    void Notifications::Push(Kind kind, std::string text)
    {
        const std::lock_guard lock(m_pendingMutex);
        m_pending.push_back(Message{ .Type = kind, .Text = std::move(text) });
    }

    void Notifications::Draw()
    {
        {
            const std::lock_guard lock(m_pendingMutex);

            for (Message& message : m_pending)
            {
                m_last = message.Text;

                // The same message again counts up on the one already shown, instead of filling the corner
                const auto same = std::ranges::find_if(m_shown, [&](const Message& shown) { return shown.Type == message.Type && shown.Text == message.Text; });

                if (same != m_shown.end())
                {
                    ++same->Count;
                    same->Age = 0.0f;
                    continue;
                }

                message.Id = m_nextId++;
                m_shown.push_back(std::move(message));
            }

            m_pending.clear();
        }

        while (m_shown.size() > kMaxShown)
            m_shown.erase(m_shown.begin());

        const float deltaTime = ui::input::DeltaTime();

        // The newest at the bottom right, older ones stacked above it
        glm::vec2 corner = ui::NotificationCorner();

        std::vector<uint64_t> dismissed;
        int slot = 0;

        for (auto it = m_shown.rbegin(); it != m_shown.rend(); ++it, ++slot)
        {
            Message& message = *it;

            const float remaining = Lifetime(message.Type) - message.Age;
            const bool problem = message.Type == Kind::Error || message.Type == Kind::Warning;

            // Told apart by place rather than by message, so the UI keeps a few windows instead of one for each message ever shown
            const ui::NotificationResult card = ui::NotificationCard(slot, corner, {
                .Icon = Icon(message.Type),
                .IconColor = KindColor(message.Type),
                .Text = message.Text,
                .Note = problem ? std::string_view("Click to open the Console") : std::string_view(),
                .Count = message.Count,
                .Alpha = std::clamp(remaining / kFadeSeconds, 0.0f, 1.0f),
                .ShownFor = message.ShownFor });

            message.ShownFor += deltaTime;

            if (card.Clicked && problem)
                m_showDetails();

            if (card.Clicked || card.Closed)
                dismissed.push_back(message.Id);

            // Reading it shouldn't race it fading out
            if (!card.Hovered)
                message.Age += deltaTime;

            corner.y -= card.Height + ui::NotificationGap();
        }

        std::erase_if(m_shown, [&](const Message& message)
        {
            return message.Age >= Lifetime(message.Type) || std::ranges::find(dismissed, message.Id) != dismissed.end();
        });
    }
}
