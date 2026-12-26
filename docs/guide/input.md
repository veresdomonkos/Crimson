# Input

For someone who makes a game that is played with a keyboard, a mouse or a gamepad: say once what the player can do, and ask for that instead of for keys.

## Actions

**Edit > Project Settings > Input** has the project's actions. A new project has **Move**, **Look**, **Jump** and **Grab**, with keys and gamepad buttons for each.

**Add Action** asks for its kind, which can't be changed later:

| Kind | For | Gives |
|:-----|:----|:------|
| Button | jumping, grabbing | whether it is held, and was just pressed or released |
| Axis | leaning, a throttle | -1 to 1 |
| Direction | walking | right and up, no longer than 1 together |
| Motion | looking around | the degrees to turn in this frame, the same for a mouse and a stick at any frame rate |

Click an action to unfold it. Under **Keyboard and Mouse** and **Gamepad** is what does it on each, and next to them what the action gives while you try it. **+** takes the next key or button you press, and a right click on it offers a list to pick from. Click a key to remove it.

A key is bound by where it is on the keyboard. `W`, `A`, `S` and `D` stay next to each other on a French layout, and the page shows what is printed on them there.

## Maps

Actions are in **maps**, which are on and off together, like one for walking and one for a menu. A map with **On at start** is on until the game asks for others.

## Asking in code

[Game code](game-code.md) says where such code can run so far. A system asks the `InputService`:

```cpp
struct WalkerComponent
{
    InputDirection Move = default_actions::kMove;
    InputButton Jump = default_actions::kJump;
};

void Walk(ScenePart& scene, Physics& physics, const InputService& input)
{
    for (const auto [entity, walker] : scene.Each<WalkerComponent>())
    {
        const glm::vec2 direction = input.Value(walker.Move) * 4.0f;

        glm::vec3 velocity = physics.GetVelocity(entity);
        velocity.x = direction.x;
        velocity.z = -direction.y; // forward is -Z
        if (input.Pressed(walker.Jump)) // also in the air, as physics can't be asked for the ground yet
            velocity.y = 5.0f;

        physics.SetVelocity(entity, velocity);
    }
}

inline const System kWalk{ "Walk", Stage::Fixed, Walk };
```

- **It is asked the same way in every stage.** In `Fixed` a press is seen by exactly one step, so no jump is lost or doubled at any frame rate.
- **A component has the action, not its name,** so the action can be renamed. In the Inspector it is picked from the project's actions of that kind.
- **A menu** holds an `InputFocus` while it is open: `input.Focus({ menuMap })` turns exactly those maps on from the next frame, until it is let go. A button that was already held does nothing until it is pressed again.
- **What to show the player** is `input.ButtonName(walker.Jump.Id)`: "Space", "A" or "Cross", for the device that was used last.

All gamepads count as one player's. They can be connected at any time. The game can't lock the mouse cursor in its window yet ([#288](https://github.com/veresdomonkos/Crimson/issues/288)).
