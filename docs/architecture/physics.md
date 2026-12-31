# Physics

For someone who changes how Jolt and the scene are kept in step: who writes what, when, and why in that order. Using it is in the [guide](../guide/physics.md).

[Jolt Physics](https://github.com/jrouwe/JoltPhysics) does the simulation. It is made for games, uses several threads, and is light to build. Only `engine/physics_jolt/src/` sees its headers. The `Physics` that a game has is an interface in `engine/physics`, next to the components, and behind it is a `JoltPhysics`, a `FramePart` that the [game drives](running-a-game.md#a-frame).

## What a body is

A `RigidBodyComponent` with all the colliders at and under its entity, down to the next rigid body. A collider without one above it stands still. Several shapes in one body are colliders on children, so a component never has a list of shapes.

**Triggers are a second body per owner,** a Jolt sensor with the trigger parts, kinematic under a rigid body and else static. Under a rigid body it is put where the owner is before each step, and again after it for the queries. A static one is only moved when the scene's changes say so, as a static collider is. Making single contacts of the one body into sensor contacts instead would have needed the mass and the queries to leave parts out, and Jolt never tests a static body against a kinematic one.

Bodies follow their components: what changes makes its body stale, and the next step refreshes it (`PhysicsWorld::Refresh`). That goes for assets too, like a mesh that was imported again.

## The frame

| When | What it does |
|:-----|:-------------|
| `BeginStep`, before `BeforePhysics` | puts the exact poses back into the transforms |
| `BeforePhysics`, the game's | reads exact poses, adds forces, moves kinematic bodies by their transforms or their parents |
| `Step` | takes in the components, where the game put the kinematic bodies and what it asked for, makes the step, writes the exact poses and tells what touched |
| `Show`, before `Update` | writes the poses between the last two steps, by `Time::StepFraction`, so movement is smooth at any frame rate |
| `Show`, after `LateUpdate` | the same again, for a dynamic body whose parent moved in this frame |

**The step is after every `BeforePhysics`,** so a force counts in the step it was asked for. What is drawn is up to one step behind the simulation.

**What is new in the scene** each part finds out with a `ChangeReader`: which entities got, lost or changed a component since it last asked. It follows the component (`SceneEntities::Follow`), so nothing is compared, and each part has its own, as they run at different times.

## Who writes a transform

One side has the position and rotation of an entity at a time, and the [guide](../guide/physics.md#moving-things) says which. Behind that:

- **A dynamic body** is physics' from its first step on.
- **A kinematic body** is the game's in `BeforePhysics`, and the step takes it where the game put it. At other times physics draws it between the steps.
- **What is written at another time** is put back, with one error for each body.

`Teleport` and `SetRotation` are the way around that, at any time and at once:

- **`Teleport`** jumps without pushing what is between. What is under the entity jumps along by the same movement, at any depth, so a player keeps what is in its hand and a metro its doors, and it can be let go right after. Only a dynamic body stays where it is, with all that is under that.
- **`SetRotation`** only turns the body, and its movement goes on, so a player is turned smoothly in Update. A kinematic body that turns with it does that in the step, so what a player holds pushes what it swings into.

## When things count

**What the components say and what is asked for counts in the next step,** in any order. So what the game makes can get its parts, its place and its push as it likes. Only a velocity that is set has an order with impulses: `SetVelocity` drops what those asked for before it would have added, `SetAngularVelocity` the turn they would have given, and one asked for after it adds up. The getters have what was asked for counted in, and never change anything: neither asking nor how often a frame is drawn may change the simulation. The tests compare two runs of the same game for that.

- **Velocity stays when the components change,** except that a body that becomes kinematic stops. One that becomes dynamic goes on from where it was at the last step, with its speed.
- **A kinematic body that gets another parent outside `BeforePhysics`** stays where the last step left it, and follows the new one from the next step on.
- **Bodies are made in the order they were found,** as that has a say in what the simulation does.

## Parents and scale

- A kinematic body, and a collider without a body, follow their parent. A dynamic body's place is in the world, so a parent that moves doesn't take it along.
- What is drawn of a kinematic body is measured from its parent, so that something riding in a vehicle doesn't shake in it.
- Physics never changes a body's scale. A collider with a scale of 0 has no shape and is left out.

## The center of mass

It is worked out from the shapes, and isn't the entity's origin when they aren't around that. Forces, impulses and velocities are at the center of mass, so an impulse of mass times velocity gives that velocity. Poses and `Teleport` are the origin's.

Between two steps the origin is drawn on a straight line. For a fast spin around a center that is far away, that is a few millimetres off its arc.

## Shapes and layers

- **A mesh** is exact on what physics doesn't move, and its convex hull on a dynamic body, as Jolt doesn't collide two exact ones. An exact one is solid from the side its triangles face.
- **A collider that can't have a shape,** as its mesh isn't loaded or its scale is 0, is left out, with an error that names the entity.
- **Layers** are in the project's `PhysicsSettings`. There are at most 30, as a body keeps those of all its colliders as bits of one number. Each pair of parts is checked by the layers of the two parts. A layer that is gone counts as Default.
- **`Fast`** checks a body's whole way in each step.
- **Limits:** 65536 bodies and 10240 contacts in a step, which are the numbers of Jolt's examples for a real game. Going over either is an error in the log.

## What touches

`ContactTracker` is Jolt's contact listener. In a step it notes each pair of colliders that touch, and after it compares them with those of the step before: a new pair entered, and a missing one left. From that follow the events per pair of colliders and per pair of bodies, sorted by entity so two runs send the same. `JoltPhysics` tells each side as it sees it, if someone listens to that entity.

- **Not by Jolt's removed contacts,** which it also reports when bodies fall asleep. A missing pair of two bodies that both sleep is carried over.
- **Collider pairs come from the validation of each hit,** as Jolt merges the hits of a compound into one manifold, which names one collider of each.
- **Jolt's cache** of a pair of bodies that barely moved gives manifolds without a validation. Then the colliders of the step before are kept.
- **Jolt doesn't look from what stands still,** so a new or moved static sensor wakes what is around it.
- **Jolt's continuous collision leaves sensors out,** so after a step each collider of a `Fast` body is swept against the triggers, straight from its place before to the one after. What it went through without being in it at either end enters and exits in that step.
- **The impulse** is `EstimateCollisionResponse`, of the new contacts of two bodies. It is on the pair of bodies only, as Jolt solves a merged manifold.

## Rest and threads

- **A body that lies still sleeps:** it costs nothing and its transform isn't written. Jolt lets it sleep on when what it rests on goes or changes, so `WakeAround` wakes it.
- **A kinematic body sleeps too** when nobody moves it, or it would keep awake what lies on it. That is why one that Jolt has exactly where it should be gets no speed and isn't put there again after the step. The comparison has no tolerance, as that would swallow a slow movement, and any other place wakes the body.
- **Jolt's own threads run during the step only.** They run Jolt, our filters and the contact listener, which read what physics copied from the components, and never the scene, an asset or the log.
