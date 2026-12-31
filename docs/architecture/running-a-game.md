# Running a game

For someone who works on what runs a scene: scopes, the objects in them, how they get what they need, and the frame. [Game code](../guide/game-code.md) is how to use it.

A `Game` runs a `Scene` from Play to Stop. `RunFrame(seconds)` is all that drives it: it has no window or clock, so a game's own loop and [play mode](editor.md#play-mode) use it alike.

**A running game has one scene.** Loading another places it under an entity (`Spawn`, or `CreateSceneInstance` as the editor does), and unloading it is destroying that entity. So placed and loaded scenes behave the same.

**What it starts from** is made by `OpenGameScene`: an empty entity at the top, and the scenes it is given under it, each under the one before. They are copies of open scenes with the same ids, so what runs is what is open, saved or not. The settings are the last scene's.

## What there is

| Kind | Where it is | Called | Described with |
|:-----|:------------|:-------|:---------------|
| `Behaviour` | on an entity, like a component | yes | `BehaviourBuilder`: `Export`, `Inject`, `Require` |
| `Scope` | on an entity | `Configure`, once | `ScopeBuilder`: `Export` |
| `EntryPoint` | in a scope | yes | `ClassBuilder`: `Inject` |
| any other class | in a scope | no | `ClassBuilder` or `TypeBuilder` |

- **Behaviours and scopes are `CodeComponent`s,** in the scene library. Each class has a pool of its own in the registry that owns the objects through pointers, so one stays where it is while others come and go. That is what makes plain pointers between them possible.
- **They are components for everything else.** `CodeComponentInfo` is a `ComponentInfo` made from two things, a function that makes one and the name of the pool. A script engine gives the same two for each of its classes. Copying one makes a new object with the exported fields, so files, undo, the clipboard and the Inspector need nothing of their own.
- **The edited scene has the objects too.** Nothing calls them there, so their constructors only set values.
- **The needs of a class** are in its `TypeInfo` next to its fields (`NeedInfo`): the type, whether it comes from a scope or the own entity, and a function that sets the member. What fills them knows nothing of C++ members.

## Scopes

A `Scope` on an entity says in `Configure` what there is at and under it. `Game` makes a `RunningScope` of it: a list of objects and a pointer to the one above. A need is looked for by its type in the running scope of the object, and then in those above it, so the nearest wins and scopes next to each other don't see each other's.

- **`ScopeTree`** follows the hierarchy and has the nearest running scope of each entity. The one of the whole scene has no entry, so a game without other scopes pays one lookup for a new entity.
- **The scope of the whole scene** (`Game::TopScope`) has the `Time`, and is filled before `Start` by the program that runs the game. `MakeGame`, in the native library, adds the `AssetManager`, the `Input` and the `Physics`, for play mode and a program of its own alike.
- **The engine's services are interfaces** (`AddAs<Physics, JoltPhysics>`), so a test of a game can add another one.
- **What isn't owned:** `contents.Add(object)` lists someone else's object, like a behaviour that the scope names by a `ComponentID`. It is filled in and called by whoever owns it.

## From added to running

`RunningObjects`, private to the library, has every object that is in the game, who was given what, and the order. New ones go through the same steps at the start, after a spawn and when one is added alone (`Game::Bring`):

1. From the top down, each scope is configured, and what it made is added.
2. Every object is given what it needs. One that misses something is logged and stays, but isn't ready.
3. They are sorted, what is injected before who gets it. Objects that need each other are an error and aren't ready.
4. Those that are ready, with everything they were given, and whose entity is on get `OnCreated`.
5. `OnConnected` follows at the end of the round.

**The order is a number that an object keeps** (`Rank`), so one that is switched off and on is back in its place. It is only worked out again after something moved to another scope, as only then something that is there can come to need something else.

## Changes wait for the end of a round

A round is one callback, called on everything that is connected. Nothing is taken away during one, so no loop, event or callback has something vanish under it:

| Asked for in a round | At once | At its end (`ApplyChanges`) |
|:---------------------|:--------|:----------------------------|
| destroying an entity | it and what is under it are marked (`LeavingComponent`), aren't called any more, and hear nothing. So is what is made under it. | `OnDisconnected`, `OnDestroyed`, gone |
| removing a component | it is marked (`Removing<T>`), which queries leave out | gone. Adding it again before that keeps it, with the new value, and adding what requires it keeps it as it is. |
| adding a component | there | |
| adding a behaviour or a scope | there, and not called | the steps above |
| moving to another parent | done, and the running scopes with it | objects that would get something else are disconnected, given it, and connected |
| switching an entity off or on | | disconnected or connected |
| spawning | there, and `OnCreated` ran | connected |

- **The scene asks first.** `SceneEntities` has at most one `SceneRunner`, which the `Game` is while it runs. `Destroy` and `Remove` ask it whether they can go on, and it answers no in a round and does it later. So it makes no difference who changes the scene: a behaviour, the engine or the editor.
- **Between frames** everything is taken away at once, which is what the editor's edits and their undo expect, unless it is code of the game that asks: a handler of an event that is sent from outside a frame, like a test's, can destroy its own object or the sender, so that waits for the next frame. Every call into game code goes through `Guarded`, which marks its game as busy. What is added between frames starts with the next one, so that a tree of entities that is put back piece by piece is whole when its scopes are configured.
- **What is removed is on its entity while it is told,** as on a destroy, so in `OnDisconnected` all is still as it was. It is then taken away once. It is marked until then, so it isn't given to anyone new, and a second `Remove` does nothing. Adding a behaviour or a scope back from there is an error. A plain component can still be added back, and then stays. Something added there that requires the removed behaviour gets a new one.
- **A known limit:** what is spawned between removing a behaviour and adding it again in the same round isn't given it, and doesn't get it until a move.
- **A removed scope leaves the tree first,** and a destroyed behaviour the scopes that name it, so what is spawned or moved while they are told gets nothing of them.
- **Nothing starts before what it was given.** When that is destroyed or changed by a callback in between, who needs it waits for the next pass. What is switched off is the exception: it can be given without having been created.
- **When the game stops,** what callbacks destroy and remove meanwhile is taken out of the scene at the end, so the scene can run again.
- **All changes are applied until there are none left,** as a callback in there can ask for more, in at most 100 passes. What still changes then, like a behaviour that switches itself off and on, is logged and left for the next time. Changes are applied before each round, and before the physics step, so what was just destroyed doesn't collide.
- **Destroying what others were given** is logged with the name of who lost it. They stop first, while it still works, and get null. A later move, to where they find another one, starts them again.
- **Requirements** (`Require`) are checked in `SceneEntities::Remove`, in an edited scene too: a component can't go before the object that requires it, unless both or the entity go.

## Events

An `Event` is a member of who sends it, a list of handlers that are called at once. The subscription is a flag that the event and the listener share, so either can go first. The listener's end with its `OnDisconnected`, which is why only connected objects can subscribe.

`Reactive` is a value with an event in it. `Publisher` and `Subscriber` are the two ends of an event that a scope declares with `AddMessage`, found like any other object of it.

## Many entities

**A `Query` is a view of EnTT over plain components,** which leaves out what is switched off, leaving or loses one of them. A scope with a query keeps the set of its entities, which is one more storage in the view, so there is no look at the hierarchy in the loop. The whole scene needs no set.

- **What isn't `const` is announced for every entity,** once after the call, through the same signal as `Patch`, which is what physics and the world transforms go by.
- **The cost:** optimized, about 1.1 ms to move 100,000 entities, where a loop over EnTT written by hand takes 0.6 ms with the announcing and 0.3 ms without. `tests/game/test_query_benchmark.cpp` measures it.
- **`All<T>`** goes through the pool of a behaviour's class, by the same set.

## A frame

| Part | What it does |
|:-----|:-------------|
| `BeginFrame` | the input reads the devices |
| `SendEvents` | after the pending changes are applied, the input sends the events of the actions |
| for each step that is due: `BeginStep`, **`BeforePhysics`**, `Step`, **`AfterPhysics`** | the input takes what came since the last step, and physics puts back the exact poses, then makes the step |
| `EndSteps` | the input goes back to the reading of the frame |
| `Show`, **`Update`**, **`LateUpdate`**, `Show` | physics draws between two steps |

- **What isn't bold is a `FramePart`'s,** which the input and physics are. They have to be before or after everything else, which an order among equals can't promise. `Game::Drive` adds one, and the game calls them in that order and knows nothing else of them.
- **`Time`** is that of the step around physics, and else that of the frame. `StepFraction` is how far the frame is into the next step, to draw between two of them.
- **`GameTiming`** sets the step (1/60 s) and the longest a frame counts as (0.25 s), so that a slow frame doesn't cause so many steps that the next one is slow too.

## Input actions

A game asks what the player does, and not which key is down. The project's actions are plain data in `ProjectSettings` (`InputActions`), and the Input page of the Project Settings is the only place that defines them. The starting ones have the same ids in every project (`default_actions`), so that a component can have one as its default. A field holds only the id, so it survives renaming the action.

The `Input` of a game is a `DeviceInput`: the actions and the devices of a window.

- **The same in every callback:** an action has one reading for the frame and one for the steps. A step gets what came since the one before, so that a frame without a step loses nothing and a motion adds up. What that means for a game is in the [guide](../guide/input.md#asking-in-code).
- **Events** of an action are sent from the frame's reading, so a frame without a step has them too. The pending changes are applied first, so that who was just added hears of them.
- **Focus:** Of the `InputFocus`es that live, the newest one counts, whatever order they are let go in. It doesn't point back to the input, so an object can have it, though the scene outlives the game.
- **A map that turns on:** unlike a button, a direction follows its held keys at once, so walking goes on after a menu. A held button of a map that turns off is released.
- **What a player changed** (`PlayerBindings`) is put in place of the project's by `input_actions::Apply`, for each device on its own.
- **The device:** all of them work at the same time. Only what is shown to the player should depend on `Device`.
