# Undo and recovery

For someone who adds something that changes a scene or an asset in the editor: how a change is recorded, what one step is, and how the editor knows what is unsaved.

## Changing things

**`SceneEditor` changes the open scene and `AssetEditor` the project's assets, and both record what they do.** Panels have nothing else to change either with, and the engine knows nothing of undo. **`Patch` changes something, and `Edit` is a `Patch` with undo:**

```cpp
editor.Edit<TransformComponent>(entity, [&](TransformComponent& transform) { transform.Position = position; }, "Move");
```

`Edit` runs its callback on a copy and writes that back only if it is different. An entity that is gone makes a call do nothing. What an edit refers to is loaded with it.

- **Assets:** a step holds the asset itself or the import settings, and not what is imported from them, so a texture's settings don't copy its pixels. File operations can't be undone.
- **Project settings** are saved at once with the change recorded, and undo writes the file again. So they are never unsaved.

## Steps

`EditHistory` keeps the steps and knows nothing of what is edited. A change is an `EditChange`, given to `Record` right after it was made. What is recorded until `Commit` is one step, and undo goes through its changes in reverse, so edits of the scene and of assets are undone in the order they were made.

- **When a step ends:** on every update of the session where nothing is held, which is a field, the gizmo, a handle or the picker (`IsEditing`). So a whole drag, typing a name or a visit to the picker is one step. Undo and redo do nothing while something is held. Saving and closing always end the step.
- **A long drag is one change:** a change merges into an earlier one of the same thing, as long as only values were set in between. One that ends where it started is dropped.
- **What undo puts back** is only what changed, so entity handles and the Hierarchy's open nodes stay.
- **A deleted entity** comes back with its ids and its place, but as a new entity. So changes refer to entities by their ids.
- **Making a scene and unpacking** put what the entity had back into the same entity, so references from outside come back too. An instance that is put back has its scene as the file is then. If that is gone, or would make the scene contain itself, the step is refused and stays to be tried again. Undoing never deletes the file that was made.
- **A change of something that is gone,** like a deleted asset, is stepped past.
- **The 100 latest steps are kept.** Opening another scene, or reading the open one again from disk, clears them. An asset that was unsaved stays so.

## What is unsaved

**Only the history knows.** Each content a document (the open scene or a data asset) has had is a state with an id. The history keeps which one it is in and which one its file says, and the document is unsaved when the two differ.

| What happens | The states |
|:-------------|:-----------|
| a step | leads from one state to a new one, undo back and redo forward. So undoing to what was saved is saved again. |
| it is saved (`MarkSaved`) | the file says the state it is in |
| its file is read again (`MarkRead`) | a new state, which the file says. No older step leads to it, so undoing one makes the document unsaved. |
| its file changed, and that is ignored to keep an edit (`MarkUnsaved`) | the file says none of them, so it is unsaved whatever is undone |
| its file is gone (`Forget`) | nothing of it is unsaved |

A changed file that doesn't import changes nothing. The asset stays the last version that did, and isn't marked, as saving it would write over what somebody may still be editing.

## While playing

The steps from before Play are set aside (`BeginBranch`), so they can't be undone, and `EndBranch` at Stop puts what was recorded meanwhile after them. That is only edits of assets and project settings, as the running scene's `SceneEditor` has no history.

- **Without any,** undo and redo are as they were before Play. **With some,** what could be redone before goes, as after any edit.
- **If play alone made more than 100 steps,** the older ones go as well, as they no longer lead up to what is left.
- **A mark where undo stops wouldn't do:** redo would reach steps from before Play, and 100 edits would push out all of them.

## Recovery copies

A copy of the open scene's unsaved changes is kept in `.crimson/recovery/`, to offer back after the editor didn't close normally. Unsaved assets aren't covered ([#146](https://github.com/veresdomonkos/Crimson/issues/146)).

- **Writing:** every 30 seconds if something changed, and when Play starts, as code of the game can take the editor with it. The scene is written to text on the main thread, as that reads the live scene, and to disk on a thread of `RecoveryFiles`. Asking about a file waits for its write, so it all behaves as if it were synchronous.
- **Offering:** every scene load checks for a copy. One that isn't newer than the scene's file is deleted without asking. **Restore** opens a newer one as unsaved changes, which stay unsaved whatever is undone. No copy is written while one is offered, so work that wasn't saved is never written over.
- **One that can't be read,** such as one of a newer version, is renamed to `<scene id>.scene.1`, which the log says, and nothing removes it.
- **Removing:** on a save, on a normal close or a switch of scenes, when undo leads back to what the file says, and when the scene's file is deleted. Only a copy that this session wrote or restored is removed, so one that was offered and not answered stays for next time.

**A scene file that changes on disk** while the open scene is unsaved asks whether to reload it or keep the edits. Without unsaved edits it is read again.
