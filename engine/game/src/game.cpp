#include "crimson/game/game.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <iterator>
#include <ranges>
#include <string>
#include <unordered_set>
#include <utility>

#include "crimson/assets/asset_manager.hpp"
#include "crimson/core/log.hpp"
#include "crimson/game/spawner.hpp"
#include "crimson/scene/components.hpp"
#include "crimson/scene/derived_components.hpp"
#include "crimson/scene/code_component.hpp"
#include "crimson/scene/scene_instances.hpp"
#include "running_objects.hpp"
#include "scene_spawner.hpp"
#include "scope_tree.hpp"

namespace crimson
{
    namespace
    {
        // Sets the flag, and puts back what it was
        class During
        {
        public:
            explicit During(bool& flag) : m_flag(flag), m_before(std::exchange(flag, true)) {}
            ~During() { m_flag = m_before; }

            During(const During&) = delete;
            During& operator=(const During&) = delete;
        private:
            bool& m_flag;
            bool m_before;
        };

        int DepthOf(const SceneEntities& entities, entt::entity entity)
        {
            int depth = 0;
            for (entt::entity above = entities.Get<RelationshipComponent>(entity).Parent; above != entt::null;
                above = entities.Get<RelationshipComponent>(above).Parent)
            {
                ++depth;
            }

            return depth;
        }
    }

    Game::Game(Scene& scene, GameTiming timing)
        : m_entities(scene.Entities()), m_timing(timing), m_objects(std::make_unique<RunningObjects>(m_entities)),
          m_scopes(std::make_unique<ScopeTree>(m_entities, [this](entt::entity entity) { m_moved.push_back(entity); }))
    {
        ScopeContents(m_scopes->Top()).Add(m_time);
        m_entities.SetRunner(this);
        m_entities.Follow<InactiveInHierarchyComponent>(m_switches);
    }

    Game::~Game()
    {
        m_isStopping = true;
        const During busy(m_isBusy);

        End(m_objects->InOrder());

        m_entities.Unfollow<InactiveInHierarchyComponent>(m_switches);
        m_entities.SetRunner(nullptr);

        // What was asked for while everything stopped
        for (const entt::entity entity : m_destroyed)
        {
            if (m_entities.Valid(entity))
                m_entities.Destroy(m_entities.GetEntity(entity));
        }
        for (const Removal& removal : m_removed)
        {
            if (m_entities.Valid(removal.On))
                m_entities.TakeAway(removal.On, removal.Components);
        }
    }

    ScopeContents Game::TopScope()
    {
        assert(!m_isStarted && "What the whole scene has is added before it starts");
        return ScopeContents(m_scopes->Top());
    }

    void Game::Drive(FramePart& part)
    {
        assert(!m_isStarted && "What a frame has is added before it starts");
        m_parts.push_back(&part);
    }

    const Injectable* Game::FindInTop(const TypeInfo& type) const
    {
        return m_scopes->Top().Find(type);
    }

    void Game::Start()
    {
        assert(!m_isStarted && "It starts once");
        m_isStarted = true;

        // Those that came since this was made are among all there are
        m_added.clear();
        std::vector<Added> all;
        m_entities.ForEachObject([&](Entity entity, MutAnyPtr object) { all.push_back({ entity.GetRaw(), object.Type() }); });

        Bring(std::move(all));
    }

    void Game::Bring(std::vector<Added> added)
    {
        const During busy(m_isBusy);

        std::vector<RunningObject*> batch;
        const auto addMade = [&](RunningScope& scope)
        {
            // Unless it has another one, like a fake
            if (!scope.Has(TypeOf<Spawner>()))
                ScopeContents(scope).AddAs<Spawner, SceneSpawner>(*this);

            for (const Injectable& object : scope.Objects())
            {
                if (object.Owner && !m_objects->Find(object.Object))
                    batch.push_back(&m_objects->Add({ .Object = object.Object, .In = &scope, .On = scope.Top().GetRaw(),
                                                      .IsOfScope = true, .Calls = object.Calls }));
            }
        };

        const auto addPlaced = [&](CodeComponent& base, const MutAnyPtr& object)
        {
            const entt::entity on = base.GetEntity().GetRaw();
            if (!m_objects->Find(object)) // added twice
                batch.push_back(&m_objects->Add({ .Object = object, .In = &m_scopes->NearestOf(on), .On = on, .Calls = dynamic_cast<Callbacks*>(&base) }));
        };

        addMade(m_scopes->Top());

        // From the top down, and on one entity the scope first, as the others are in it
        struct Placed
        {
            int Depth;
            Scope* AsScope;
            CodeComponent* Base;
            MutAnyPtr Object;
        };

        std::vector<Placed> placed;
        for (const auto& [on, type] : added)
        {
            // It can have gone again since, or be about to
            CodeComponent* base = m_entities.Valid(on) && !m_entities.Has<LeavingComponent>(on) ? m_entities.FindObjectBase(on, *type) : nullptr;
            const MutAnyPtr object = base ? m_entities.FindObject(on, *type) : MutAnyPtr();
            if (base && !m_objects->Find(object))
                placed.push_back({ DepthOf(m_entities, on), dynamic_cast<Scope*>(base), base, object });
        }
        std::ranges::stable_sort(placed, {}, [](const Placed& entry) { return std::pair(entry.Depth, !entry.AsScope); });

        for (const auto& [depth, asScope, base, object] : placed)
        {
            if (!asScope)
            {
                addPlaced(*base, object);
                continue;
            }

            const entt::entity on = base->GetEntity().GetRaw();
            if (const Scope* other = m_scopes->MadeFrom(on))
            {
                if (other != asScope) // and not added twice
                    LOG_ERROR("[Game] An entity has one scope, so its {} does nothing", object.Type()->Name);
                continue;
            }

            // What ran there before may get other things now
            if (!m_objects->Under(on).empty())
                m_moved.push_back(on);

            RunningScope& scope = m_scopes->Make(on, *asScope);
            ScopeContents contents(scope);
            asScope->Configure(contents);
            addMade(scope);
        }

        // On a spawn, a scope can name a behaviour that waits for the end of the round. It comes along, so that who is given it is
        // known to be its user.
        for (const auto& [on, type] : m_added)
        {
            CodeComponent* base = m_entities.Valid(on) ? m_entities.FindObjectBase(on, *type) : nullptr;
            const MutAnyPtr object = base ? m_entities.FindObject(on, *type) : MutAnyPtr();
            if (base && m_scopes->Has(object))
                addPlaced(*base, object);
        }

        for (RunningObject* object : batch)
        {
            if (object->Calls)
            {
                object->Calls->m_type = object->Object.Type();
                object->Calls->m_isDestroyed = false; // which it is after a game before this one
            }

            m_objects->Give(*object);
        }

        m_objects->Sort(batch);

        for (RunningObject* object : batch)
        {
            object->IsReady = RunningObjects::IsMet(*object);
            if (!object->IsReady && !object->Misses && !object->IsInCircle)
                LOG_ERROR("[Game] {} isn't started, as something that it needs isn't", object->Label());

            if (ShouldRun(*object) && AreGivenCreated(*object))
                Create(*object);

            m_checked.push_back(object->On);
        }
    }

    Entity Game::Spawn(SceneID scene, const glm::vec3& position, Entity parent)
    {
        // Something can want to leave a mark when it is destroyed
        if (m_isStopping)
            return {};

        if (!parent || parent.Has<LeavingComponent>())
        {
            LOG_ERROR("[Game] Nothing is spawned under an entity that is gone or about to go");
            return {};
        }

        assert(parent.GetEntities() == &m_entities && "It is spawned in the scene that runs");

        auto* assets = Find<AssetManager>();
        if (!assets)
        {
            LOG_ERROR("[Game] Nothing can be spawned, as the top scope has no Asset Manager");
            return {};
        }

        // What else was added waits for the end of the round, and what is in this doesn't
        const bool isLoaded = assets->Load(AssetID(scene));
        std::vector<Added> others = std::exchange(m_added, {});
        const Entity top = isLoaded ? CreateSceneInstance(scene, parent, *assets, {}) : Entity{};
        std::vector<Added> spawned = std::exchange(m_added, std::move(others));

        if (!top)
        {
            LOG_ERROR("[Game] What is to be spawned is no scene, or can't be loaded");
            return {};
        }

        const glm::vec3 local(glm::inverse(parent.Get<WorldTransformComponent>().Matrix) * glm::vec4(position, 1.0f));
        top.Patch<TransformComponent>([&](TransformComponent& transform) { transform.Position = local; });

        Bring(std::move(spawned));
        return top;
    }

    bool Game::OnDestroy(Entity entity)
    {
        if (m_isChanging)
            return true;

        const std::vector<RunningObject*> objects = m_objects->Under(entity.GetRaw());
        for (const RunningObject* object : objects)
        {
            if (object->Calls)
            {
                object->Calls->m_isDestroyed = true;
                object->Calls->EndSubscriptions();
            }
        }

        if (!m_isBusy)
        {
            const During busy(m_isBusy);
            End(objects);
            return true;
        }

        m_destroyed.push_back(entity.GetRaw());
        return false;
    }

    void Game::OnRemove(Entity entity, std::span<const TypeInfo* const> components)
    {
        Removal removal{ entity.GetRaw(), { components.begin(), components.end() } };

        // Once is enough. The second time could take away what was added again after the first.
        for (const Removal& other : m_removed)
        {
            if (other.On == removal.On)
                std::erase_if(removal.Components, [&](const TypeInfo* component) { return std::ranges::contains(other.Components, component); });
        }

        if (m_isBusy)
        {
            m_removed.push_back(std::move(removal));
            return;
        }

        const During busy(m_isBusy);
        m_removed.push_front(std::move(removal));
        RemoveNext();
    }

    bool Game::OnKeep(Entity entity, const TypeInfo& component)
    {
        bool isKept = false;
        for (Removal& removal : m_removed)
        {
            if (removal.On == entity.GetRaw())
                isKept = std::erase(removal.Components, &component) > 0 || isKept;
        }

        return isKept;
    }

    void Game::OnAdd(Entity entity, const TypeInfo& object)
    {
        m_added.push_back({ entity.GetRaw(), &object });
    }

    void Game::ApplyChanges()
    {
        while (true)
        {
            m_scopes->FreeGone();

            // The scene works out what is switched off when that is read, and tells the SwitchFollower
            static_cast<void>(m_entities.View<InactiveInHierarchyComponent>());

            if (m_destroyed.empty() && m_removed.empty() && m_added.empty() && m_moved.empty() && m_checked.empty())
                return;

            while (!m_destroyed.empty())
            {
                const entt::entity entity = m_destroyed.front();
                m_destroyed.pop_front();

                // It can have been under another one that went
                if (m_entities.Valid(entity))
                    DestroyNow(entity);
            }

            while (!m_removed.empty())
                RemoveNext();

            if (!m_added.empty())
                Bring(std::exchange(m_added, {}));
            if (!m_moved.empty())
                GiveAgain(std::exchange(m_moved, {}));

            Check(std::exchange(m_checked, {}));
        }
    }

    void Game::DestroyNow(entt::entity entity)
    {
        End(m_objects->Under(entity));

        const During changing(m_isChanging);
        m_entities.Destroy(m_entities.GetEntity(entity));
    }

    void Game::RemoveNext()
    {
        // What is called in here can add to the list, which leaves this one where it is, and can keep some of its components
        Removal& removal = m_removed.front();
        const entt::entity on = removal.On;
        if (!m_entities.Valid(on))
        {
            m_removed.pop_front();
            return;
        }

        std::vector<const TypeInfo*> types;
        std::ranges::copy_if(removal.Components, std::back_inserter(types), [](const TypeInfo* type) { return CodeComponentOf(*type) != nullptr; });
        std::erase_if(removal.Components, [](const TypeInfo* type) { return CodeComponentOf(*type) != nullptr; });

        std::vector<RunningObject*> gone;
        for (const TypeInfo* type : types)
        {
            if (RunningObject* object = m_objects->Find(m_entities.FindObject(on, *type)))
                gone.push_back(object);
        }

        // The objects leave the entity and the scope its place before anything is called, so nothing that is made in there is given
        // one of them, and another can be added
        const Scope* madeFrom = m_scopes->MadeFrom(on);
        const std::vector<StoredCodeComponent> taken = m_entities.TakeAway(on, types);
        std::unique_ptr<RunningScope> scope;

        if (madeFrom && std::ranges::any_of(taken, [&](const StoredCodeComponent& object) { return dynamic_cast<const Scope*>(object.Owner.get()) == madeFrom; }))
        {
            // With a scope goes what it made, and what is under it is in the one above now
            scope = m_scopes->Remove(on);
            std::ranges::copy_if(m_objects->On(on), std::back_inserter(gone),
                                 [&](const RunningObject* object) { return object->IsOfScope && object->In == scope.get(); });
            m_moved.push_back(on);
        }

        End(std::move(gone));

        // The plain ones after that, as the objects could need them until now
        m_entities.TakeAway(on, removal.Components);
        m_removed.pop_front();
    }

    void Game::End(std::vector<RunningObject*> objects)
    {
        std::ranges::sort(objects, std::ranges::greater{}, &RunningObject::Rank);
        const std::unordered_set<RunningObject*> gone(objects.begin(), objects.end());

        // First who stays stops using them, while they still work
        std::vector<RunningObject*> users;
        for (const RunningObject* object : objects)
        {
            for (RunningObject* user : object->Users)
            {
                if (gone.contains(user) || std::ranges::contains(users, user))
                    continue;

                if (!m_entities.Has<LeavingComponent>(user->On))
                {
                    const auto injection = std::ranges::find(user->Injections, object, &RunningObject::Injection::From);
                    LOG_ERROR("[Game] {} stops, as the {} it was given is destroyed", user->Label(), injection->Need->Type->Name);
                }

                user->Misses = true;
                users.push_back(user);
            }
        }

        // Nor is it given to anyone who comes while these are called. A scope can have a behaviour of any entity.
        for (const RunningObject* object : objects)
        {
            if (!object->IsOfScope)
                m_scopes->Forget(object->Object);
        }

        if (!users.empty())
            UpdateReady();

        for (RunningObject* object : objects)
        {
            Disconnect(*object);

            if (!object->Calls)
                continue;

            object->Calls->m_isDestroyed = true;
            if (object->IsCreated)
                Guarded(*object->Calls, "OnDestroyed", [&] { object->Calls->OnDestroyed(); });
        }

        for (RunningObject* user : users)
            RunningObjects::TakeBack(*user, gone);

        m_objects->Remove(objects);
    }

    void Game::GiveAgain(const std::vector<entt::entity>& moved)
    {
        std::vector<RunningObject*> changed;
        for (const entt::entity entity : moved)
        {
            if (!m_entities.Valid(entity))
                continue;

            for (RunningObject* object : m_objects->Under(entity))
            {
                if (m_entities.Has<LeavingComponent>(object->On))
                    continue;

                if (!object->IsOfScope)
                    object->In = &m_scopes->NearestOf(object->On);

                if ((object->Misses || m_objects->WouldGiveOther(*object)) && !std::ranges::contains(changed, object))
                    changed.push_back(object);
            }
        }

        if (changed.empty())
            return;

        // First those that will miss something, with who was given them
        for (RunningObject* object : changed)
            object->Misses = object->Misses || !m_objects->CanGive(*object);
        UpdateReady();

        std::ranges::sort(changed, std::ranges::greater{}, &RunningObject::Rank);
        for (RunningObject* object : changed)
            Disconnect(*object);

        for (RunningObject* object : changed | std::views::reverse)
        {
            m_objects->Give(*object);
            m_checked.push_back(object->On);
        }

        // The order of the others can follow from what these have now
        m_objects->SortAll();
        std::ranges::sort(m_connected, {}, &RunningObject::Rank);
        UpdateReady();
    }

    void Game::UpdateReady()
    {
        std::vector<RunningObject*> stopped;
        for (RunningObject* object : m_objects->InOrder())
        {
            const bool isReady = RunningObjects::IsMet(*object);
            if (isReady == std::exchange(object->IsReady, isReady))
                continue;

            if (isReady)
                m_checked.push_back(object->On);
            else
                stopped.push_back(object);
        }

        for (RunningObject* object : stopped | std::views::reverse)
            Disconnect(*object);
    }

    bool Game::ShouldRun(const RunningObject& object) const
    {
        return object.Calls && object.IsReady && !m_entities.Has<LeavingComponent>(object.On) && !m_entities.Has<InactiveInHierarchyComponent>(object.On);
    }

    bool Game::AreGivenCreated(const RunningObject& object) const
    {
        return std::ranges::all_of(object.Injections, [&](const RunningObject::Injection& injection)
        {
            const RunningObject* from = injection.From;
            if (!from || m_entities.Has<InactiveInHierarchyComponent>(from->On))
                return true;

            return from->Calls ? from->IsCreated : AreGivenCreated(*from);
        });
    }

    bool Game::AreGivenConnected(const RunningObject& object) const
    {
        return std::ranges::all_of(object.Injections, [&](const RunningObject::Injection& injection)
        {
            const RunningObject* from = injection.From;
            if (!from || m_entities.Has<InactiveInHierarchyComponent>(from->On))
                return true;

            return from->Calls ? from->Calls->IsConnected() : AreGivenConnected(*from);
        });
    }

    void Game::Check(const std::vector<entt::entity>& entities)
    {
        std::vector<RunningObject*> starts;
        std::vector<RunningObject*> stops;

        for (const entt::entity entity : std::unordered_set<entt::entity>(entities.begin(), entities.end()))
        {
            // What is leaving stops when it goes, after who was given it
            if (!m_entities.Valid(entity) || m_entities.Has<LeavingComponent>(entity))
                continue;

            for (RunningObject* object : m_objects->On(entity))
            {
                const bool isConnected = object->Calls && object->Calls->m_isConnected;
                if (ShouldRun(*object) != isConnected)
                    (isConnected ? stops : starts).push_back(object);
            }
        }

        std::ranges::sort(starts, {}, &RunningObject::Rank);
        std::ranges::sort(stops, std::ranges::greater{}, &RunningObject::Rank);

        for (RunningObject* object : stops)
            Disconnect(*object);

        // One before it can have destroyed it, or switched it off, or done that to what it was given. Then it is looked at again after
        // that is done.
        for (RunningObject* object : starts)
        {
            if (!ShouldRun(*object))
                continue;

            if (AreGivenCreated(*object))
                Create(*object);
            else
                m_checked.push_back(object->On);
        }
        for (RunningObject* object : starts)
        {
            if (!ShouldRun(*object))
                continue;

            if (object->IsCreated && AreGivenConnected(*object))
                Connect(*object);
            else
                m_checked.push_back(object->On);
        }
    }

    void Game::Create(RunningObject& object)
    {
        if (!std::exchange(object.IsCreated, true))
            Guarded(*object.Calls, "OnCreated", [&] { object.Calls->OnCreated(); });
    }

    void Game::Connect(RunningObject& object)
    {
        object.Calls->m_isConnected = true;
        m_connected.insert(std::ranges::upper_bound(m_connected, object.Rank, {}, &RunningObject::Rank), &object);
        Guarded(*object.Calls, "OnConnected", [&] { object.Calls->OnConnected(); });
    }

    void Game::Disconnect(RunningObject& object)
    {
        if (!object.Calls || !object.Calls->m_isConnected)
            return;

        Guarded(*object.Calls, "OnDisconnected", [&] { object.Calls->OnDisconnected(); });
        object.Calls->EndSubscriptions();
        object.Calls->m_isConnected = false;
        std::erase(m_connected, &object);
    }

    void Game::Call(void (Callbacks::* callback)(), std::string_view name)
    {
        ApplyChanges();

        for (const RunningObject* object : m_connected)
        {
            if (!object->Calls->IsDestroyed())
                Guarded(*object->Calls, name, [&] { (object->Calls->*callback)(); });
        }
    }

    void Game::RunFrame(double seconds)
    {
        assert(m_isStarted && "Start comes first");
        assert(!m_isBusy && "What a frame calls can't run one");
        const During busy(m_isBusy);

        const double frame = std::min(seconds, m_timing.LongestFrame);
        const double unstepped = m_unstepped + frame;
        m_unstepped = std::fmod(unstepped, m_timing.Step);

        const auto steps = std::lround((unstepped - m_unstepped) / m_timing.Step);
        const auto fraction = static_cast<float>(m_unstepped / m_timing.Step);

        const Time frameTime{ static_cast<float>(frame), m_elapsed, fraction };
        m_elapsed += frame;

        m_time = frameTime;

        for (FramePart* part : m_parts)
            part->BeginFrame(m_time.Delta);

        // So that who was just added hears of the events too
        ApplyChanges();
        for (FramePart* part : m_parts)
            part->SendEvents();

        for (long step = 0; step < steps; ++step)
        {
            m_time = { static_cast<float>(m_timing.Step), static_cast<double>(m_steps) * m_timing.Step, fraction };
            ++m_steps;

            for (FramePart* part : m_parts)
                part->BeginStep();
            Call(&Callbacks::BeforePhysics, "BeforePhysics");

            // What was just destroyed mustn't collide any more
            ApplyChanges();
            for (FramePart* part : m_parts)
                part->Step(m_time.Delta);
            Call(&Callbacks::AfterPhysics, "AfterPhysics");
        }

        m_time = frameTime;

        for (FramePart* part : m_parts)
            part->EndSteps();
        for (FramePart* part : m_parts)
            part->Show(fraction);
        Call(&Callbacks::Update, "Update");
        Call(&Callbacks::LateUpdate, "LateUpdate");
        ApplyChanges();

        // Again, for the bodies whose parent was moved since
        for (FramePart* part : m_parts)
            part->Show(fraction);
    }
}
