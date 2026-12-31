# Game code

For someone who wants to program a game with Crimson: what can be done today, and what the code looks like.

## Where it can run

**In the editor, as a part of the engine.** Behaviours and scopes in C++ that are built into the engine are in **Add Component** and run in **Play**. Put them in `engine/physics`, which can use the physics and all that is below it, and list each one in `RegisterPhysicsTypes`. The editor can't load C++ of a project. Scripts in AngelScript, with the same names and the same rules, are to come ([#36](https://github.com/veresdomonkos/Crimson/issues/36)).

**In a C++ program of your own.** The engine is a set of CMake libraries. But there is no ready-made program to start from: you open the window, load the project and draw the scene yourself. Building a project into a game of its own is [#38](https://github.com/veresdomonkos/Crimson/issues/38). Configure with `-DCRIMSON_BUILD_EDITOR=OFF` for the engine alone.

[`tests/physics/test_arena.cpp`](../../tests/physics/test_arena.cpp) is a small game with all of what is below, and tests of it.

## Behaviours

A behaviour is the code of one entity. It is added in the Inspector like a component:

```cpp
class Crate : public Behaviour
{
public:
    float Strength = 5.0f;

    void OnConnected() override { m_physics->OnCollisionEnter(this, &Crate::Hit); }
private:
    Physics* m_physics = nullptr;

    void Hit(const Collision& hit)
    {
        if (hit.Speed > Strength)
            Destroy();
    }

    friend void Describe(BehaviourBuilder<Crate>& crate)
    {
        crate.Named("crate", "Crate")
            .Export("strength", &Crate::Strength)
            .Inject(&Crate::m_physics);
    }
};
```

`Describe` says what the engine does with a field. You never set the last two yourself:

| | The field is | It holds |
|:--|:-------------|:---------|
| `Export` | saved with the scene and shown in the Inspector | a value, an asset, or a `ComponentID` of another entity |
| `Inject` | filled from the nearest [scope](#scopes) that has one | a pointer |
| `Require` | filled from the same entity, which has to have it | a pointer to another behaviour, or the `ComponentID` of a component, for `Get` and `Patch` |

If something isn't there, an error names it and the behaviour isn't started. What is required can't be removed before what requires it.

### When it is called

| Callback | When |
|:---------|:-----|
| `OnCreated` | once, with the fields filled |
| `OnConnected` | after that, and each time it is switched on. **Subscribe here.** Also after a move to where it gets something else. |
| `BeforePhysics`, `AfterPhysics` | around each step of physics, 60 times a second whatever the frame rate. How the game works: movement, forces, rules. |
| `Update`, `LateUpdate` | once a frame. What is seen: cameras, effects, a health bar. |
| `OnDisconnected` | when it is switched off, and before it is destroyed. Its subscriptions end after it. |
| `OnDestroyed` | once, at the end. **Clean up here** and not in a destructor. |

`Destroy()` destroys the entity. From then on nothing calls it or tells it anything, and it is gone at the end of the round, once everyone had the callback that is running. The same goes for components you remove, and entities you move or switch off: nothing vanishes while you use it.

What is thrown in a callback is an error in the Console with the object's name, and the game goes on.

## Scopes

A scope is a class on an entity that says what there is at and under it, like in one level:

```cpp
class ArenaScope : public Scope
{
public:
    SceneID EnemyScene;

    void Configure(ScopeContents& contents) override
    {
        contents.Add<PlayerHealth>();
        contents.Add<WaveSpawner>(EnemyScene);
        contents.Add<All<Enemy>>();
        contents.AddMessage<EnemyDied>();
    }
};

void Describe(ScopeBuilder<ArenaScope>& arena) { arena.Named("arenaScope", "Arena").Export("enemy", &ArenaScope::EnemyScene); }
```

- **Who injects a `PlayerHealth*`** under that entity gets this one. Two arenas next to each other have one each, and don't see each other's.
- **What the scope doesn't have** is looked for in the scope above. The highest has the `Time`, the `Physics`, the `Input` and the `AssetManager`.
- **The order of `Add` doesn't matter.** What is injected starts first.
- **A behaviour of a certain entity** is added by a field you pick in the Inspector: a `ComponentID<HealthBar>`, and `contents.Add(m_healthBar)`.

What a scope makes is one of these:

- **A plain class**, like a model. Nothing calls it.
- **An `EntryPoint`**, for a rule over many things, or for what connects a model with what shows it. It has the same callbacks as a behaviour, but no entity, so nothing to export or require.

```cpp
class WaveSpawner : public EntryPoint
{
public:
    explicit WaveSpawner(SceneID enemy) : m_enemy(enemy) {}

    void Update() override
    {
        if (m_enemies->Empty())
            m_spawner->Spawn(m_enemy, { 0.0f, 0.0f, 10.0f });
    }
private:
    SceneID m_enemy;
    All<Enemy>* m_enemies = nullptr;
    Spawner* m_spawner = nullptr;

    friend void Describe(ClassBuilder<WaveSpawner>& waves)
    {
        waves.Named("Wave Spawner").Inject(&WaveSpawner::m_enemies).Inject(&WaveSpawner::m_spawner);
    }
};
```

Every scope has a `Spawner`. `Spawn` puts a scene at a position in the world, under the scope's entity or another one you name. When it returns, all in it was created and its fields are filled.

## Telling each other

| | For | Holds something |
|:--|:----|:---------------|
| `Event<Hit>` | what happens to an object, where who listens may know the object | no |
| `Reactive<int, PlayerHealth>` | a value that others show or follow. Only the class named second writes it. | the value |
| a message | what happens, where nobody should know who sent it | no |

```cpp
class PlayerHealth
{
public:
    Reactive<int, PlayerHealth> Points{ 100 };
    Event<> Died;

    void Damage(int amount)
    {
        Points = Points - amount;
        if (Points <= 0)
            Died.Send();
    }
};

void HealthBar::OnConnected()
{
    m_health->Points.Subscribe(this, &HealthBar::Show); // calls it at once with the 100, and then on each change
    m_health->Died.Subscribe(this, &HealthBar::TurnRed);
}
```

For a message, the scope says `contents.AddMessage<EnemyDied>()`. Who sends injects a `Publisher<EnemyDied>*` and calls `Publish`, and who listens injects a `Subscriber<EnemyDied>*`. If two arenas should hear each other's, the scope above both adds it.

A subscription ends by itself with `OnDisconnected`. To end it sooner, keep the `Subscription` that `Subscribe` gives and `Cancel` it.

## Thousands of things

A behaviour is for the things you can count. For bullets or grass, the data is a plain component, a struct:

```cpp
struct BulletComponent
{
    glm::vec3 Speed{ 0.0f, 0.0f, -20.0f };
};

void Describe(ComponentBuilder<BulletComponent>& bullet) { bullet.Named("bullet", "Bullet").Export("speed", &BulletComponent::Speed); }
```

One `EntryPoint` goes through all of them with a `Query`, which the scope adds too:

```cpp
void BulletMover::BeforePhysics()
{
    // Query<const BulletComponent, TransformComponent>* m_bullets, injected
    m_bullets->Each([&](Entity entity, const BulletComponent& bullet, TransformComponent& transform)
    {
        if (transform.Position.z < -100.0f)
            entity.Destroy();
        else
            transform.Position += bullet.Speed * m_time->Delta;
    });
}
```

- **Name what you only read `const`.** What isn't counts as written for every entity.
- **`Without<Frozen>`** in the list leaves out those that have a `Frozen`.
- **To write a component elsewhere,** `entity.Patch<TransformComponent>(...)`. Don't keep a pointer to a component, as they move in memory, but a `ComponentID`.

## Running it

In a program of your own:

```cpp
ProjectRuntime project{ GetEngineResources(), [](TypeRegistry& types)
{
    RegisterEngineTypes(types);
    types.Register<Crate>();
}, assetsFolder, cacheFolder };

const std::unique_ptr<Game> game = MakeGame(scene, { .Assets = project.Assets(), .Input = devices, .Window = window,
                                                     .Actions = actions, .Physics = physicsSettings });
game->Start();

while (running)
    game->RunFrame(secondsSinceLastFrame);
```

`MakeGame` gives the game all that the engine has. What else the whole game shares is added before `Start`, such as `game->TopScope().Add<Score>()`.

## Testing it

A test runs the real game, without a window and frame by frame. `Physics`, `Input` and `Spawner` are interfaces, so a test can add its own, and code that only listens to physics needs no simulation:

```cpp
TestGame game;
FakePhysics& physics = game.UseFakePhysics();
const Entity crate = game.World.CreateEntity("Crate");
crate.Emplace<Crate>();

game.Step();
physics.Collide(crate, 8.0f);
game.Step(); // what a handler destroys is gone at the next frame
CHECK_FALSE(crate);
```

Both are in [`tests/support/`](../../tests/support). `game.UseInput()` turns on the real input, with keys that `game.Press` presses.

[Running a game](../architecture/running-a-game.md) has how all of it works, and why.
