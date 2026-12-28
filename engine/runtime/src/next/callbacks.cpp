#include "crimson/runtime/next/callbacks.hpp"

#include <format>

#include "crimson/core/log.hpp"
#include "crimson/scene/components.hpp"
#include "crimson/scene/entity.hpp"
#include "crimson/scene/entity_object.hpp"

namespace crimson::next
{
    Callbacks::~Callbacks()
    {
        EndSubscriptions();
    }

    std::string Callbacks::Label() const
    {
        const std::string name = m_type ? m_type->Name : "An object that no game has";

        const auto* object = dynamic_cast<const EntityObject*>(this);
        const ConstEntity entity = object ? object->GetEntity() : Entity{};
        if (!entity)
            return name;

        const auto* named = entity.TryGet<NameComponent>();
        return std::format("{} on '{}'", name, named && !named->Name.empty() ? named->Name : entity.Get<IdComponent>().Id.ToString());
    }

    bool Callbacks::Listen(std::shared_ptr<Link> link)
    {
        if (m_isDestroyed)
            return false;

        if (!m_isConnected)
        {
            LOG_ERROR("[Game] {} can't subscribe while it isn't connected. OnConnected is the place for it.", Label());
            return false;
        }

        // The ones that were cancelled, or whose event is gone, would pile up in an object that stays
        std::erase_if(m_links, [](const auto& old) { return !old->Active; });
        m_links.push_back(std::move(link));
        return true;
    }

    void Callbacks::EndSubscriptions()
    {
        for (const std::shared_ptr<Link>& link : m_links)
            link->Active = false;

        m_links.clear();
    }

    void LogFailure(const Callbacks& who, std::string_view when, std::string_view what)
    {
        LOG_ERROR("[Game] {} failed in {}: {}", who.Label(), when, what);
    }
}
