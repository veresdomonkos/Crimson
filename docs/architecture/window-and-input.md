# Window and input

For someone who changes what comes in from the operating system: windows, keys, the mouse and gamepads. How a game asks for its actions is in [Running a game](running-a-game.md#input-actions), and how the editor's UI is fed in [The editor's UI](editor-ui.md#how-it-is-drawn-and-fed).

## SDL stays in one folder

[SDL](https://www.libsdl.org/) is used for windows, the keyboard, the mouse and gamepads, only in `engine/backends/src/sdl/`. Its audio, rendering and the rest are left out of the build. No public header includes it, the graphics devices don't call it, and the editor doesn't link it. What others need of the OS comes through the engine's own types:

- **`Desktop`** is what a program has one of, an interface of the renderer: it starts the graphics, and opens any number of windows that they all draw to. `backends::SDLDesktop` is the one there is, and only `main`, the GPU tests and the [pictures](../development.md#pictures-of-the-editor) make it. It also takes SDL's one queue of events and hands each window its own, and tells all windows about gamepads. `main` drives the loop: `desktop.PollEvents(); app.RunFrame();`. SDL runs as long as the desktop lives, so windows close before it.
- **`Window`** is the public interface, in core. It knows nothing of graphics, which draw to its [`Surface`](rendering.md#two-backends-one-api). `PixelSize` is the size of that, and `IsVisible` is false while nothing of the window is seen, as when it is minimized or covered. `SetMinimumSize` is what the user can't drag it below, never more than fits on the monitor, though some Linux window managers ignore it. `ScreenHeight` is that of its monitor in pixels, which the editor picks its UI scale by. `FitToScreen` sizes and centers it, shrinking in the same shape where the monitor is too small. The editor uses both, a game neither yet.
- **A window opens hidden,** and `Show` is for when it is ready, so it is never seen at a wrong size or place, or empty while its program loads. `WindowData::Place` sizes it before its surface is made. The editor shows it at the end of its start, at the project manager's size, or maximized with that as the size it goes back to.
- **A hidden window** (`WindowMode::Hidden`) is never shown, so the tests leave the screen alone. Its screen is 1080 pixels high, its clipboard is its own, and none of the user's input reaches it.
- **`OSWindowHandle`** names the system's own window for what has to refer to it, as the native file dialogs do for their parent.

## One path in

The window sends events, and everything else is derived from them. `WindowInput::OnEvent` keeps what is down and where the mouse is. `Update()`, once a frame after the events, turns the movement of that frame into `GetMouseDelta()`, and what went down in it into `WasPressed()`, also for a key that is up again already. `Input` uses no window, so tests feed it events.

- **What is held when the window loses focus is released then,** keys and mouse buttons, so nothing stays pressed.
- **A gamepad event** has the gamepad's whole new state, and a disconnected one is at rest. All windows hear of it. What is pressed while none of them has focus is ignored.
- **Text** comes as an event of its own, only while the window was asked for it (`SetTextInput`), as the layout and the modifiers decide it.

## A key has a position and a meaning

They are two enums (`crimson/core/keys.hpp`), so that mixing them doesn't compile:

- **`KeyPosition`** is where it is, named by what a US layout has there. It is for what has to stay in place, like the keys that move.
- **`Key`** is what it types or does in the layout in use. It is for shortcuts and text fields. On a Hungarian layout, the key at the position Y is the `Key` Z.

A key of the keypad is what it is used as, a 5 or Home. One that types something else, like an ő, has no `Key`. A release has the same `Key` as its press, also when the layout was switched in between. The window drops a key whose position it can't name.

**Names.** `input_names.hpp` has what each key and button is called in files and where a player reads it. What is printed on a key depends on the layout, so `Window::GetKeyLabel` is asked each time it is shown.

## Gamepads

All of them count as one player's, and `Input` gives what is pushed the furthest on any. Buttons are named by where they are. A stick near its middle and a trigger near its rest count as let go. The state says whether it is a PlayStation controller, and any other counts as an Xbox one, for the names on the buttons.

## The cursor

`SetCursorLocked` hides the cursor and keeps it where it was, while the mouse moves on without stopping at the edge of the screen. This is SDL's relative mode, with the cursor kept in a rect of one pixel. The move events report the locked position with the real movement, so a UI never sees the hidden cursor wander.
