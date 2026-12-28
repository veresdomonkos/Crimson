# Physics

For someone who wants things to fall, move and be picked up: which body to use, who moves it, and what to watch out for.

Everything here except the code works in the editor today. The code is how a system of a game does it, and [Game code](game-code.md) says where such code can run so far.

## Which body

What an entity is to physics, two components say:

| You want | Give it | Who moves it |
|:---------|:--------|:-------------|
| a floor, a wall, a rock that stays | a **Collider** | nobody. If your code moves it, it doesn't push. |
| a crate, a ball, a bullet | a **Collider** and a **Rigid Body** | physics. Your code pushes it. |
| a lift, a door, a metro | a **Collider** and a **Rigid Body** with **Kinematic** on | your code, or its parent. It pushes what is in the way, and nothing pushes it. |

A **Trigger** is a zone that blocks nothing and [says what enters and leaves it](#triggers).

A rigid body moves as one with all the colliders at and under it, down to the next rigid body. So a table is one rigid body with a collider on it for the top, and one on each of four children for the legs.

**A collider's shape** is a box, a sphere, a capsule or a mesh, and scales with its entity.

- **Center** moves the shape away from the entity's origin. A character's origin can so be at its feet.
- A **mesh** is exact on what physics doesn't move. On a dynamic body it is the mesh's convex hull, which has no holes or hollows: a bowl is filled. Build such a thing from several boxes.
- An exact mesh is solid only from the side that its triangles face.

**Mass** is in kilograms. **Fast** keeps something small and quick, like a bullet, from passing through a thin wall. It costs more, so leave it off for the rest.

## Moving things

**One side has the position and rotation of an entity at a time.** Everyone may read them, at any time.

- **Without a rigid body** they are yours.
- **A dynamic body** is moved through the `Physics` service, never by writing its transform.
- **A kinematic body** is moved by writing its transform, in `Fixed`.

What you write at another time is put back, with an error in the Console that names the entity. In the editor you can drag a body while the game runs, which teleports it.

```cpp
struct LiftComponent
{
    glm::vec3 Speed{ 0.0f, 1.0f, 0.0f };
};

void MoveLifts(ScenePart& scene, const Time& time)
{
    for (const auto [lift, moving, transform] : scene.Each<LiftComponent, TransformComponent>())
        lift.Patch<TransformComponent>([&](TransformComponent& value) { value.Position += moving.Speed * time.Delta; });
}

inline const System kMoveLifts{ "MoveLifts", Stage::Fixed, MoveLifts };
```

| To | Call | Counts |
|:---|:-----|:-------|
| push for a while, like an engine or the wind | `AddForce`, in every `Fixed` | for the next step |
| push once, like a jump or an explosion | `AddImpulse`, from any stage | in the next step |
| set how fast it goes | `SetVelocity`, `SetAngularVelocity` | in the next step, instead of the impulses before it |
| put it somewhere else | `Teleport`, with a rotation if you like | at once, and pushes nothing on the way |
| turn it | `SetRotation` | at once, and its movement goes on |

`AddForceAt` and `AddImpulseAt` push at a point, so they also turn the body. An impulse is mass times velocity: 10 for a crate of 2 kg makes it 5 m/s faster.

`SetVelocity` drops what impulses asked for before it would have added, and `SetAngularVelocity` the turn they would have given. An impulse after it adds up, so to set a velocity and push, set first.

## Asking what is there

The `Physics` service finds colliders, for what the player looks at, whether there is ground under its feet, or who is in reach of an explosion:

| Call | Finds |
|:-----|:------|
| `Raycast` | the first collider along a ray |
| `SphereCast`, `BoxCast` | the first one a shape touches that is moved along a way, like a ray with a thickness |
| `OverlapSphere`, `OverlapBox` | every collider in a place |

```cpp
// What is in the middle of the camera's view
void LookAt(const ScenePart& scene, const Physics& physics, Looking& looking)
{
    for (const auto [camera, lens, world] : scene.Each<CameraComponent, WorldTransformComponent>())
    {
        const glm::vec3 eye(world.Matrix[3]);
        const glm::vec3 forward(-world.Matrix[2]); // a camera looks along -Z

        const std::optional<PhysicsHit> hit = physics.Raycast(eye, forward, 100.0f, { .Ignore = { looking.Player } });
        looking.At = hit ? hit->Body : ConstEntity{};
    }
}
```

- **A hit** says the body, the collider, the point, the normal, the distance and the collider's material. The body is the entity of the rigid body, or the collider's own without one.
- **A filter** takes `.Layers` (all if empty), `.Ignore`, a list of bodies with all their colliders, like the one that asks, and `.Triggers`, which are skipped unless it is true.
- **What is found** is where the last step left it. Nothing is found before the first step, and what was added since the last one isn't yet. What is destroyed or switched off isn't found.
- **A cast that starts in a collider** hits it at once, at a distance of 0.

## Hearing what touches

A system asks for `const Events<Collision>&` and gets what two bodies began and ended to touch since it last ran, in the order it happened. So it can be in `Fixed` or in `Update`.

```cpp
// A sound for whatever lands hard
void PlayLandings(const Events<Collision>& collisions, Sounds& sounds)
{
    for (const Collision& collision : collisions)
    {
        if (collision.Phase == TouchPhase::Enter && collision.Speed > 2.0f)
            sounds.Thud(collision.Point, collision.Impulse);
    }
}
```

| Event | Once for each | Says |
|:------|:--------------|:-----|
| `Collision` | pair of bodies | both sides, the point, the normal from `A` to `B`, the speed they closed in with and the impulse |
| `CollisionContact` | pair of colliders | the same without the impulse |

- **Each side,** `A` and `B`, has the body, the collider and the material. Which of the two is yours, you check.
- **Every `Enter` gets its `Exit`,** which has no point, normal, speed or impulse. That also holds when a body is destroyed, switched off or changes. A destroyed one tests as false, so test before reading. A switched-off one is still there.
- **What lies still sleeps** and keeps touching, without any event.
- **The impulse is an estimate,** as if the two were alone. It is weak for what is in a pile.
- **A landing can bounce** and so be heard more than once. Go by `Speed` and leave the soft ones out. Physics looks a little ahead, so something that only just misses can be heard too.
- **In a scope,** a system hears what is about its part, and still the `Exit` of what it heard enter when that is destroyed.

## Triggers

A **Trigger** is a zone, like a goal, a pressure plate or the inside of a room. It has a shape of its own, picked like a collider's, and a layer. It needs no collider, and an entity can have both. **Create > Physics > Box Trigger** makes one.

```cpp
struct Door
{
    ConstEntity Zone;
    int Inside = 0;
};

void CountAtDoor(const Events<Trigger>& triggers, Door& door)
{
    for (const Trigger& trigger : triggers)
    {
        if (trigger.Area.Body == door.Zone)
            door.Inside += trigger.Phase == TouchPhase::Enter ? 1 : -1;
    }
}
```

| Event | Once for each | Says |
|:------|:--------------|:-----|
| `Trigger` | pair of bodies | `Area`, the side of the trigger, and `Other`, the side that entered or left |
| `TriggerContact` | pair of a trigger and a collider | the same |

- **Only rigid bodies enter,** dynamic and kinematic ones. A collider without a body doesn't, nor does another trigger, and a body never enters its own.
- **It moves like a collider:** with its entity, or as a part of the rigid body above it. Triggers on several children of one body are one zone, so what goes from one to the next doesn't leave and enter again in `Trigger`.
- **It follows the layers,** so a body only enters if its layer collides with the trigger's.
- **A mesh** is its convex hull, so that it has an inside.
- **Every `Enter` gets its `Exit`,** as with collisions. A body that falls asleep in a trigger stays in it.
- **A body with Fast on** that goes through a thin trigger within one step is noticed, with an `Enter` and an `Exit`. That goes by a straight way from where it was to where it is, without its spin. Without **Fast** it can pass unnoticed.
- **A query** skips triggers unless its filter has `.Triggers`.

## Fixed or Update

Physics moves in steps of 1/60 of a second, however often a frame is drawn. The code in `Fixed` runs once for each step, and the code in `Update` once for each frame.

| In `Fixed` | In `Update` |
|:-----------|:------------|
| forces, and moving kinematic bodies | what is seen: cameras, effects, turning the player with the mouse |
| placing something relative to a body that moves, like what is in a hand | impulses, velocities and teleports, if that is where you decide on them |
| Poses are exact. | Poses are drawn between the last two steps, so they are smooth, and up to a step behind. |

So a player that is a body is turned in `Update` with `SetRotation`, which is smooth at any frame rate, and walks in `Fixed` with `SetVelocity`.

**A vehicle needs a kinematic rigid body** even if nothing should be pushed. Without one it is drawn where the last step left it, which looks jerky, and so does the camera in it.

## Parents

A kinematic body, and a collider without a body, move with their parent. The door of a metro rides along with no code, and opens by its own transform.

A dynamic body doesn't. Its place is in the world, so a loose crate in the metro is carried by friction, as a real one is.

## Picking up and throwing

While something is held it is kinematic and under the hand. When it is let go, it is dynamic again and goes on with the speed it had.

```cpp
// Both in Fixed, after the hand was moved
void PickUp(ScenePart& scene, Physics& physics, Entity crate, Entity hand)
{
    crate.Patch<RigidBodyComponent>([](RigidBodyComponent& body) { body.Kinematic = true; });
    scene.SetParent(crate, hand);
    physics.Teleport(crate, glm::vec3(hand.Get<WorldTransformComponent>().Matrix[3]));
}

void Throw(ScenePart& scene, Physics& physics, Entity crate, const glm::vec3& push)
{
    crate.Patch<RigidBodyComponent>([](RigidBodyComponent& body) { body.Kinematic = false; });
    scene.SetParent(crate, scene.Top());
    physics.AddImpulse(crate, push); // on top of the hand's speed
}
```

A crate that is let go goes on from where the last step left it, so a place written to its Transform in the same `Fixed` that turns `Kinematic` off is lost without an error. To put it down somewhere else, `Teleport` it.

What is held pushes what it runs into, and isn't stopped by a wall itself. Without `Throw`'s impulse the crate is just let go.

## Layers

A collider is in one collision layer. **Edit > Project Settings > Physics** has the project's layers, and a table of which ones collide: point at a box to read which two it is about. A new project has **Default** and **Player**, and everything collides until you turn a pair off.

There can be 30 layers. The colliders of one body can be in different ones. A collider whose layer was removed counts as Default, with an error. Gravity is on the same page, with the values of the Earth, the Moon and Mars.

## Materials

**New Physics Material** in the Assets panel makes a file that says how a surface acts. Pick it in the collider.

- **Friction** starts at 0.5, which holds a crate on a slope of about 26 degrees. Of two that touch, the square root of their product counts, so ice (0) slides on everything.
- **Bounciness** starts at 0. Of two that touch, the larger one counts, and 1 gives all of the speed back.

## Pitfalls

- **A scale of 0** leaves a collider out, so a dynamic body that is scaled to 0 falls through the floor. To hide something, switch the entity off.
- **A collider with a mesh that is missing** is left out too, with an error that names the entity.
- **The center of mass** is worked out from the shapes. If those aren't around the entity's origin, `GetVelocity` is that of the center of mass, and `GetVelocityAt` gives that of any point.
- **Changing a body to kinematic** stops it. Read its velocity first if you need it later.
- **What sleeps** costs nothing, and wakes when what it rests on moves, changes or goes away. A kinematic body that isn't moved sleeps too, with what lies on it.

## Not there yet

- A body made for walking characters ([#195](https://github.com/veresdomonkos/Crimson/issues/195))
- Joints for doors, drawers and what hangs ([#287](https://github.com/veresdomonkos/Crimson/issues/287))
