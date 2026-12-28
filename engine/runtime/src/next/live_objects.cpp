#include "live_objects.hpp"

#include <algorithm>
#include <functional>
#include <string>
#include <utility>

#include "crimson/core/log.hpp"
#include "crimson/scene/components.hpp"
#include "crimson/scene/entity.hpp"
#include "crimson/scene/entity_object.hpp"
#include "crimson/types/erased_access.hpp"

namespace crimson::next
{
    static void* AddressOf(const MutAnyPtr& object)
    {
        return object ? ErasedAccess::Data(object, *object.Type()) : nullptr;
    }

    LiveObject& LiveObjects::Add(LiveObject object)
    {
        auto added = std::make_unique<LiveObject>(std::move(object));
        LiveObject& live = *added;

        m_objects.emplace(AddressOf(live.Found), std::move(added));
        m_on[live.On].push_back(&live);
        return live;
    }

    void LiveObjects::Remove(const std::vector<LiveObject*>& objects)
    {
        // All of it first, as they can use each other in a circle
        for (LiveObject* object : objects)
            StopUsing(*object);

        for (const LiveObject* object : objects)
        {
            const auto on = m_on.find(object->On);
            std::erase(on->second, object);
            if (on->second.empty())
                m_on.erase(on);

            m_objects.erase(AddressOf(object->Found));
        }
    }

    LiveObject* LiveObjects::Find(const MutAnyPtr& found) const
    {
        const auto object = m_objects.find(AddressOf(found));
        return object != m_objects.end() ? object->second.get() : nullptr;
    }

    const std::vector<LiveObject*>& LiveObjects::On(entt::entity entity) const
    {
        static const std::vector<LiveObject*> kNone;
        const auto on = m_on.find(entity);
        return on != m_on.end() ? on->second : kNone;
    }

    std::vector<LiveObject*> LiveObjects::Under(entt::entity entity) const
    {
        std::vector<LiveObject*> under;

        const std::function<void(entt::entity)> add = [&](entt::entity at)
        {
            const std::vector<LiveObject*>& on = On(at);
            under.insert(under.end(), on.begin(), on.end());

            for (const entt::entity child : m_entities.Get<RelationshipComponent>(at).Children)
                add(child);
        };

        add(entity);
        return under;
    }

    std::vector<LiveObject*> LiveObjects::InOrder() const
    {
        std::vector<LiveObject*> all;
        all.reserve(m_objects.size());
        for (const auto& [address, object] : m_objects)
            all.push_back(object.get());

        std::ranges::sort(all, {}, &LiveObject::Rank);
        return all;
    }

    std::pair<void*, LiveObject*> LiveObjects::Look(const LiveObject& object, const NeedInfo& need) const
    {
        MutAnyPtr found;

        if (need.From == NeedFrom::Scope)
        {
            if (const ScopeObject* inScope = object.In->Find(*need.Type))
                found = inScope->Found;
        }
        else if (EntityObjectOf(*need.Type))
        {
            found = m_entities.FindObject(object.On, *need.Type);
        }
        else if (m_entities.Has(object.On, *need.Type))
        {
            // A component that is plain data is given as the id of its entity
            return { const_cast<EntityID*>(&m_entities.Get<IdComponent>(object.On).Id), nullptr };
        }

        return { AddressOf(found), found ? Find(found) : nullptr };
    }

    void LiveObjects::Give(LiveObject& object)
    {
        StopUsing(object);
        object.Misses = false;

        void* self = AddressOf(object.Self);
        for (const NeedInfo& need : object.Self.Type()->Needs)
        {
            const auto [value, provider] = Look(object, need);
            need.Set(self, value);

            if (!value)
            {
                LOG_ERROR("[Game] {} isn't started: it needs {}, which {}", object.Label(), need.Type->Name,
                          need.From == NeedFrom::Scope ? "neither its scope nor one above has" : "its entity doesn't have");
                object.Misses = true;
                continue;
            }

            object.Uses.push_back({ &need, value, provider });
            if (provider)
                provider->Users.insert(&object);
        }
    }

    void LiveObjects::StopUsing(LiveObject& object)
    {
        for (const LiveObject::Use& use : object.Uses)
        {
            if (use.Provider)
                use.Provider->Users.erase(&object);
        }

        object.Uses.clear();
    }

    void LiveObjects::TakeBack(LiveObject& user, const std::unordered_set<LiveObject*>& providers)
    {
        std::erase_if(user.Uses, [&](const LiveObject::Use& use)
        {
            if (!use.Provider || !providers.contains(use.Provider))
                return false;

            use.Need->Set(AddressOf(user.Self), nullptr);
            use.Provider->Users.erase(&user);
            return true;
        });
    }

    bool LiveObjects::WouldGiveOther(const LiveObject& object) const
    {
        return std::ranges::any_of(object.Self.Type()->Needs, [&](const NeedInfo& need)
        {
            if (need.From != NeedFrom::Scope)
                return false;

            const auto use = std::ranges::find(object.Uses, &need, &LiveObject::Use::Need);
            return Look(object, need).first != (use != object.Uses.end() ? use->Value : nullptr);
        });
    }

    void LiveObjects::Sort(std::vector<LiveObject*>& objects)
    {
        std::unordered_set<LiveObject*> left(objects.begin(), objects.end());
        std::vector<LiveObject*> sorted;
        std::vector<LiveObject*> path; // from who needs to what is needed
        std::unordered_set<LiveObject*> inCircle;

        const std::function<void(LiveObject*)> visit = [&](LiveObject* object)
        {
            if (!left.contains(object))
                return;

            if (const auto start = std::ranges::find(path, object); start != path.end())
            {
                std::string names;
                bool isKnown = true;
                for (auto at = start; at != path.end(); ++at)
                {
                    names += (names.empty() ? "" : ", ") + (*at)->Label();
                    isKnown = isKnown && (*at)->IsInCircle;
                    inCircle.insert(*at);
                }

                if (!isKnown)
                    LOG_ERROR("[Game] These need each other, so none of them is started: {}", names);
                return;
            }

            path.push_back(object);
            for (const LiveObject::Use& use : object->Uses)
            {
                if (use.Provider)
                    visit(use.Provider);
            }
            path.pop_back();

            left.erase(object);
            sorted.push_back(object);
        };

        for (LiveObject* object : objects)
            visit(object);

        objects = std::move(sorted);
        for (LiveObject* object : objects)
        {
            object->Rank = ++m_lastRank;
            object->IsInCircle = inCircle.contains(object);
        }
    }

    void LiveObjects::SortAll()
    {
        std::vector<LiveObject*> all = InOrder();
        m_lastRank = 0;
        Sort(all);
    }

    bool LiveObjects::IsMet(const LiveObject& object)
    {
        return !object.Misses && !object.IsInCircle
            && std::ranges::all_of(object.Uses, [](const LiveObject::Use& use) { return !use.Provider || use.Provider->IsReady; });
    }
}
