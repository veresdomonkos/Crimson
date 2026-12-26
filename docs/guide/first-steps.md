# First steps

For someone who opens Crimson Editor for the first time: from a project to a scene that plays.

## Open a project

Start the editor. The project manager lists the projects you had open, makes a **New Project**, and adds an existing one to the list with **Open Folder...**. The selected project's picture, folder and main scene are beside the list; **Find Folder...** finds one that was moved. `samples/Demo` is one to look around in.

![The project manager with the demo project selected](../images/project-manager.png)

A project is a folder with a `project.crimson` file and an `assets/` folder. Its `.crimson/` folder can be made again, but for copies of unsaved scenes, so keep it out of version control. The `.meta` files next to the assets do belong there: they hold each asset's id and import settings.

On the command line, `--project <folder>` opens a project straight away. The editor uses Vulkan, and OpenGL if Vulkan can't start. `--opengl` picks OpenGL.

## Fill the scene

1. Right-click in the Hierarchy, or use the **Create** menu, for an empty entity, a light, a camera, a collider or a built-in mesh under **3D Object**.
2. Make a **Plane** as the floor and a **Cube**, and drag the cube up. The gizmo in the Scene view moves, turns and scales what is selected (`W`, `E` and `R`).
3. Drag a model from the Assets panel into the Scene view. [Models, textures and materials](assets.md) says how to bring one in.

A new scene has a sun. It has no camera, which the game needs: add one with **Create > Camera**, and look through it with the camera button in the Scene view's toolbar to place it.

## Give it a material

Right-click in the Assets panel and choose **New Material**. Pick it with the button next to the material in the cube's Mesh Renderer, or drop it on the cube in the Scene view. The material's Inspector shows what its shader has to set.

To make a shader of your own, choose **New Shader** and double-click it. It reloads each time you save it. [Writing shaders](shaders.md) has the rest.

## Let it fall

1. Select the plane, **Add Component > Collider**, and make its **Size** 10, 0.1, 10, with a **Center** of 0, -0.05, 0.
2. Give the cube a **Collider** too, which is a cube of 1 by default, and a **Rigid Body**.
3. Press **Play** at the top of the window. The Game panel comes to the front, and the cube falls on the floor.
4. Press **Stop**, and the scene is as it was before.

[Physics](physics.md) goes on from here.

## Save

**File > Save All** or `Ctrl+S` saves the scene and every asset you edited. Closing with unsaved changes asks first.
