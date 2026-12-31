# Documentation

What is where, by what you want to do.

## The guide

For making something with Crimson, in the editor's own words.

| Page | Answers |
|:-----|:--------|
| [First steps](guide/first-steps.md) | How do I get from an empty project to a scene that plays? |
| [The editor](guide/editor.md) | What is each panel for, and how do instances, Play and saving work? |
| [Shortcuts](guide/shortcuts.md) | Which keys and mouse buttons do what? |
| [Models, textures and materials](guide/assets.md) | How do I bring in what I made elsewhere? |
| [Physics](guide/physics.md) | Which body do I use, who moves it, and how do I pick something up? |
| [Input](guide/input.md) | How do I say what the player can do, and ask for it? |
| [Game code](guide/game-code.md) | Can I write code of my own yet, and what does it look like? |
| [Writing shaders](guide/shaders.md) | What can a shader use, and what does it have to declare? |
| [Built-in shaders](guide/built-in-shaders.md) | Which shader do I pick, and what do its properties do? |

## The architecture

For changing the engine or the editor: how the parts fit together, and why it is so.

| Page | Covers |
|:-----|:-------|
| [Overview](architecture/overview.md) | the libraries, what may depend on what, and where things are |
| [Rendering](architecture/rendering.md) | the two backends, GPU resources, frames and passes, shadows |
| [Window and input](architecture/window-and-input.md) | SDL, events, keys and gamepads |
| [Types](architecture/types.md) | how components, assets and fields are described once and used everywhere |
| [Scenes](architecture/scenes.md) | entities, components, world transforms and cameras |
| [Scene files and instances](architecture/scene-files.md) | what a `.scene` says, entity ids, instances, copying |
| [Running a game](architecture/running-a-game.md) | scopes, behaviours, how they get what they need, and the frame |
| [Physics](architecture/physics.md) | how Jolt and the scene are kept in step |
| [Assets](architecture/assets.md) | ids, the manager, versions of files, GPU copies |
| [Importing](architecture/importing.md) | importers, the import cache, sub-assets, OBJ and glTF |
| [The editor](architecture/editor.md) | modes, the session, panels, the Inspector, play mode |
| [The editor's UI](architecture/editor-ui.md) | the UI layer over ImGui, and the rules for how it looks |
| [Undo and recovery](architecture/undo.md) | the edit history, what counts as unsaved, recovery copies |

## Working on it

- [Contributing](../CONTRIBUTING.md): issues, branches, commits, pull requests and the code's conventions
- [Building, testing and releasing](development.md)
- [Delivering a task with `/crimson-deliver`](deliver.md), the optional way with Claude Code
