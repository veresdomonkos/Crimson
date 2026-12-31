#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/bootstrap/engine.hpp>
#include <crimson/core/log.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/game/all.hpp>
#include <crimson/game/behaviour.hpp>
#include <crimson/game/event.hpp>
#include <crimson/game/game.hpp>
#include <crimson/game/message.hpp>
#include <crimson/game/scope.hpp>
#include <crimson/physics/physics.hpp>
#include <crimson/reflection/class_builder.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/derived_components.hpp>
#include <crimson/scene/entity.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/scene/scene.hpp>
#include <crimson/scene/scene_asset.hpp>

#include "support/fake_physics.hpp"
#include "support/scene_files.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::tests::FakePhysics;
using crimson::tests::TempFolder;

// A game in which everything comes, goes and moves at random, also from inside every callback, and that is compared with what
// this file works out on its own after each round. The numbers come from the seed alone, which a failure names, so it repeats.
namespace
{
    class Life;
    class Chaos;

    // What every event but those of physics says: which one it is, a message by its Publisher
    struct Ping
    {
        const void* Event;
    };

    // Something that an object was given
    struct Given
    {
        std::string_view What;
        const Life* Now;
        const Life* Expected; // by where the object is, or null
    };

    // What the test knows of one object, which tells it of every callback
    class Life
    {
    public:
        std::string_view Kind;
        Entity At; // of a scope's object, the entity of the scope
        bool IsCreated = false;
        bool Runs = false;
        bool IsEnded = false;
        bool IsDoomed = false;   // Destroy was called for it
        bool IsRemoving = false; // Remove was
        int UpdatedIn = 0;       // the frame

        explicit Life(std::string_view kind);
        virtual ~Life();

        Life(const Life&) = delete;
        Life& operator=(const Life&) = delete;

        [[nodiscard]] virtual std::vector<Given> Givens() const { return {}; }
        [[nodiscard]] virtual Entity Where() const { return At; }

        void Created();
        void Connected();
        void Disconnected();
        void Destroyed();
        void Called(std::string_view callback);
        void Updated();

        // An event told it something
        void Heard(const void* event, std::string_view what);
    private:
        // Whether what it was given is there, and as far as it should be
        void CheckGivens(std::string_view callback, const std::function<bool(const Life&)>& isFine) const;
    };

    template <typename Base>
    class Tracked : public Life, public Base
    {
    public:
        using Life::Life;

        void OnCreated() override { Created(); }
        void OnConnected() override { Subscribe(); Connected(); }
        void OnDisconnected() override { Disconnected(); }
        void OnDestroyed() override { Destroyed(); }
        void BeforePhysics() override { Called("BeforePhysics"); }
        void AfterPhysics() override { Called("AfterPhysics"); }
        void Update() override { Updated(); }
        void LateUpdate() override { Called("LateUpdate"); }

    protected:
        virtual void Subscribe() {}

        void HearPing(const Ping& ping) { Heard(ping.Event, "an event"); }

        // The event can be the Event itself, or the Subscriber of a message, which goes by its Publisher
        template <typename E>
        void Listen(E& event, const void* key) { Took(key, event.Subscribe(this, &Tracked::HearPing)); }

        void Took(const void* event, Subscription subscription);
    };

    // Plain classes of a scope
    class Tool : public Life
    {
    public:
        Tool() : Life("Tool") {}
    };

    class Bell : public Life
    {
    public:
        Event<Ping> Rang;
        Bell() : Life("Bell") {}
        ~Bell() override;
    };

    void Describe(TypeBuilder<Tool>& tool) { tool.Named("Tool"); }
    void Describe(TypeBuilder<Bell>& bell) { bell.Named("Bell"); }

    struct WeightComponent
    {
        int Kilos = 1;
    };

    void Describe(ComponentBuilder<WeightComponent>& weight) { weight.Named("weight", "Weight").Export("kilos", &WeightComponent::Kilos); }

    class Walker : public Tracked<Behaviour>
    {
    public:
        Tool* Uses = nullptr;
        Event<Ping> Stepped;

        Walker() : Tracked("Walker") {}
        ~Walker() override;
        [[nodiscard]] Entity Where() const override { return GetEntity(); }
        [[nodiscard]] std::vector<Given> Givens() const override;
    };

    void Describe(BehaviourBuilder<Walker>& walker) { walker.Named("walker", "Walker").Inject(&Walker::Uses); }

    class Keeper : public Tracked<EntryPoint>
    {
    public:
        Tool* Keeps = nullptr;
        All<Walker>* Walkers = nullptr;

        Keeper() : Tracked("Keeper") {}
        [[nodiscard]] std::vector<Given> Givens() const override;
    };

    void Describe(ClassBuilder<Keeper>& keeper) { keeper.Named("Keeper").Inject(&Keeper::Keeps).Inject(&Keeper::Walkers); }

    // Has a behaviour that its scope names
    class Boss : public Tracked<EntryPoint>
    {
    public:
        Walker* Sends = nullptr;
        Keeper* Asks = nullptr;

        Boss() : Tracked("Boss") {}
        [[nodiscard]] std::vector<Given> Givens() const override;
    protected:
        void Subscribe() override { Listen(Sends->Stepped, &Sends->Stepped); }
    };

    void Describe(ClassBuilder<Boss>& boss) { boss.Named("Boss").Inject(&Boss::Sends).Inject(&Boss::Asks); }

    class Rider : public Tracked<Behaviour>
    {
    public:
        Walker* On = nullptr;
        Keeper* Of = nullptr;
        ComponentID<WeightComponent> Weight;

        Rider() : Tracked("Rider") {}
        [[nodiscard]] Entity Where() const override { return GetEntity(); }
        [[nodiscard]] std::vector<Given> Givens() const override;
    protected:
        void Subscribe() override { Listen(On->Stepped, &On->Stepped); }
    };

    void Describe(BehaviourBuilder<Rider>& rider)
    {
        rider.Named("rider", "Rider").Require(&Rider::On).Inject(&Rider::Of).Require(&Rider::Weight);
    }

    // Listens to all there is: a bell, a message, what it touches, and now and then a Walker that nobody gave it
    class Hearer : public Tracked<Behaviour>
    {
    public:
        Bell* Hears = nullptr;
        Subscriber<Ping>* Messages = nullptr;
        Publisher<Ping>* Says = nullptr;
        Physics* Touches = nullptr;

        Hearer() : Tracked("Hearer") {}
        [[nodiscard]] Entity Where() const override { return GetEntity(); }
        [[nodiscard]] std::vector<Given> Givens() const override;

        void ListenTo(Walker& walker) { Listen(walker.Stepped, &walker.Stepped); }
    protected:
        void Subscribe() override;
    private:
        void Hit(const Collision& hit) { Heard(&Touches->OnCollisionEnter(hit.Self.Body), "a collision"); }
        void GoIn(const Trigger& trigger) { Heard(&Touches->OnTriggerEnter(trigger.Self.Body), "a trigger"); }
        void GoOut(const Trigger& trigger) { Heard(&Touches->OnTriggerExit(trigger.Self.Body), "a trigger"); }
    };

    void Describe(BehaviourBuilder<Hearer>& hearer) { hearer.Named("hearer", "Hearer").Inject(&Hearer::Hears).Inject(&Hearer::Messages).Inject(&Hearer::Says).Inject(&Hearer::Touches); }

    // The only class of scopes, which has what its fields say
    class Place : public Scope
    {
    public:
        bool HasTool = false;
        bool HasKeeper = false;
        bool HasBell = false;
        bool HasMessage = false;
        ComponentID<Walker> Lends; // with a Boss for it

        bool IsRemoving = false;
        bool IsConfigured = false;
        bool OwnMessage = false; // what Configure added, as the fields can change after it
        Tool* OwnTool = nullptr;
        Keeper* OwnKeeper = nullptr;
        Bell* OwnBell = nullptr;
        Boss* OwnBoss = nullptr;
        Walker* Lent = nullptr; // until that is gone

        Place();
        ~Place() override;

        void Configure(ScopeContents& contents) override;

        // The objects that the engine calls
        [[nodiscard]] std::vector<Life*> Called() const;
    };

    void Describe(ScopeBuilder<Place>& place)
    {
        place.Named("place", "Place").Export("tool", &Place::HasTool).Export("keeper", &Place::HasKeeper).Export("bell", &Place::HasBell)
            .Export("message", &Place::HasMessage)
            .Export("lends", &Place::Lends);
    }

    // One subscription, as this file says it should be
    struct Ticket
    {
        Life* Listener;
        const void* Event;
        Subscription Held;
        int Since;     // the last send before it
        bool IsLive = true;
        std::vector<int> Heard; // the sends
    };

    // What there is, what happens to it, and what was wrong
    class Chaos
    {
    public:
        inline static Chaos* Now = nullptr;

        std::unordered_set<Life*> Alive;
        std::unordered_set<Place*> Places;
        std::vector<std::string> Failures;
        Scene World;
        Bell TopBell; // these are lent to the top scope
        Tool TopTool;
        int Frame = 0;
        uint64_t Trace = 14695981039346656037u; // of every callback in order, to compare two runs

        Chaos(uint32_t seed, AssetManager& assets, SceneID prefab);
        ~Chaos();

        Chaos(const Chaos&) = delete;
        Chaos& operator=(const Chaos&) = delete;

        void Run(int frames);

        void Fail(std::string_view what);
        void Fail(const Life& who, std::string_view what) { Fail(std::string(who.Kind) + ": " + std::string(what)); }

        // Also for a pointer to what is gone, which isn't looked into
        [[nodiscard]] bool IsAlive(const Life* life) const { return Alive.contains(const_cast<Life*>(life)); }

        void Note(const Life& who, std::string_view callback);

        void Took(Life& listener, const void* event, Subscription subscription);
        void Heard(Life& listener, const void* event, std::string_view what);

        // The subscriptions of the listener, or to the event, are over
        void EndTickets(const Life& listener);
        void EndTickets(const void* event);

        [[nodiscard]] bool OneIn(size_t count) { return Pick(count) == 0; }
        [[nodiscard]] ComponentID<Walker> PickWalker();

        // Does something in one of a few callbacks
        void MaybeAct();

        template <typename T>
        [[nodiscard]] const T* Nearest(Entity from, T* Place::* own, const T* atTop)
        {
            for (Entity at = from; at; at = World.Entities().GetEntity(at.Get<RelationshipComponent>().Parent))
            {
                if (const Place* place = at.TryGet<Place>(); place && place->IsConfigured && place->*own)
                    return place->*own;
            }

            return atTop;
        }

        [[nodiscard]] const Tool* TopToolIfAny() const { return m_hasTopTool ? &TopTool : nullptr; }
    private:
        [[nodiscard]] size_t Pick(size_t count) { return m_random() % count; }
        [[nodiscard]] std::vector<Entity> Entities();
        [[nodiscard]] std::vector<Life*> LivesOn(Entity entity);
        [[nodiscard]] Entity PickEntity(bool withRoot);

        void Act();
        void SendSomething();
        void ChangeSubscription();

        // Sends the events by the call, and checks that who listens to them all along hears each once
        void Send(std::vector<const void*> events, Entity sender, const std::function<void()>& call);
        void Make(Entity parent);
        void AddTo(Entity entity);
        void RemoveFrom(Entity entity);
        void Doom(Entity entity);
        void Toggle(Entity entity);

        template <typename T>
        T* Put(Entity entity);

        void CheckRound();
        void CheckStopped();
        void Report(std::string_view when);
    private:
        std::mt19937 m_random;
        AssetManager& m_assets;
        SceneID m_prefab;
        Game* m_game = nullptr;
        bool m_hasTopTool = false;
        int m_actsLeft = 0; // in this round, so it ends
        std::vector<Entity> m_doomed;

        struct Sending
        {
            int Number;
            std::vector<const void*> Events; // in the order they are sent
            Entity Sender;
        };

        std::vector<std::shared_ptr<Ticket>> m_tickets;
        std::vector<Sending> m_sending; // one inside the other
        int m_lastSend = 0;
        FakePhysics* m_physics = nullptr;
        bool m_wasRefused = false; // the last Emplace, as the entity's own one was just told that it goes
        uint64_t m_logId = 0;
        bool m_isListening = false;
    };

    Life::Life(std::string_view kind) : Kind(kind)
    {
        if (Chaos::Now)
            Chaos::Now->Alive.insert(this);
    }

    Life::~Life()
    {
        if (!Chaos::Now)
            return;

        if (IsCreated && !IsEnded)
            Chaos::Now->Fail(*this, "is freed without OnDestroyed");
        Chaos::Now->Alive.erase(this);
        Chaos::Now->EndTickets(*this);
        for (Place* place : Chaos::Now->Places)
        {
            if (static_cast<const Life*>(place->Lent) == this)
                place->Lent = nullptr;
        }
    }

    void Life::CheckGivens(std::string_view callback, const std::function<bool(const Life&)>& isFine) const
    {
        for (const Given& given : Givens())
        {
            if (!given.Now)
                Chaos::Now->Fail(*this, std::string(callback) + " without its " + std::string(given.What));
            else if (!Chaos::Now->IsAlive(given.Now))
                Chaos::Now->Fail(*this, std::string(callback) + " with a freed " + std::string(given.What));
            else if (!isFine(*given.Now))
                Chaos::Now->Fail(*this, std::string(callback) + " with a wrong state of its " + std::string(given.What));
        }
    }

    bool IsPlain(const Life& life) { return life.Kind == "Tool" || life.Kind == "Bell"; }
    bool IsOff(const Life& life) { return life.Where().Has<InactiveInHierarchyComponent>(); }

    void Life::Created()
    {
        Chaos::Now->Note(*this, "OnCreated");
        if (IsCreated)
            Chaos::Now->Fail(*this, "OnCreated twice");
        if (IsDoomed || Where().Has<LeavingComponent>())
            Chaos::Now->Fail(*this, "OnCreated after Destroy");

        // What is off is given, and only runs once it is on
        CheckGivens("OnCreated", [](const Life& given) { return IsPlain(given) || (!given.IsEnded && (given.IsCreated || IsOff(given))); });
        IsCreated = true;
        Chaos::Now->MaybeAct();
    }

    void Life::Connected()
    {
        Chaos::Now->Note(*this, "OnConnected");
        if (!IsCreated || Runs || IsEnded)
            Chaos::Now->Fail(*this, "OnConnected out of turn");
        if (IsDoomed || Where().Has<LeavingComponent>())
            Chaos::Now->Fail(*this, "OnConnected after Destroy");
        if (IsOff(*this))
            Chaos::Now->Fail(*this, "OnConnected while it is off");

        CheckGivens("OnConnected", [](const Life& given) { return IsPlain(given) || (!given.IsEnded && (given.Runs || IsOff(given))); });
        Runs = true;
        Chaos::Now->MaybeAct();
    }

    void Life::Disconnected()
    {
        Chaos::Now->Note(*this, "OnDisconnected");
        if (!Runs || IsEnded)
            Chaos::Now->Fail(*this, "OnDisconnected out of turn");

        CheckGivens("OnDisconnected", [](const Life& given) { return !given.IsEnded; });
        Chaos::Now->MaybeAct();
        Runs = false; // its subscriptions only end after this
        Chaos::Now->EndTickets(*this);
    }

    void Life::Destroyed()
    {
        Chaos::Now->Note(*this, "OnDestroyed");
        if (!IsCreated || Runs || IsEnded)
            Chaos::Now->Fail(*this, "OnDestroyed out of turn");

        // It can have lost some of them before
        for (const Given& given : Givens())
        {
            if (given.Now && (!Chaos::Now->IsAlive(given.Now) || given.Now->IsEnded))
                Chaos::Now->Fail(*this, "OnDestroyed after that of its " + std::string(given.What));
        }

        IsEnded = true;
        Chaos::Now->MaybeAct();
    }

    void Life::Called(std::string_view callback)
    {
        Chaos::Now->Note(*this, callback);
        if (!Runs || IsEnded || IsDoomed || Where().Has<LeavingComponent>())
            Chaos::Now->Fail(*this, std::string(callback) + " while it doesn't run");

        CheckGivens(callback, [](const Life& given) { return !given.IsEnded; });
        Chaos::Now->MaybeAct(); // which can free this, between frames
    }

    void Life::Updated()
    {
        if (UpdatedIn == Chaos::Now->Frame)
            Chaos::Now->Fail(*this, "Update twice in a frame");

        CheckGivens("Update", [](const Life& given)
        {
            return IsPlain(given) || !given.Runs || given.IsDoomed || given.UpdatedIn == Chaos::Now->Frame;
        });
        UpdatedIn = Chaos::Now->Frame;
        Called("Update");
    }

    void Life::Heard(const void* event, std::string_view what)
    {
        Chaos::Now->Heard(*this, event, what);
        Called(what); // last, as it can free this
    }

    template <typename Base>
    void Tracked<Base>::Took(const void* event, Subscription subscription)
    {
        Chaos::Now->Took(*this, event, std::move(subscription));
    }

    void Hearer::Subscribe()
    {
        Listen(Hears->Rang, &Hears->Rang);
        Listen(*Messages, Says);
        Took(&Touches->OnCollisionEnter(GetEntity()), Touches->OnCollisionEnter(this, &Hearer::Hit));
        Took(&Touches->OnTriggerEnter(GetEntity()), Touches->OnTriggerEnter(this, &Hearer::GoIn));
        Took(&Touches->OnTriggerExit(GetEntity()), Touches->OnTriggerExit(this, &Hearer::GoOut));

        if (Chaos::Now->OneIn(2))
        {
            if (const Entity other = GetEntity().GetEntities()->FindEntity(Chaos::Now->PickWalker()))
                ListenTo(other.Get<Walker>());
        }
    }

    std::vector<Given> Walker::Givens() const
    {
        return { { "Tool", Uses, Chaos::Now->Nearest(Where(), &Place::OwnTool, Chaos::Now->TopToolIfAny()) } };
    }

    std::vector<Given> Keeper::Givens() const
    {
        return { { "Tool", Keeps, Chaos::Now->Nearest(Where(), &Place::OwnTool, Chaos::Now->TopToolIfAny()) } };
    }

    std::vector<Given> Boss::Givens() const
    {
        return { { "Walker", Sends, Chaos::Now->Nearest<Walker>(Where(), &Place::Lent, nullptr) },
                 { "Keeper", Asks, Chaos::Now->Nearest<Keeper>(Where(), &Place::OwnKeeper, nullptr) } };
    }

    std::vector<Given> Rider::Givens() const
    {
        return { { "own Walker", On, Where().TryGet<Walker>() }, { "Keeper", Of, Chaos::Now->Nearest<Keeper>(Where(), &Place::OwnKeeper, nullptr) } };
    }

    std::vector<Given> Hearer::Givens() const
    {
        return { { "Bell", Hears, Chaos::Now->Nearest(Where(), &Place::OwnBell, static_cast<const Bell*>(&Chaos::Now->TopBell)) } };
    }

    Walker::~Walker()
    {
        if (Chaos::Now)
            Chaos::Now->EndTickets(&Stepped);
    }

    Bell::~Bell()
    {
        if (Chaos::Now)
            Chaos::Now->EndTickets(&Rang);
    }

    Place::Place()
    {
        if (Chaos::Now)
            Chaos::Now->Places.insert(this);
    }

    Place::~Place()
    {
        if (Chaos::Now)
            Chaos::Now->Places.erase(this);
    }

    void Place::Configure(ScopeContents& contents)
    {
        OwnTool = HasTool ? &contents.Add<Tool>() : nullptr;
        OwnBell = HasBell ? &contents.Add<Bell>() : nullptr;
        OwnKeeper = nullptr;
        OwnBoss = nullptr;
        Lent = nullptr;

        // The Boss before the Keeper that it needs, for the order to follow from the needs
        if (const Entity lender = GetEntity().GetEntities()->FindEntity(Lends); lender && !lender.Has<LeavingComponent>()
            && !GetEntity().GetEntities()->IsRemoving(lender.GetRaw(), TypeOf<Walker>()))
        {
            Lent = &lender.Get<Walker>();
            contents.Add(Lends);
            OwnBoss = &contents.Add<Boss>();
        }
        OwnMessage = HasMessage;
        if (OwnMessage)
            contents.AddMessage<Ping>();
        if (HasKeeper)
        {
            contents.Add<All<Walker>>();
            OwnKeeper = &contents.Add<Keeper>();
        }

        for (Life* made : { static_cast<Life*>(OwnTool), static_cast<Life*>(OwnBell), static_cast<Life*>(OwnBoss), static_cast<Life*>(OwnKeeper) })
        {
            if (made)
                made->At = GetEntity();
        }

        IsConfigured = true;
    }

    std::vector<Life*> Place::Called() const
    {
        std::vector<Life*> called;
        if (IsConfigured && OwnBoss)
            called.push_back(OwnBoss);
        if (IsConfigured && OwnKeeper)
            called.push_back(OwnKeeper);
        return called;
    }

    Chaos::Chaos(uint32_t seed, AssetManager& assets, SceneID prefab) : m_random(seed), m_assets(assets), m_prefab(prefab)
    {
        Now = this;
        Alive.insert(&TopBell);
        Alive.insert(&TopTool);
        TopBell.At = World.GetRoot();
        TopTool.At = World.GetRoot();
        m_hasTopTool = OneIn(2);

        // What the game may complain of here. Subscribing replays what was logged before, which isn't of this.
        m_logId = Logger::Subscribe([this](LogLevel level, const std::string& message)
        {
            const auto says = [&](std::string_view text) { return message.contains(text); };
            if (says("again while it is being removed"))
            {
                m_wasRefused = true;
                return;
            }
            if (m_isListening && level == LogLevel::Error && !says("isn't started") && !says("stops, as the") && !says("Nothing is spawned under"))
                Failures.push_back("logged: " + message);
        });
        m_isListening = true;
    }

    Chaos::~Chaos()
    {
        Logger::Unsubscribe(m_logId);
        Now = nullptr;
    }

    void Chaos::Fail(std::string_view what)
    {
        if (Failures.size() < 10)
            Failures.push_back("frame " + std::to_string(Frame) + ": " + std::string(what));
    }

    void Chaos::Note(const Life& who, std::string_view callback)
    {
        const auto add = [&](std::string_view text)
        {
            for (const char letter : text)
                Trace = (Trace ^ static_cast<unsigned char>(letter)) * 1099511628211u;
        };

        add(who.Kind);
        add(callback);
        add(std::to_string(entt::to_integral(who.Where().GetRaw())));
    }

    void Chaos::Took(Life& listener, const void* event, Subscription subscription)
    {
        if (!subscription.IsActive())
            Fail(listener, "couldn't subscribe");

        m_tickets.push_back(std::make_shared<Ticket>(Ticket{ &listener, event, std::move(subscription), m_lastSend }));
    }

    void Chaos::Heard(Life& listener, const void* event, std::string_view what)
    {
        if (m_sending.empty() || !std::ranges::contains(m_sending.back().Events, event))
            return Fail(listener, "hears " + std::string(what) + " that nobody sends");

        const auto ticket = std::ranges::find_if(m_tickets, [&](const auto& other)
        {
            return other->IsLive && other->Listener == &listener && other->Event == event;
        });
        if (ticket == m_tickets.end())
            return Fail(listener, "hears " + std::string(what) + " after its subscription ended");

        const Sending& sending = m_sending.back();
        if (std::ranges::contains((*ticket)->Heard, sending.Number))
            Fail(listener, "hears " + std::string(what) + " twice");
        if ((*ticket)->Since >= sending.Number && event == sending.Events.front())
            Fail(listener, "hears " + std::string(what) + " that was sent before it subscribed");
        (*ticket)->Heard.push_back(sending.Number);
    }

    void Chaos::EndTickets(const Life& listener)
    {
        for (const auto& ticket : m_tickets)
            ticket->IsLive = ticket->IsLive && ticket->Listener != &listener;
    }

    void Chaos::EndTickets(const void* event)
    {
        for (const auto& ticket : m_tickets)
            ticket->IsLive = ticket->IsLive && ticket->Event != event;
    }

    void Chaos::Send(std::vector<const void*> events, Entity sender, const std::function<void()>& call)
    {
        std::vector<std::shared_ptr<Ticket>> listening;
        std::ranges::copy_if(m_tickets, std::back_inserter(listening),
                             [&](const auto& ticket) { return ticket->IsLive && std::ranges::contains(events, ticket->Event); });

        const int number = ++m_lastSend;
        m_sending.push_back({ number, std::move(events), sender });
        call();
        m_sending.pop_back();

        for (const auto& ticket : listening)
        {
            if (ticket->IsLive && !std::ranges::contains(ticket->Heard, number))
                Fail(*ticket->Listener, "missed what was sent");
        }
    }

    void Chaos::SendSomething()
    {
        const size_t what = Pick(6);
        const Entity entity = PickEntity(true);
        if (what == 0)
        {
            Event<Ping>& rang = TopBell.Rang;
            Send({ &rang }, {}, [&] { rang.Send({ &rang }); });
        }
        else if (what == 1)
            Send({ &m_physics->OnCollisionEnter(entity) }, entity, [&] { m_physics->Collide(entity, 1.0f); });
        else if (what == 2)
        {
            const Entity visitor = PickEntity(true);
            if (visitor == entity)
                return;

            if (OneIn(2))
                Send({ &m_physics->OnTriggerEnter(entity), &m_physics->OnTriggerEnter(visitor) }, entity, [&] { m_physics->GoIn(entity, visitor); });
            else
                Send({ &m_physics->OnTriggerExit(entity), &m_physics->OnTriggerExit(visitor) }, entity, [&] { m_physics->GoOut(entity, visitor); });
        }
        else if (auto* walker = entity.TryGet<Walker>(); walker && what <= 4)
            Send({ &walker->Stepped }, entity, [&] { walker->Stepped.Send({ &walker->Stepped }); });
        else if (auto* hearer = entity.TryGet<Hearer>(); hearer && hearer->Runs)
        {
            Publisher<Ping>* says = hearer->Says;
            Event<Ping>& rang = hearer->Hears->Rang;
            if (OneIn(2))
                Send({ says }, entity, [&] { says->Publish({ says }); });
            else
                Send({ &rang }, entity, [&] { rang.Send({ &rang }); });
        }
    }

    void Chaos::ChangeSubscription()
    {
        std::vector<std::shared_ptr<Ticket>> live;
        std::ranges::copy_if(m_tickets, std::back_inserter(live), [](const auto& ticket) { return ticket->IsLive; });
        if (live.empty())
            return;

        const std::shared_ptr<Ticket> ticket = live[Pick(live.size())];
        if (OneIn(2))
        {
            ticket->Held.Cancel();
            ticket->IsLive = false;
            return;
        }

        // Another one, for one that runs
        auto* hearer = dynamic_cast<Hearer*>(ticket->Listener);
        const Entity other = World.FindEntity(PickWalker());
        if (!hearer || !hearer->Runs || !other)
            return;

        Walker& walker = other.Get<Walker>();
        if (std::ranges::none_of(live, [&](const auto& has) { return has->Listener == hearer && has->Event == &walker.Stepped; }))
            hearer->ListenTo(walker);
    }

    std::vector<Entity> Chaos::Entities()
    {
        std::vector<Entity> all;
        for (const auto [handle, id] : World.Entities().View<IdComponent>().each())
            all.push_back(World.Entities().GetEntity(handle));
        return all;
    }

    std::vector<Life*> Chaos::LivesOn(Entity entity)
    {
        std::vector<Life*> lives;
        if (auto* walker = entity.TryGet<Walker>())
            lives.push_back(walker);
        if (auto* rider = entity.TryGet<Rider>())
            lives.push_back(rider);
        if (auto* hearer = entity.TryGet<Hearer>())
            lives.push_back(hearer);
        if (const auto* place = entity.TryGet<Place>())
            std::ranges::copy(place->Called(), std::back_inserter(lives));
        return lives;
    }

    Entity Chaos::PickEntity(bool withRoot)
    {
        std::vector<Entity> all;

        // From a handler, often the sender or one who listens, which can be the one that is told now
        if (!m_sending.empty() && OneIn(2))
        {
            const Sending& sending = m_sending.back();
            all.push_back(sending.Sender);
            for (const auto& ticket : m_tickets)
            {
                if (ticket->IsLive && std::ranges::contains(sending.Events, ticket->Event))
                    all.push_back(ticket->Listener->Where());
            }
            std::erase_if(all, [](Entity entity) { return !entity; });
        }
        if (all.empty())
            all = Entities();

        std::erase_if(all, [&](Entity entity) { return !withRoot && entity == World.GetRoot(); });
        return all.empty() ? Entity{} : all[Pick(all.size())];
    }

    ComponentID<Walker> Chaos::PickWalker()
    {
        std::vector<Entity> all = Entities();
        std::erase_if(all, [](Entity entity) { return !entity.Has<Walker>(); });
        return all.empty() ? ComponentID<Walker>{} : ComponentID<Walker>(all[Pick(all.size())].Get<IdComponent>().Id);
    }

    void Chaos::MaybeAct()
    {
        if (m_actsLeft > 0 && OneIn(3))
        {
            --m_actsLeft;
            Act();
        }
    }

    void Chaos::Act()
    {
        const size_t what = Pick(22);
        if (what >= 17)
            return SendSomething();
        if (what == 16)
            return ChangeSubscription();

        const Entity entity = PickEntity(what >= 11);
        if (!entity)
            return;

        if (what <= 2)
            Doom(entity);
        else if (what <= 5)
            World.SetParent(entity, PickEntity(true));
        else if (what <= 7)
            Toggle(entity);
        else if (what <= 10)
            RemoveFrom(entity);
        else if (Alive.size() > 70)
            return;
        else if (what <= 13)
            AddTo(entity);
        else if (what == 14)
            Make(entity);
        else
            m_game->Spawn(m_prefab, {}, entity);
    }

    void Chaos::Make(Entity parent)
    {
        const Entity made = World.CreateEntity("Made", parent);
        for (size_t count = 1 + Pick(3); count > 0; --count)
            AddTo(made);
    }

    // Adds it, or has it stay if it was about to go
    template <typename T>
    T* Chaos::Put(Entity entity)
    {
        T* there = entity.TryGet<T>();
        if (there && !there->IsRemoving)
            return nullptr;

        m_wasRefused = false;
        T& put = entity.Emplace<T>();
        if (m_wasRefused)
            return nullptr;

        put.IsRemoving = false;
        return &put;
    }

    void Chaos::AddTo(Entity entity)
    {
        switch (Pick(4))
        {
            case 0: Put<Walker>(entity); break;
            case 1:
                if (Put<Rider>(entity))
                    entity.Get<Walker>().IsRemoving = false; // as it is required
                break;
            case 2: Put<Hearer>(entity); break;
            default:
                if (Place* place = Put<Place>(entity))
                {
                    place->HasTool = OneIn(2);
                    place->HasKeeper = OneIn(2);
                    place->HasBell = OneIn(2);
                    place->HasMessage = OneIn(2);
                    if (OneIn(2))
                        place->Lends = PickWalker();
                }
        }
    }

    void Chaos::RemoveFrom(Entity entity)
    {
        std::vector<const TypeInfo*> all;
        const size_t which = Pick(8);
        if (which == 0 || which == 5)
            all.push_back(&TypeOf<Rider>());
        if (which == 1 || which == 5)
            all.push_back(&TypeOf<Walker>());
        if (which == 2)
            all.push_back(&TypeOf<Hearer>());
        if (which == 3 || which >= 6)
            all.push_back(&TypeOf<Place>());
        if (which == 4 || which == 5)
            all.push_back(&TypeOf<WeightComponent>());

        const bool hasRider = entity.Has<Rider>() && !entity.Get<Rider>().IsRemoving;
        if (hasRider && (which == 1 || which == 4))
            return; // refused, as is tested elsewhere

        if (auto* rider = entity.TryGet<Rider>(); rider && (which == 0 || which == 5))
            rider->IsRemoving = true;
        if (auto* walker = entity.TryGet<Walker>(); walker && (which == 1 || which == 5))
            walker->IsRemoving = true;
        if (auto* hearer = entity.TryGet<Hearer>(); hearer && which == 2)
            hearer->IsRemoving = true;
        if (auto* place = entity.TryGet<Place>(); place && (which == 3 || which >= 6))
            place->IsRemoving = true;

        World.Entities().Remove(entity.GetRaw(), all);
    }

    void Chaos::Doom(Entity entity)
    {
        const std::function<void(Entity)> doom = [&](Entity at)
        {
            // Not only what is on it, as one that is just being removed has left it already
            for (Life* life : Alive)
            {
                if (life->Where() == at)
                {
                    life->IsDoomed = true;
                    EndTickets(*life);
                }
            }
            for (const entt::entity child : at.Get<RelationshipComponent>().Children)
                doom(World.GetEntity(child));
        };

        doom(entity);
        m_doomed.push_back(entity);
        entity.Destroy();
    }

    void Chaos::Toggle(Entity entity)
    {
        if (!entity.Has<InactiveComponent>() || entity.Has<Removing<InactiveComponent>>())
            entity.Emplace<InactiveComponent>();
        else
            entity.Remove<InactiveComponent>();
    }

    void Chaos::CheckRound()
    {
        const std::function<bool(const Life&)> isReady = [&](const Life& life)
        {
            return std::ranges::all_of(life.Givens(), [&](const Given& given) { return given.Now && isReady(*given.Now); });
        };

        for (const auto& ticket : m_tickets)
        {
            if (ticket->Held.IsActive() != ticket->IsLive)
                Fail(ticket->IsLive ? "a subscription ended too soon" : "a subscription goes on after its end");
            if (ticket->IsLive && !ticket->Listener->Runs)
                Fail(*ticket->Listener, "listens while it doesn't run");
        }
        std::erase_if(m_tickets, [](const auto& ticket) { return !ticket->IsLive; });

        std::map<const Place*, const void*> messages; // by the nearest place that has one, or null
        for (const Entity entity : Entities())
        {
            const std::vector<Life*> lives = LivesOn(entity);
            if (entity.Has<LeavingComponent>())
                Fail("an entity is still leaving after the round");

            for (const Life* life : lives)
            {
                bool isWhole = true;
                for (const Given& given : life->Givens())
                {
                    if (given.Now && !IsAlive(given.Now))
                    {
                        Fail(*life, "still has a freed " + std::string(given.What));
                        isWhole = false;
                    }
                    else if (life->Runs && given.Now != given.Expected)
                        Fail(*life, "has another " + std::string(given.What) + " than its nearest scope has");
                }

                if (isWhole && life->Runs != (isReady(*life) && !IsOff(*life)))
                    Fail(*life, life->Runs ? "runs, and shouldn't" : "doesn't run, though it has all and is on");
                if (life->IsEnded)
                    Fail(*life, "is still there after OnDestroyed");
            }

            if (const auto* rider = entity.TryGet<Rider>(); rider && rider->Runs
                && (!entity.Has<WeightComponent>() || rider->Weight != ComponentID<WeightComponent>(entity.Get<IdComponent>().Id)))
                Fail(*rider, "doesn't have the Weight of its entity");

            if (const auto* hearer = entity.TryGet<Hearer>(); hearer && hearer->Runs)
            {
                const Place* nearest = nullptr;
                for (Entity at = entity; at && !nearest; at = World.GetEntity(at.Get<RelationshipComponent>().Parent))
                {
                    if (const auto* above = at.TryGet<Place>(); above && above->IsConfigured && above->OwnMessage)
                        nearest = above;
                }

                const void* expected = nearest ? messages.try_emplace(nearest, hearer->Says).first->second : m_game->Find<Publisher<Ping>>();
                if (hearer->Says != expected || hearer->Touches != m_physics)
                    Fail(*hearer, "has another message or Physics than its nearest scope has");
            }

            const auto* place = entity.TryGet<Place>();
            if (const Keeper* keeper = place && place->IsConfigured ? place->OwnKeeper : nullptr; keeper && keeper->Runs)
            {
                std::unordered_set<const Walker*> walkers;
                for (const Walker& walker : *keeper->Walkers)
                    walkers.insert(&walker);

                for (const Entity other : Entities())
                {
                    if (const auto* walker = other.TryGet<Walker>();
                        walker && walkers.contains(walker) != (walker->Runs && World.Entities().IsWithin(other, entity)))
                        Fail(*keeper, "goes through the wrong Walkers");
                }
            }
        }

        for (const Entity entity : std::exchange(m_doomed, {}))
        {
            if (entity)
                Fail("an entity is still there after Destroy");
        }
    }

    void Chaos::CheckStopped()
    {
        if (std::ranges::any_of(m_tickets, [](const auto& ticket) { return ticket->IsLive || ticket->Held.IsActive(); }))
            Fail("a subscription goes on after the stop");
        m_tickets.clear();

        for (const Entity entity : Entities())
        {
            if (entity.Has<LeavingComponent>())
                Fail("an entity is still leaving after the stop");

            // A scope's own objects are gone with the game
            if (auto* place = entity.TryGet<Place>())
                place->IsConfigured = false;

            for (Life* life : LivesOn(entity))
            {
                if (life->Runs || life->IsCreated != life->IsEnded)
                    Fail(*life, "wasn't stopped");
                for (const Given& given : life->Givens())
                {
                    if (given.Now && !IsAlive(given.Now))
                        Fail(*life, "still has a freed " + std::string(given.What) + " after the stop");
                }

                life->IsCreated = life->IsEnded = life->IsRemoving = false;
                life->UpdatedIn = 0;
            }
        }

        for (const Entity entity : std::exchange(m_doomed, {}))
        {
            if (entity)
                Fail("an entity is still there after Destroy and the stop");
        }
    }

    void Chaos::Report(std::string_view when)
    {
        std::string all;
        for (const std::string& failure : Failures)
            all += "\n  " + failure;
        INFO("Frame " << Frame << ", " << when << all);
        REQUIRE(Failures.empty());
    }

    void Chaos::Run(int frames)
    {
        {
            Game game(World);
            m_game = &game;
            game.TopScope().Add(m_assets);
            game.TopScope().Add(TopBell);
            game.TopScope().AddMessage<Ping>();
            m_physics = &game.TopScope().AddAs<Physics, FakePhysics>();
            game.Drive(*m_physics);
            if (m_hasTopTool)
                game.TopScope().Add(TopTool);

            for (int i = 0; i < 6; ++i)
                Make(PickEntity(true));

            m_actsLeft = 5;
            game.Start();
            Report("the start");

            for (int i = 0; i < frames; ++i)
            {
                ++Frame;
                m_actsLeft = 40;
                game.RunFrame(1.0 / 60.0);
                m_actsLeft = 0;
                CheckRound();
                Report("in it");

                m_actsLeft = 5; // what these cause
                for (size_t count = Pick(4); count > 0; --count)
                    Act();
                Report("after it");
            }

            m_actsLeft = 20; // with what is pending from between the frames
        }

        m_game = nullptr;
        m_actsLeft = 0;
        CheckStopped();
        Report("the stop");
    }
}

TEST_CASE("Whatever comes, goes and moves at once, objects live as they should", "[runtime]")
{
    constexpr uint32_t kSeeds = 60;
    constexpr int kFrames = 40;

    TempFolder folder;
    folder.Write("prefab.scene", crimson::tests::SceneOf(R"({ "id": "00000000-0000-4000-8000-00000000f00d",
        "place": { "tool": true, "keeper": true, "message": true, "lends": "00000000-0000-4000-8000-00000000beef" }, "hearer": {},
        "children": [ { "id": "00000000-0000-4000-8000-00000000beef", "name": "Horse", "walker": {}, "weight": {}, "rider": {} } ] })"));

    ProjectRuntime project{ GetEngineResources(), [](TypeRegistry& types)
    {
        RegisterEngineTypes(types);
        types.Register<WeightComponent>();
        types.Register<Walker>();
        types.Register<Rider>();
        types.Register<Hearer>();
        types.Register<Place>();
    }, folder.Path() };
    const SceneID prefab = project.Assets().Load<SceneAsset>("prefab.scene");
    REQUIRE(prefab);

    const auto run = [&](uint32_t seed)
    {
        INFO("Seed " << seed);
        const auto chaos = std::make_unique<Chaos>(seed, project.Assets(), prefab);
        chaos->Run(kFrames);
        chaos->Run(kFrames); // the same scene again, as it was left
        return chaos->Trace;
    };

    // The same callbacks in the same order each time, wherever things are in memory, or a seed says nothing
    CHECK(run(1) == run(1));

    for (uint32_t seed = 1; seed <= kSeeds; ++seed)
        run(seed);
}
