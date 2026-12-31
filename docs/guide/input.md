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

[Game code](game-code.md) says where such code can run. A behaviour injects the `Input`:

```cpp
class Walker : public Behaviour
{
public:
    InputDirection Move = default_actions::kMove;
    InputButton Jump = default_actions::kJump;

    void BeforePhysics() override
    {
        const glm::vec2 direction = m_input->Value(Move) * 4.0f;

        glm::vec3 velocity = m_physics->GetVelocity(GetEntity());
        velocity.x = direction.x;
        velocity.z = -direction.y; // forward is -Z
        if (m_input->Pressed(Jump)) // also in the air, for which a Raycast down can ask for the ground
            velocity.y = 5.0f;

        m_physics->SetVelocity(GetEntity(), velocity);
    }
private:
    Input* m_input = nullptr;
    Physics* m_physics = nullptr;

    friend void Describe(BehaviourBuilder<Walker>& walker)
    {
        walker.Named("walker", "Walker").Export("move", &Walker::Move).Export("jump", &Walker::Jump)
            .Inject(&Walker::m_input).Inject(&Walker::m_physics);
    }
};
```

- **It is asked the same way in every callback.** In `BeforePhysics` a press is seen by exactly one step, so no jump is lost or doubled at any frame rate.
- **A field has the action, not its name,** so the action can be renamed. In the Inspector it is picked from the project's actions of that kind.
- **A menu** holds an `InputFocus` while it is open: `m_input->Focus({ menuMap })` turns exactly those maps on from the next frame, until it is let go. A button that was already held does nothing until it is pressed again.
- **What to show the player** is `m_input->ButtonName(Jump.Id)`: "Space", "A" or "Cross", for the device that was used last.

## Being told

Instead of asking in each frame, a behaviour can subscribe to an action, in `OnConnected`:

```cpp
class Jumper : public Behaviour
{
public:
    InputButton Jump = default_actions::kJump;

    void OnConnected() override { m_input->OnPressed(Jump).Subscribe(this, &Jumper::Jumped); }
private:
    void Jumped()
    {
        glm::vec3 velocity = m_physics->GetVelocity(GetEntity());
        velocity.y = 5.0f;
        m_physics->SetVelocity(GetEntity(), velocity);
    }

    Input* m_input = nullptr;
    Physics* m_physics = nullptr;

    friend void Describe(BehaviourBuilder<Jumper>& jumper)
    {
        jumper.Named("jumper", "Jumper").Export("jump", &Jumper::Jump).Inject(&Jumper::m_input).Inject(&Jumper::m_physics);
    }
};
```

| Event | Of | Sent | The method takes |
|:------|:---|:-----|:-----------------|
| `OnPressed` | a button | when it was pressed | nothing |
| `OnReleased` | a button | when it was released | nothing |
| `OnChanged` | an axis | when its value changes, also back to zero | a `float` |
| `OnChanged` | a direction | the same | a `glm::vec2` |
| `OnMoved` | a motion | in each frame in which it moved | the degrees to turn, a `glm::vec2` |

- **They come at the start of a frame,** before `BeforePhysics`, once, also in a frame without a step. A kinematic body is still moved in `BeforePhysics`: what a handler writes to its transform is put back.
- **An action that is empty, unknown or in a map that is off** sends nothing. When a map turns off, what was held or pushed is told that it ended, once.
- **The action is the one the field had** when it subscribed.

All gamepads count as one player's. They can be connected at any time. The game can't lock the mouse cursor in its window yet ([#288](https://github.com/veresdomonkos/Crimson/issues/288)).
