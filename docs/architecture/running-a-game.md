# Running a game

For someone who works on what runs a scene, or writes systems for it: scopes, services, systems, changes and the frame. [Game code](../guide/game-code.md) is the short version for using it.

A `Game` runs a `Scene` from Play to Stop. `RunFrame(seconds)` is all that drives it: it has no window, input or clock, so a game's own loop and [play mode](editor.md#play-mode) use it alike.

**A running game has one scene.** Loading another places it under an entity with `CreateSceneInstance`, as the editor does, and unloading it is destroying that entity. So placed and loaded scenes behave the same.

**What it starts from** is made by `OpenGameScene`: an empty entity at the top, where the engine's scope is, and the scenes it is given under it, each under the one before. So a scene can have a scope of its own on its top entity. They are copies of open scenes with the same ids, so what runs is what is open, saved or not. The settings are the last scene's.

```cpp
// With the BulletComponent of the guide's Game code
struct Score { int Gone = 0; };
struct Levels { SceneID Next; Entity Current; };

void Describe(TypeBuilder<Score>& score) { score.Named("Score"); } // what an error calls it
void Describe(TypeBuilder<Levels>& levels) { levels.Named("Levels"); }

void CountBullets(const Changes<BulletComponent>& bullets, Score& score)
{
    score.Gone += static_cast<int>(bullets.Removed().size());
}

void StreamLevels(ScenePart& scene, AssetManager& assets, Levels& levels)
{
    if (!levels.Next)
        return;

    if (levels.Current)
        scene.DestroyEntity(levels.Current);

    assets.Load(levels.Next);
    levels.Current = CreateSceneInstance(levels.Next, scene.Top(), assets, {});
    levels.Next = {};
}

inline const System kStreamLevels{ "StreamLevels", Stage::PreUpdate, StreamLevels };
inline const System kCountBullets{ "CountBullets", Stage::Update, CountBullets };

Game game(scene);
game.Engine().LendService(assets);      // someone else's, which outlives the game

const Entity gameplay = CreateSceneInstance(gameplayScene, scene.GetRoot(), assets, {});
Scope& scope = game.AddScope(gameplay);
scope.AddService<Score>();
scope.AddService<Levels>().Next = cave;
scope.AddSystem(kStreamLevels);
scope.AddSystem(kCountBullets);         // only what is under gameplay

while (running)
    game.RunFrame(secondsSinceLastFrame);
```

`tests/runtime/test_streaming.cpp` runs this one.

## Scopes

A `Scope` has **services**, which are objects found by their type, and **systems**, which are functions that run. The engine's is at the scene's root and lives as long as the `Game`. Any other is for an entity and what is under it, and goes away with that entity. The usual place is the top entity of a placed scene.

- **A scope is above another** when its entity is. A service is looked for in the scope and then in those above it, so the nearest one wins, and scopes next to each other can't see each other's.
- **Both follow a scope that is moved.** Which systems run is worked out when a stage begins, and what services they get at each call. A system that misses a service then is logged once and waits.
- **The end:** when a scope's entity is destroyed, the scopes below go first, then its systems stop, then its services go, the last added first. If a system does this while it runs, the services stay until the stage is over, as it still has references to them. A service can't use the scene in its destructor.
- **A type made at runtime can be a service,** as they are found by `TypeInfo`.
- **Nothing of this is in the scene.** The `Game` has a `ScopeTree`, private to the library, which follows the hierarchy.

## Systems

A `System` is a constant made from a name, a `Stage` and a function. The function's parameters say what it needs, always by reference, and one that isn't allowed doesn't compile:

| Parameter | What it gets |
|:----------|:-------------|
| `ScenePart&` | what is at and under the scope's entity, in the scopes further down too. The engine's is everything. |
| `const Changes<T>&` | what is new of a component in that part since the system last ran, to be read |
| `const Events<T>&` | what was sent of an [event](#events) since the system last ran |
| any other described type | the service of that type. If it is missing, `AddSystem` says so and returns false. |

- **An `Entity` knows the whole scene,** so a system finds, creates, moves and destroys through its part.
- **Which system it is, is the address of the constant,** so it can't be copied. If a scope above has the same one on, that covers the scopes under it, and it runs once for all of them, with the services of the scope above.
- **Moving something to another scope:** what covers what is worked out when a stage begins. A system that runs later in the same stage can go through the moved entity twice, or not at all. `Changes` are right all along.
- **`Each` may create and destroy** any entity of the part, at once. It goes through the entities there were when the loop began. After anything was destroyed, the loop may not use the component references it has, not even another entity's: EnTT moves another component into the gap.
- **A system that keeps a service in step with the scene is turned on where the service is.** If a level turned `StepPhysics` on, unloading the level would stop it before it hears of the bodies that went, and they would stay.
- **`SystemRegistry`** lists systems by name, for scripts to turn one on ([#36](https://github.com/veresdomonkos/Crimson/issues/36)). C++ doesn't need it.

## Changes

`Changes<T>` has `Removed()`, `Added()` and `Changed()`. Each system sees everything once, however rarely it runs, and also what it wrote itself, the next time.

| Since the last run | It is in |
|:-------------------|:---------|
| added, then changed | `Added` |
| added, then removed | nothing |
| changed, then removed | `Removed` |
| removed, then added again | `Removed` and `Added`, so go through `Removed` first |
| changed five times | `Changed`, once |

- **`Removed` has only handles,** as the entity may be gone. They are keys to find what was kept for it. An entity that got the same slot has another handle.
- **Coming into the system's part is added, and leaving it is removed,** also when the entity only moved. The first run has all there are as added.
- **The [derived components](scenes.md#world-transforms) work too:** `Changes<WorldTransformComponent>` has a body whose parent moved. `RelationshipComponent` doesn't, as the scopes are kept with it, and a system could hear of a new parent before they do.
- **The cost:** one `ChangeTracker` for each system and component, which all scopes with the system share. So a write costs the same with one scope as with a thousand, and a component that no system asks about costs nothing.

## Events

What happened, and not what something now is, like two bodies that touched. Physics sends them today. `Events<T>` is what one run of a system was sent since it last ran, in the order it happened.

```cpp
void PlayLandings(const Events<Collision>& collisions);
```

- **The source is a service,** `EventSource<T>`, which whoever sends adds to its scope. `AddPhysics` adds those of its events. A system whose source is missing waits, as for any service. Systems of a game read, and have nothing to send to another's source.
- **Each run has its own queue,** so nothing is lost however rarely it runs, and reading takes nothing from another system. A `Fixed` system so misses nothing over frames without a step, which one shared queue that is dropped after some frames would.
- **A run gets what is about its part.** An event names entities (`EntitiesIn`), and one of them in the part is enough. The engine's scope gets all of them.
- **A destroyed entity has no part,** so each queue remembers those of its part that it was sent events about, and still gets what names them. The sender says when it has sent all there is about them (`ForgetDestroyed`), which physics does after each step. Without that they would pile up.
- **It starts when the run's services are found,** so nothing from before. What is sent while a system runs is in the next run.
- **A queue of a system that waits grows,** as its changes do. One that a scope above covers is sent nothing.
- **An entity of an event can be gone** by the time it is read, so it is tested before it is used. It still compares equal to what named it.

## A frame

`PreUpdate`, then `PreFixed`, `Fixed` and `PostFixed` once for each step that is due, which can be none, then `Update` and `PostUpdate`. In a stage, a scope's systems run in the order they were added, before those of the scopes under it.

- **`Time`** is what this run covers: the step in a fixed stage, the frame in another. `StepFraction` is how far the frame is into the next step, to draw between two of them.
- **`GameTiming`** sets the step (1/60 s) and the longest a frame counts as (0.25 s), so that a slow frame doesn't cause so many steps that the next one is slow too.

## Input actions

A game asks what the player does, and not which key is down. The project's actions are plain data in `ProjectSettings` (`InputActions`), and the Input page of the Project Settings is the only place that defines them. The starting ones have the same ids in every project (`default_actions`), so that a component can have one as its default. A component's field holds only the id, so it survives renaming the action.

`AddInput` gives a game the `InputService` and three systems that tell it where the frame is, before any other system of the engine's scope.

- **The same in every stage:** an action has one reading for the frame's stages and one for the fixed ones. A fixed step gets what came since the step before, so that a frame without a step loses nothing and a motion adds up. What that means for a game is in the [guide](../guide/input.md#asking-in-code).
- **Focus:** Of the `InputFocus`es that live, the newest one counts, whatever order they are let go in. It doesn't point back to the service, so a component can have it, though the scene outlives the game.
- **A map that turns on:** unlike a button, a direction follows its held keys at once, so walking goes on after a menu. A held button of a map that turns off is released.
- **What a player changed** (`PlayerBindings`) is put in place of the project's by `input_actions::Apply`, for each device on its own.
- **The device:** all of them work at the same time. Only what is shown to the player should depend on `Device`.
