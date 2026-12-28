# Game code

For someone who wants to program a game with Crimson: what can be done today, and what the code looks like.

## Where it can run

**Not in the editor yet.** The editor can't load code of a project, so its **Add Component** has only the engine's components, and **Play** runs only physics. How gameplay code will be written is being decided in [#36](https://github.com/veresdomonkos/Crimson/issues/36), and building a project into a game of its own is [#38](https://github.com/veresdomonkos/Crimson/issues/38).

**In a C++ program of your own, yes.** The engine is a set of CMake libraries, and the code below is what they are made for. But there is no ready-made program to start from: you open the window, load the project and draw the scene yourself. The best examples are the tests:

- [`tests/runtime/test_streaming.cpp`](../../tests/runtime/test_streaming.cpp) is a small game with levels that are loaded and unloaded.
- [`tests/support/physics_game.hpp`](../../tests/support/physics_game.hpp) is a scene with physics and code in each stage.

Configure with `-DCRIMSON_BUILD_EDITOR=OFF` for the engine alone. The rest of this page is C++ that may still change with #36.

## Components

Data on an entity is a struct, described once. Then scene files can have it, under the id `bullet`:

```cpp
struct BulletComponent
{
    glm::vec3 Speed{ 0.0f, 0.0f, -20.0f };
};

void Describe(ComponentBuilder<BulletComponent>& bullet)
{
    bullet.Named("bullet", "Bullet").Export("speed", &BulletComponent::Speed);
}
```

A project's types are registered when it is opened:

```cpp
ProjectRuntime project{ GetEngineResources(), assetsFolder, cacheFolder, [](TypeRegistry& types) { types.Register<BulletComponent>(); } };
```

A component names another entity with a `ComponentID<T>`, which is found again with `scene.FindEntity(id)`. Don't keep a pointer to a component, as they move in memory.

## Systems

A system is a function, and its parameters say what it needs:

```cpp
void MoveBullets(ScenePart& scene, const Time& time)
{
    for (const auto [bullet, flight, transform] : scene.Each<BulletComponent, TransformComponent>())
    {
        if (transform.Position.z < -100.0f)
            scene.DestroyEntity(bullet);
        else
            bullet.Patch<TransformComponent>([&](TransformComponent& value) { value.Position += flight.Speed * time.Delta; });
    }
}

inline const System kMoveBullets{ "MoveBullets", Stage::Fixed, MoveBullets };
```

| Parameter | Gives |
|:----------|:------|
| `ScenePart&` | the entities: find, create, move and destroy them |
| `const Changes<T>&` | the entities that got, lost or changed a `T` since the system last ran |
| `const Events<T>&` | what [happened](../architecture/running-a-game.md#events) since the system last ran, like what touched what |
| `Physics&`, `const InputService&`, `const Time&`, or a type of your own | a service, which is one object that systems share |

Read a component by the reference you get, and write it with `Patch`. After a loop destroyed anything, get components again with `Get`.

## A frame

| Stage | Use it for |
|:------|:-----------|
| `PreUpdate` | what the rest needs to be there, like loading a level |
| `Fixed` | how the game works: movement, forces, rules. It runs 60 times a second, whatever the frame rate. |
| `Update` | what is seen: cameras, effects, a health bar |
| `PostUpdate` | what follows from all of that |

`PreFixed` and `PostFixed` around `Fixed` are mostly the engine's. `time.Delta` is the time that the run covers in each of them.

## Running it

```cpp
Game game(scene);
game.Engine().LendService(assets);
AddInput(game.Engine(), input, window, actions); // before your own systems
AddPhysics(game.Engine(), physicsSettings, assets);
game.Engine().AddService<Score>(); // one of your own, with a Describe
game.Engine().AddSystem(kMoveBullets);

while (running)
    game.RunFrame(secondsSinceLastFrame);
```

A level can have services and systems of its own, which go away with it: `game.AddScope(level)` gives it a scope. [Running a game](../architecture/running-a-game.md) has all of it, and why it works this way.
