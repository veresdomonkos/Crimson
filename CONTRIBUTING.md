# Contributing

For someone who changes Crimson: how work goes, from an issue to a merged pull request, and the conventions of the code. How the engine is put together is in [the architecture](docs/README.md#the-architecture), and building and testing in [docs/development.md](docs/development.md). The steps below can also be run with Claude Code's `/crimson-deliver`, which [docs/deliver.md](docs/deliver.md) describes.

## Issues

Work starts from an [issue](https://github.com/veresdomonkos/Crimson/issues). The bug report and feature request forms start from this shape. Each one has four parts:
- **Problem:** what is wrong or missing, and why it matters
- **Scope:** what the change covers, and what it leaves out
- **Done when:** a checklist of what has to be true at the end
- **Where to start:** the files and functions to look at first

Labels sort them:

| Label | Values |
|:------|:-------|
| `type:` | `feature`, `improvement`, `bug`, `refactor`, `chore`, `docs` |
| `area:` | `renderer`, `assets`, `scene`, `editor`, `runtime`, `build` |
| `priority:` | `high` (do next: loses work, or blocks other tickets), `medium` (within the milestone), `low` (can move to a later milestone) |
| `size:` | `S` (up to a day), `M` (a few days), `L` (a week or two), `XL` (too big for one PR: split it when it starts) |

The [milestones](https://github.com/veresdomonkos/Crimson/milestones) say when an issue is due. A large piece of work gets an umbrella issue, split into issues of their own that are done one at a time.

## Branches

One branch per issue, made from the issue so GitHub links the two:

```bash
gh issue develop <number> --name feature/<short-name> --base main --checkout
```

The prefix comes from the issue's `type:` label. It is the same word (`feature/`, `improvement/`, `refactor/`, `chore/`, `docs/`), but for `type: bug`, which is `fix/`.

The name after it is lowercase, with hyphens between words. Nothing is committed on `main` directly.

## Commits

- **Subject:** starting in lowercase, in the present tense, saying what the change does. For example, "keep a locked cursor where it was locked" or "cache the downloaded packages of the Linux CI jobs". At most 100 characters, with no period at the end.
- **Body:** why the change was needed, and anything that isn't obvious from the code. The last commit of an issue ends with `Fixes #<number>`.
- **Size:** a commit should build on its own. A larger issue can be a few commits, one for each step.
- **Checked:** the [git hooks](docs/development.md#git-hooks), which CMake turns on, refuse a commit with a wrong branch name, a subject that's too long, starts with a capital or ends with a period, wrong whitespace or a wrongly named file, and a push to `main`. CI checks the same on each pull request, and refuses `fixup!`, `squash!` and `amend!` commits, which are squashed before merging.

## Pull requests

- **Description:** a new pull request starts from `.github/pull_request_template.md`, which asks for these:
  - what changed and why
  - what was checked, and what was left to CI
  - `Fixes #<number>`
- **CI:** it has to pass on all four [jobs](docs/development.md#ci): the conventions check, Linux, Windows, and Linux with AddressSanitizer.
- **Merging:** with a merge commit. Squash instead when the branch's history shouldn't land on `main`, for example when an early commit added files a later one moved to Git LFS.

## Code

C++23, in the style the code already has:

- **Formatting:** 4 spaces, braces on their own line.
- **Names:**
  - `PascalCase` for types, functions and public members
  - `m_camelCase` for private members, `s_camelCase` for statics, `kPascalCase` for constants
  - the engine in `crimson::`, the editor in `crimson::editor::`, and its UI layer in `crimson::editor::ui::`
  - `snake_case` for namespaces, such as `scene_data` next to the `SceneData` type, so `scene_data::Parse` doesn't read as a static member
- **Groups:** in a public header (`include/`), free functions and constants that belong together go in a small namespace named after what they share, inside the header's namespace, and that part comes out of their names: `scene_data::Parse`, not `ParseSceneData`. One that is on its own stays as it is, with no namespace for a single function. Names private to the engine and the editor, and tests, are not grouped.
- **Code private to a `.cpp`:** functions and variables are `static`, and constants need nothing, as `const` and `constexpr` are already private to the file. If the private code has a type, all of it (types, constants and functions) goes in one unnamed namespace at the top of the file instead. Only that keeps two files' types of the same name apart, and it draws one line between the file's private code and its public functions. Tests too, where a file may have several blocks, each next to the tests that use it, and each follows the same rule: `static` functions when it has no types, an unnamed namespace when it has.
- **Files:** each library keeps its headers in `include/crimson/<library>/` and its sources in `src/`, which mirrors them. Paths are `snake_case`.
- **Comments say why,** or what isn't plain from the code, as a short sentence. Not what the next line does.
- **What a template needs from its parameters is a constraint**, a concept or a `requires`, and not a `static_assert` in its body, so a wrong type is refused where it is given. `static_assert` is for facts that aren't about a caller's type, such as a layout shared with a shader or a table that covers an enum.
- **No cost for testability:** nothing gets a virtual function, or anything else that costs per frame, only so one of the engine's own tests can fake it. What the engine gives a game, like `Physics`, is another matter: it is an interface so that whoever makes the game can test theirs. See [Testing](docs/development.md#testing).
- **GPU resources** only change between frames. Panels queue such changes in `EditorContext::Deferred`.
- **Editor UI:**
  - Colors, spacing, radii and font sizes come from `crimson/editor/ui/editor_theme.hpp`, never written out in a panel. [The editor's UI](docs/architecture/editor-ui.md#the-look) has the rules.
  - Panels and modes use only `crimson/editor/ui/`, never ImGui: it is private to the `crimson_editor_ui` library, so including it fails to build. A widget a panel needs goes into the layer.
  - The main action of a dialog is a `ui::PrimaryButton`.
  - Icons come from `crimson/editor/ui/icons.hpp`.
  - Inspector fields go through `crimson/editor/ui/property_fields.hpp`.
- **Errors** are logged with `LOG_ERROR`. That puts them in the Console and in the corner of the window, and makes a test fail unless it expected them.

### Design

- **Complex is fine, convoluted is not.** A hard problem may need a big system, but each operation should read straight from the call to its effect. Convoluted means: indirection that decides nothing, flags or modes that change what a function means, special cases where a general rule would do, functions doing several jobs, template tricks where plain code or a concept reads better, state kept in sync by hand in two places, behaviour hidden in constructors, moves or destructors, names that need a comment.
- **Close gaps, don't work around them.** When a type, hook or API is missing, add it instead of building a detour around it.
- **Merge code that must change together,** even with only two users. Code that only looks alike stays apart.
- **Boundaries the build enforces** beat naming conventions: a header private to a library's `src/`, access control, a distinct type. `detail::` is only for what the templates of its own header need. What another file, library or test uses is an ordinary part of the API, with a name that says what it is, and a helper with one use is better written out where it is used.
- **A lower library never names something of a higher one,** not even in a forward declaration. When a higher library has more to say about something of a lower one, the lower one has a base for it to derive from, as `TypeRole` is for what a component or an asset type has besides its fields.
- **A game never pays for the editor.** Undo, labels and other work that only the editor needs stays out of the code that a game runs too: in the editor's libraries, or left out of a build without the editor (`CRIMSON_BUILD_EDITOR=OFF`).
- **Ready for known future work** (a render thread, scripting, play mode, editing several scenes) even when that costs more now, but no machinery for a future nobody has planned.
- **Copy conventions, question mechanisms.** Follow the code's conventions (naming, layout, error handling, tests). Before copying a mechanism (how state is stored, who may change it, how changes travel, lifetimes), ask whether it was chosen or just happened, whether a later decision changed the ground under it, whether it works around a gap, and whether we'd build it that way today. Never start a second mechanism beside an existing one.
- **Rethink what is connected.** When an API changes or a mechanism goes, look at everything that used it and ask what can be simpler now, instead of swapping the old calls for new ones.
- **When these conflict:** correctness first, then enforced boundaries, then closing gaps, then consistency.

### Engine assets

The engine's own assets get a prefix for their kind: `S_` for shaders, `M_` for materials, `SM_` for meshes, `T_` for textures, `SC_` for scenes, then a `PascalCase` name, such as `S_Lit.hlsl`. Shader include files (`crimson/*.hlsli`) don't, as shaders include them by path. Before the first release, renaming one needs nothing else. After it, a rename gets a line at the end of `kRenamedEngineAssets` in `engine/assets/src/engine_renames.hpp`, so nothing saved with the old name breaks.

## Tests

A change comes with tests for what it does:
- **`tests/<library>/`** (`core`, `renderer`, `backends`, `reflection`, `assets`, `scene`, `game`, `physics`, `editor_ui` and `editor`) for anything that can run without a GPU, against `tests/support/fake_gpu.hpp` when it needs GPU resources
- **`tests/gpu/`** for what only shows on a real backend, such as what ends up in the pixels

What each covers is in [docs/development.md](docs/development.md#testing). CI runs them all on every pull request.

## Docs

A change that alters what the editor does, how the engine is used or how it works updates the page it belongs to. [docs/README.md](docs/README.md) lists them, by who reads them:

- the [README](README.md), for a visitor
- `docs/guide/`, for someone who makes a game
- `docs/architecture/`, for someone who changes the engine or the editor
- this page, [development](docs/development.md) and [deliver](docs/deliver.md), for how the work goes

Three rules keep them short:

- **A page says in its first sentence who it is for,** and holds what that reader needs. One of more than about 2,500 words is split.
- **Everything is explained in one place** and linked from the others.
- **The architecture says why, and how things fit together.** What a header or the code says just as well is left out: lists of members, signatures in prose, a function step by step. A reason, an order that matters, a limit or a measured number that isn't plain from the code stays.

Also:

- **Screenshots** come from [`crimson_editor_pictures`](docs/development.md#pictures-of-the-editor).
- **New third-party code or assets** go in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md), with their license.
