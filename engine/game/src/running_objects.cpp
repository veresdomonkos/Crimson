#include "running_objects.hpp"

#include <algorithm>
#include <cassert>
#include <functional>
#include <string>
#include <utility>

#include "crimson/core/log.hpp"
#include "crimson/scene/components.hpp"
#include "crimson/scene/entity.hpp"
#include "crimson/scene/code_component.hpp"
#include "crimson/reflection/erased_access.hpp"

namespace crimson
{
    static void* AddressOf(const MutAnyPtr& object)
    {
        return object ? ErasedAccess::Data(object, *object.Type()) : nullptr;
    }

    RunningObject& RunningObjects::Add(RunningObject object)
    {
        auto added = std::make_unique<RunningObject>(std::move(object));
        RunningObject& running = *added;

        m_objects.emplace(AddressOf(running.Object), std::move(added));
        m_on[running.On].push_back(&running);
        return running;
    }

    void RunningObjects::Remove(const std::vector<RunningObject*>& objects)
    {
        // All of it first, as they can use each other in a circle
        for (RunningObject* object : objects)
        {
            StopUsing(*object);
            for (const NeedInfo& need : object->Object.Type()->Needs)
                need.Set(AddressOf(object->Object), nullptr);
        }

        for (const RunningObject* object : objects)
        {
            assert(object->Users.empty() && "Someone was given it, and would keep a pointer to it");

            const auto on = m_on.find(object->On);
            std::erase(on->second, object);
            if (on->second.empty())
                m_on.erase(on);

            m_objects.erase(AddressOf(object->Object));
        }
    }

    RunningObject* RunningObjects::Find(const MutAnyPtr& object) const
    {
        const auto found = m_objects.find(AddressOf(object));
        return found != m_objects.end() ? found->second.get() : nullptr;
    }

    const std::vector<RunningObject*>& RunningObjects::On(entt::entity entity) const
    {
        static const std::vector<RunningObject*> kNone;
        const auto on = m_on.find(entity);
        return on != m_on.end() ? on->second : kNone;
    }

    std::vector<RunningObject*> RunningObjects::Under(entt::entity entity) const
    {
        std::vector<RunningObject*> under;

        const std::function<void(entt::entity)> add = [&](entt::entity at)
        {
            const std::vector<RunningObject*>& on = On(at);
            under.insert(under.end(), on.begin(), on.end());

            for (const entt::entity child : m_entities.Get<RelationshipComponent>(at).Children)
                add(child);
        };

        add(entity);
        return under;
    }

    std::vector<RunningObject*> RunningObjects::InOrder() const
    {
        std::vector<RunningObject*> all;
        all.reserve(m_objects.size());
        for (const auto& [address, object] : m_objects)
            all.push_back(object.get());

        std::ranges::sort(all, {}, &RunningObject::Rank);
        return all;
    }

    std::pair<void*, RunningObject*> RunningObjects::Look(const RunningObject& object, const NeedInfo& need) const
    {
        MutAnyPtr found;

        if (need.From == NeedFrom::Scope)
        {
            const Injectable* inScope = object.In->Find(*need.Type);
            if (!inScope)
                return {};

            // A behaviour that is about to be removed isn't given to anyone any more
            RunningObject* from = Find(inScope->Object);
            if (from && !from->IsOfScope && m_entities.IsRemoving(from->On, *from->Object.Type()))
                return {};

            return { AddressOf(inScope->InjectedAs), from };
        }
        else if (m_entities.IsRemoving(object.On, *need.Type))
        {
            return {};
        }
        else if (CodeComponentOf(*need.Type))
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

    void RunningObjects::Give(RunningObject& object)
    {
        StopUsing(object);
        object.Misses = false;

        void* self = AddressOf(object.Object);
        for (const NeedInfo& need : object.Object.Type()->Needs)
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

            object.Injections.push_back({ &need, value, provider });
            if (provider)
                provider->Users.insert(&object);
        }
    }

    void RunningObjects::StopUsing(RunningObject& object)
    {
        for (const RunningObject::Injection& injection : object.Injections)
        {
            if (injection.From)
                injection.From->Users.erase(&object);
        }

        object.Injections.clear();
    }

    void RunningObjects::TakeBack(RunningObject& user, const std::unordered_set<RunningObject*>& providers)
    {
        std::erase_if(user.Injections, [&](const RunningObject::Injection& injection)
        {
            if (!injection.From || !providers.contains(injection.From))
                return false;

            injection.Need->Set(AddressOf(user.Object), nullptr);
            injection.From->Users.erase(&user);
            return true;
        });
    }

    bool RunningObjects::CanGive(const RunningObject& object) const
    {
        return std::ranges::all_of(object.Object.Type()->Needs, [&](const NeedInfo& need) { return Look(object, need).first != nullptr; });
    }

    bool RunningObjects::WouldGiveOther(const RunningObject& object) const
    {
        return std::ranges::any_of(object.Object.Type()->Needs, [&](const NeedInfo& need)
        {
            if (need.From != NeedFrom::Scope)
                return false;

            const auto injection = std::ranges::find(object.Injections, &need, &RunningObject::Injection::Need);
            return Look(object, need).first != (injection != object.Injections.end() ? injection->Value : nullptr);
        });
    }

    void RunningObjects::Sort(std::vector<RunningObject*>& objects)
    {
        std::unordered_set<RunningObject*> left(objects.begin(), objects.end());
        std::vector<RunningObject*> sorted;
        std::vector<RunningObject*> path; // from who needs to what is needed
        std::unordered_set<RunningObject*> inCircle;

        const std::function<void(RunningObject*)> visit = [&](RunningObject* object)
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
            for (const RunningObject::Injection& injection : object->Injections)
            {
                if (injection.From)
                    visit(injection.From);
            }
            path.pop_back();

            left.erase(object);
            sorted.push_back(object);
        };

        for (RunningObject* object : objects)
            visit(object);

        objects = std::move(sorted);
        for (RunningObject* object : objects)
        {
            object->Rank = ++m_lastRank;
            object->IsInCircle = inCircle.contains(object);
        }
    }

    void RunningObjects::SortAll()
    {
        std::vector<RunningObject*> all = InOrder();
        m_lastRank = 0;
        Sort(all);
    }

    bool RunningObjects::IsMet(const RunningObject& object)
    {
        return !object.Misses && !object.IsInCircle
            && std::ranges::all_of(object.Injections,
                                   [](const RunningObject::Injection& injection) { return !injection.From || injection.From->IsReady; });
    }
}
