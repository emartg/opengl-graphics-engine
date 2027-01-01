
# Architecture Guide

This document provides an overview of the engine's internal design.

## Modules and Separation

The project is split into three top-level modules:

1. **`core` (static library)** - Platform-agnostic rendering engine. It contains:
   - The scene graph and node system.
   - Render pipeline logic.
   - Resource management (textures, shaders, buffers), with the shader programs (in `resources/shaders`) and the materials (in `assets/materials` and the other folders of the assets) loaded from descriptor files.
   - The assets of an assets directory: the registry and its file operations, the imports, the icons, and the node factory that builds shapes and lights from their descriptors, none of which needs an OpenGL context.
   - Mathematical utilities and geometry primitives.
   - Dependencies: OpenGL, GLAD, GLM, stb_image, Assimp, nlohmann/json.

2. **`platform` (static library)** - Platform layer, reusable by any application that needs a window. It contains:
   - Window creation and context management (`GLFW_Renderer`, the GLFW implementation of `Renderer`).
   - Input event handling (callbacks).
   - The ImGui context and its GLFW and OpenGL backends.
   - The `Gui_Layer` interface, implemented by each application to draw its own ImGui windows.
   - Dependencies: `core`, GLFW, ImGui, ImGuiFileDialog.

3. **`app` (executable)** - Sample application (scene editor). It contains:
   - The scenes: the example, the workshop, and the stress scene.
   - The ImGui editor interface (`GUI`, a `Gui_Layer`, with a menu bar whose View menu shows and hides the windows, and its windows laid out every frame in a left and a right side bar with splitters, which leave the area between them to the scene as its viewport) and its ASSETS window (`Assets_Window`).
   - Dependencies: `platform`.

This strict separation means the `core` can be linked into other applications (e.g., a simulation or scientific visualiser) without pulling in GLFW or ImGui, and that applications which need a window reuse the `platform` library instead of duplicating it.
The following diagram (Fig. 1) shows the dependencies between the modules and the libraries of the project: every arrow reads "links to" (the dotted one is a private link), and each library is a package of vcpkg or of the system, a system library, or bundled source:

<div style="display:flex; justify-content:center; align-items:center; flex-wrap:wrap; gap:20px;">
<img src="diagrams/dependencies/dependencies_and_packages.png" alt="dependencies_and_packages" title="Dependencies and Packages" style="height:520px; width:auto;" />
</div>
<p><i>Fig 1. Dependencies and packages</i></p>
<p></p>

## Render Pipeline

<div style="display:flex; justify-content:center; align-items:center; flex-wrap:wrap; gap:20px;">
<img src="diagrams/pipeline/opengl4_rendering_pipeline.png" alt="opengl4_rendering_pipeline" title="OpenGL 4 rendering pipeline" style="height:180px; width:auto;" />
</div>
<p><i>Fig 2. OpenGL 4 rendering pipeline</i></p>
<p></p>

The engine follows a structured, custom, multi-pass pipeline every frame based on the OpenGL 4 rendering pipeline represented in the diagram above (Fig. 2). The 5-phase sequence is designed to ensure correctness (depth, blending, environment capture) and performance. The diagram below (Fig. 3) shows the phases from left to right, each with its steps in order, colored by kind of work as its legend says, as `Core::run` and the `Renderer` do them.

<div style="display:flex; justify-content:center; align-items:center; flex-wrap:wrap; gap:20px;">
<img src="diagrams/pipeline/custom_rendering_pipeline.png" alt="custom_rendering_pipeline" title="Custom rendering pipeline" style="height:600px; width:auto;" />
</div>
<p><i>Fig 3. Custom rendering pipeline</i></p>
<p></p>

Next, each phase is described step-by-step.

### Phase 1: Input and Frame Setup

- `Core::run` waits for events with `glfwWaitEvents()` when nothing happens (a few frames after the last event), and while the window is minimized, when it renders nothing; with a frame limit (`--frames`) it never waits. While the user interacts, `GLFW_Renderer::wait_for_events()` wakes at about 60 Hz.
- Polls the input events.
- Builds the GUI of the frame; the GUI layer of an application sets the scene viewport (`Core::set_scene_viewport`) while it is drawn, so the frame uses the rectangle of the same frame.
- Computes the delta time.

### Phase 2: Before the Scene

- Fits the off-screen framebuffer (FBO), and the picking and outline passes, to the size of the scene viewport.
- Draws the shadow maps of the directional lights (only while the **Shadows** check box of the Debug window is on, as it is by default, `Renderer::set_is_shadow_mapping_enabled`, or its Shadow Map view is shown). For each light with shadows (`Directional_Light::set_has_shadows`, on by default), up to 4, a `Shadow_Projection` is fitted to the bounding boxes of the opaque objects, wherever the camera looks, since the shadow of an object that the camera does not see can fall on what it sees, and the objects are drawn, both faces and with instancing, into a layer of the depth texture of the `Shadow_Map_Pass` (2048 x 2048 texels by default, `Renderer::set_shadow_map_size`) with the internal Shadow Map Shader, the same program for every material, or with the Cut-Out Shadow Map Shader for a material whose textures cut parts out (`Material::get_opacity_maps`): it leaves out the texels whose opacity is below 0.5, so that the light goes through the holes. The transparent objects, the hidden ones, the light gizmos, and the objects set to cast none (`Node::set_is_shadow_caster`, which also covers what is inside a group) cast no shadow. A map covers only the objects that cast one, so a large ground that casts none leaves its texels to the others, and still receives their shadows.
- Uploads the lights of the scene to the light buffer (an SSBO that every lit shader reads in every pass of the frame), each directional light with the number of its shadow map, and the matrices of the maps to a second one. A shader that lights a surface with `compute_lighting` takes its point back to world space with the view matrix of the pass, and from there into the map, so one upload serves the camera and the environment maps. The point is first moved along its normal by a distance that depends on the size of a texel and on the angle of the light, so that a lit surface does not shadow itself, and the comparison is averaged over 3 x 3 samples of 4 texels each. Each light can multiply that distance and change the radius of the filter (`set_shadow_bias`, `set_shadow_filter_radius`).
- Converts an HDR skybox image to a cubemap, once.
- Captures the dynamic environment maps of the reflective and refractive objects (six renders of the scene per object, with the clip planes of the scene's camera, without the object itself, the hidden objects, and the light gizmos: the opaque objects, the sky, and then the transparent objects from back to front, as in the main pass).
- Draws the previews of the materials that the GUI has just asked for (`Renderer::get_material_preview`), and only the ones whose material, shader, or overrides have changed since they were drawn: the material on a sphere, forward, with 4 samples for each pixel, in a studio (a cubemap of `resources/studio`, which is also what a mirror or a glass shows) with two lights of its own, which take the place of the light buffer of the scene meanwhile. The frame of the scene is the same with previews and without them, and a frame in which nobody asks for one does nothing here.
- Processes a pending color-picking query (a click on the scene).

### Phase 3: Scene Setup

- Binds the off-screen FBO and clears its color, depth, and stencil buffers.
- Sets the view and projection matrices, and the inverse rotation of the view, in every shader of the library.
- Collects the visible nodes of the scene graph that have geometry, culls the ones outside the camera's view (frustum culling), and splits them into opaque and transparent lists by their render path (`Renderer::get_render_path`: through the G-buffer of deferred shading, or forward, with the reason), which is counted for the Debug window; the transparent ones are sorted back to front.

### Phase 4: Geometry Passes

- **Opaque pass** - Draws the opaque nodes, with instancing for the groups that share a geometry and a material (each instance carries its model matrix, color, and opacity), and one by one otherwise. With deferred shading (`Renderer::set_is_deferred_shading_enabled`, the **Deferred Shading** check box of the Debug window, on by default), it has three steps instead:
  - **G-buffer pass** - Draws the opaque nodes that deferred shading can draw (not a gizmo, not transparent, and every material with a shader that has a G-buffer stage and reads no opacity below 1 from its textures) into the G-buffer, with the G-buffer variants of their shaders and without blending: four color attachments (the view-space position, the normal, the albedo, and the specular color with the shininess) and a depth texture, the size of the scene viewport.
  - **Lighting pass** - Draws the screen quad into the off-screen image with the internal Deferred Lighting Shader, which lights each pixel that holds a surface of the G-buffer once, with the same `compute_lighting` as the forward stages, and then copies the depth of the G-buffer into the off-screen depth (`glBlitFramebuffer`), so that the passes that follow, the outline, and the picking see the whole frame.
  - **Forward opaque pass** - Draws the other opaque nodes forward, against that depth.
- **Skybox pass** - Draws the skybox cubemap behind the opaque objects.
- **Transparent pass** - Draws the transparent nodes back to front (blending on, depth test on, no depth writes).
- **Gizmo pass** - Draws the gizmos of the lights and the direction lines of the directional lights (wireframe, no face culling).
- **G-buffer pass of the views** (only while deferred shading is off and a G-buffer view of the Debug window is shown) - Draws the opaque nodes that deferred shading would draw into the G-buffer, after the frame, which it does not change. The G-buffer exists only while deferred shading is on or a G-buffer view is shown, and is released otherwise.
- **Forward comparison** (only while the Forward and Deferred Difference view of the Debug window is shown) - Before the passes above, draws them all forward into a second off-screen image (the comparison pass, with the specification of the main one, created while the view is shown and released afterwards); the passes above are then drawn with deferred shading, whether the check box is on or not. After the frame, the two images are read back and compared (`Renderer::get_image_difference`: the largest difference of each channel, and the pixels that differ, and that differ by more than 2 of 255), which the Debug window shows and the console prints once when the view is chosen.
- **Coverage pass** (only while the Render Path view of the Debug window is shown) - After the frame, which it does not change, marks the pixels where a transparent node is visible in an image of one channel, created while the view is shown and released afterwards. The transparent nodes write no depth, so the view could not find them by it; they are drawn with their own shaders, against a copy of the depth of the frame, with a blending that writes the same value whatever the shader does, so the texels that a texture cuts out are not marked.

### Phase 5: Presentation

- Renders the outline mask of the selected node (when the outline is enabled), or the picking colors in that debug mode.
- Composites the off-screen image into the scene viewport of the default framebuffer, whose other parts are cleared, with the outline and the debug modes of the screen quad (`Screen_Debug_Mode`), among them a view of each attachment of the G-buffer, of its depth, an overview of all of them beside the final image, the Render Path view, which tints the final image by the path that drew each pixel (from the depth of the G-buffer and of the frame, with the transparent nodes of the coverage pass marked by diagonal lines, over the color of what is behind them), the Forward and Deferred Difference view, which shows the difference of the two images of the forward comparison, 16 times brighter (`Renderer::PATH_DIFFERENCE_AMPLIFICATION`), and the Shadow Map view, which shows the depths of the shadow map of a directional light.
- Renders the GUI (ImGui) over the frame.
- Swaps the window buffers; the next frame starts at phase 1.

## Key Classes

- **`Core`** - Singleton orchestrator. Initialises subsystems, manages the main loop, and delegates responsibilities. It also holds the scene viewport (`Scene_Viewport`), the rectangle of the window where the scene is drawn and picked, which an application can set every frame.
- **`Renderer`** - Abstract interface for rendering. `GLFW_Renderer` (in `platform`) is the concrete GLFW implementation.
- **`Node`** - Base class for all scene entities. Implements the **Composite pattern** (parent-child hierarchy). Contains transform logic (position, rotation, scale) and virtual methods (`load()`, `draw()`, `deallocate_resources()`), and three flags for the user's actions on it: whether it can be selected, moved (its transform and its parent), and deleted. Another flag, `set_is_shadow_caster`, keeps a node and everything inside it from casting shadows (`casts_shadows` tells whether an ancestor does).
- **`Shader_Library`** - Holds the shader programs as assets: it loads every descriptor file (`<name>.shader.json`, with the program's name and the files of its stages) of a directory, compiles the programs (resolving their `#include` directives with `Shader_Preprocessor`), finds them by name, and reloads them at runtime. A descriptor can also give default values to the parameters of the shader's materials (`parameter_defaults`), which a material that does not set them is drawn with, instead of zero. A descriptor can also name a G-buffer stage (`gbuffer_fragment`), a second fragment stage that writes the surface of each fragment into the G-buffer of deferred shading instead of lighting it: the shader owns it as its G-buffer variant, a program of its own with the same vertex stage, and a material sets its values on it with `Material::apply_to`. A descriptor also says which channel of which texture slot the shader reads as opacity (`opacity_channels`), so that an object whose textures have translucent texels is drawn forward, where it can blend, and so that the light goes through the holes of its textures (`Texture` keeps the lowest value of each channel of its image). A shader has at most 14 texture slots, which take the texture units 0 to 13: the renderer reserves unit 14 for the shadow maps of the directional lights and unit 15 for the environment map (`Renderer::SHADOW_MAP_UNIT` and `Renderer::ENVIRONMENT_MAP_UNIT`), within the 16 units that OpenGL 4.5 guarantees for a fragment shader. The engine's shaders are described in `resources/shaders`, and applications can load their own directories.
- **`Material`** and **`Material_Library`** - A material describes how a surface is shaded: the shader that draws it (from the shader library), the values of the shader's `u_material` parameters, and the textures of the shader's texture slots (e.g., the albedo map). Materials are assets loaded from descriptor files (`<name>.material.json`) in `assets/materials` and the other folders of the assets, or created by the engine (for each material of an imported model, white and opaque), shared by the objects that use them. Each mesh is drawn with the material of its node (if any), its own material (e.g., an imported one), or the "Default" material; nodes can also override parameters for themselves, except the ones that the material blocks (`blocked_overrides` in its descriptor, and a check box for each parameter in the Material Editor): the renderer checks this for each material that draws a node, and the node keeps a blocked override, which applies again with a material that allows it. The color and the opacity of an object are two of these parameters (`color` and `opacity`, which the engine's material shaders declare, white and opaque by default; the "Default" material is grey), so an object has no color of its own beyond what it overrides. The renderer draws the objects whose opacity is below 1 after the opaque ones, from back to front, and it can draw with instancing the objects whose only overrides are these two, which each instance carries. A material can also sample an environment map (`u_environment_map`): the skybox, or a dynamic cubemap that the renderer captures every frame from the position of each object using it (e.g., the reflective "Mirror" and the refractive "Dynamic Glass"). The parameters of a shader are found from the active uniforms of its program (the `u_material` members that are floats, booleans, or vectors), and those that a material does not set are drawn with their default values (the ones that the shader declares, or zero). The library also saves materials to descriptor files (with the textures relative to the file), reloads them from their files, duplicates them, and renames them, which the App's Material Editor uses to create and edit materials while the scene is rendered with them.
- **Materials at startup** - The `Core` loads the descriptors of the materials directory of the assets (which must include one named "Default"), and then the ones of every other folder of the assets (`Material_Library::load_other_files`, which skips, with a warning, a file that cannot be loaded or whose name is taken).
- **`Asset_Registry`** - Finds the assets of an assets directory (materials, models, shapes, lights, skyboxes, and textures) and its folders: it scans the directory and recognizes each file by its name, without reading it, and gives every asset an identifier that survives rescans. It also creates, renames, moves, and deletes folders and assets on disk, imports files into them (`import_files`), duplicates the assets of one file (`duplicate`), refusing anything that is not an asset or a folder of the directory and never overwriting, and keeps the relative texture paths of the materials valid when a texture or a material moves (`get_move_error` tells beforehand, without changing anything, why an item cannot be moved: an item that the registry does not know, one inside the folder of a model, a cubemap skybox, a move into itself, over another item, or into the folder that already holds it). It needs no OpenGL context.
- **`Node_Factory`** - Reads the descriptors of the shape and light assets (`<name>.shape.json`: a built-in cube, sphere, cylinder, or plane with its size, whether both faces are drawn, and an optional color, which the node overrides; `<name>.light.json`: a directional light, a point light, or a spotlight with its colors, direction, range, cut-off angles, shadows (only for a directional light), and gizmo size) into a `Shape_Descriptor` or a `Light_Descriptor`, refusing what is invalid with the reason, and builds the node that a descriptor describes at a position (a light with its gizmo). The lengths of a descriptor are in metres, and the factory converts them with the number of units per metre of the scene, so the same asset fits a scene in metres and one in centimetres. The engine's default shapes and lights are such assets (`assets/shapes`, `assets/lights`), and the App places them, built by the factory, when they are dragged from the Assets window onto the scene. Reading a descriptor needs no OpenGL context; building a node does. The vertex data of the sphere and the cylinder is generated by `make_sphere_mesh()` and `make_cylinder_mesh()` (`core/model/Primitive_Meshes.h`, without a context), while the cube and the plane are written as data (`CUBE.h`, `PLANE.h`).
- **`Assimp_Model`** - A model loaded from a file with Assimp: a mesh for each group of triangles of the file, with the materials that the file describes, which it adds to the material library. The lines and the points of the file are left out, and the identical vertices of each mesh are joined (see [Loading a Model File](#loading-a-model-file)). A model with nothing to draw has no meshes, and `get_load_error()` tells why: its file cannot be read, or has no triangles. The App does not add such a model to the scene when it is dropped there, and shows the reason in the ASSETS window.
- **`Asset_Importer`** - Works out what an import copies into the assets directory: for a model, the files that Assimp opens to read it (e.g., the `.mtl` of an `.obj` or the `.bin` of a `.gltf`) and the textures of its materials, found as `Assimp_Model` finds them (`find_texture_file`), keeping their paths relative to the model in a new folder named after it; for a skybox, an `.hdr` image, or six cubemap images ordered by their names and renamed `posx`, `negx`, `posy`, `negy`, `posz`, and `negz` in a new folder; for textures, the images. It warns about what a model refers to and is not found, and copies nothing itself: `Asset_Registry::import_files` does, never overwriting, and removing what it copied if a copy fails. It needs no OpenGL context.
- **`Asset_Selection`** - Holds the items (assets and folders, identified by their paths relative to the assets directory) that a user has selected in a window: one item, items toggled one by one, and the range between an anchor and an item of the list. It follows the items that are moved or renamed, forgets the ones that no longer exist, and tells which ones are not inside another selected item (what is moved when a selection of folders and assets is dragged). It needs no OpenGL context.
- **`Asset_Icons`** - Tells which icon stands for a folder or for an asset in a window that lists them (one for each type of asset, and one for each kind of light, which its descriptor says) and which image of `resources/icons` holds it. It needs no OpenGL context: the application loads the images and draws them.
- **`Object_Parameters`** (Core) - Lists what an object can change of the materials that draw it: the parameters of their shaders (the color and the opacity first, then the others by name), each with the value that the object is drawn with, the value that its material gives, whether the object overrides it, and the reason why it cannot when a material blocks it, and it counts the overrides and writes a value as text for the marks of the Properties window. It needs no OpenGL context, and the Properties window of the App draws one control for each parameter of the list.
- **`Material_Preview_Cache`** and **`Material_Preview_Pass`** (Core) - The previews of the materials, which any application can show in its GUI with `Renderer::get_material_preview`. The cache decides which previews are kept (at most 64: the one that nobody has asked for the longest time gives its place to a new one), and which ones have to be drawn: it keeps what each was drawn with (`Material_Preview_State`: the shader and the times that it was compiled, the parameters, the overrides that the material allows, and the textures) and compares it when the preview is asked for, since a material does not tell when it changes. It needs no OpenGL context. The pass owns the OpenGL objects: the images (256 x 256, with mipmaps), the framebuffer, the sphere, the lights, and the studio.
- **`Asset_Icon_Images`** (App) - Draws the icons that `Asset_Icons` names, whose images it loads the first time that each is drawn, and the previews of the materials (`Renderer::get_material_preview`), or their icon when there is no preview. The ASSETS window shows each material as it is, the material section of the Properties window with the overrides of the selected model (one preview for each material that draws it), and the Material Editor the material that is edited. A preview that is scrolled out of the view is not asked for.
- **`Gui_Widgets`** (App) - Draws the texts that the windows of the App share, wrapped so that none is cut in a narrow side bar, places a control next to its label or below it, by the room that there is, holds the colors of the messages (errors, warnings, successes, notes, and what the user changed), chosen to be read on the background of the windows, and tells when Escape cancels a dialog (`is_dialog_cancelled`), because ImGui closes by itself only the menus and the lists.
- **`Tooltip`** (App) - Shows the tooltips of the windows of the App, with their text wrapped. It replaces any other tooltip of the frame, such as the one of a drag, as `ImGui::SetTooltip` does.
- **`Assets_Window`** (App) - The ASSETS window of the editor, in the lower part of the left column. It draws the folders and assets of the assets directory, as a grid of icons with their names (with a slider for their size) or as a list, with the preview of each material in place of its icon (a material that the library has not loaded keeps the icon, since showing a folder loads nothing), using an `Asset_Registry` (which does the file operations) and an `Asset_Selection`, and keeps only what belongs to the window: the folder that is shown, the search text, the dialogs (new folder, rename, and delete), the items that are being dragged onto a folder (the move is done at the start of the next frame, with the reasons of the registry, `get_move_error`, shown next to the cursor and, when the items are dropped, in the status), and the messages of the last operation. It also takes the assets dropped onto the scene, with an invisible target window behind the other windows over the scene viewport, which takes the mouse only while assets are dragged: a model, a shape, or a light (built by `Node_Factory` from its descriptor, in the units of the scene; a directional light rests with its gizmo, and a point light or a spotlight hangs 2 m above the point) is placed on the surface under the cursor (`Core::find_surface_point`, which reads the depth of the last frame, with the view that drew it) or on the ground plane (`Core::get_scene_ray`), and selected; a skybox replaces the skybox of the scene; a material is given to the model under the cursor (`Core::find_node_at`, which renders the picking pass without changing the selection, every frame while a material is dragged; the model is framed) or to an entry of the Scene Graph; all at the start of the next frame. Its **New / Import** menu creates folders and materials (the popup of the Material Editor; the material is saved in the current folder and opened in the editor) and imports models, skyboxes, and textures with `Asset_Importer`; **Duplicate** copies an asset (a material through `Material_Library::duplicate`, with a new name), and a double click on a material opens it in the Material Editor. `GUI` shows the attributes of the selected assets in the Properties window, and unselects the assets when something of the scene is selected.
- **`Render_Pass`** - Encapsulates off-screen framebuffer management (FBO, attachments, resolution). Used for the off-screen image of the scene, the color picking pass, and the outline mask of the selection (the dynamic environment maps and the HDR conversion keep framebuffers of their own).
- **`Shadow_Map_Pass`** - The OpenGL objects of the shadow maps: a depth texture array with a layer for each directional light, so that a shader reaches all of them through one texture unit (`Renderer::SHADOW_MAP_UNIT`), the framebuffer that draws into one layer at a time, and a sampler that reads the depths without comparing them, for the Shadow Map view.
- **`Shadow_Projection`** - The box in which the shadow map of a directional light is drawn: an orthographic projection along the direction of the light, fitted to the bounding boxes of the objects that cast shadows, so that one map serves the camera and the environment maps. It changes as little as possible when an object moves (its side takes one of a series of sizes, and it moves by whole texels), and it is the same for the same scene in any unit. It needs no OpenGL; the renderer fits one for each light in every frame that draws shadow maps.
- **`Frame_Timer`** - Measures how long each frame takes: in total, in the processor, and in the graphics card, as a whole and for each of its passes (`Frame_Pass`), and writes the frames as a table (`make_csv`). `Core::run` marks the frames and the GUI, and the `Renderer`, which owns it (`get_frame_timer`), its other passes. It is off until an application starts it, and while it is off it calls nothing of OpenGL. The graphics card writes a timestamp at the start and at the end of each pass, and the timer reads them many frames later, once they are there, and those of 128 frames at once, because asking the driver for them takes time, which every frame would pay otherwise. The frames of a warm-up are drawn but not kept, and `Core::run` does not count them. The App uses it for its `--measure` option.
- **Managers** - Dedicated services:
  - `Scene_Manager` - holds the camera and the skybox of the scene, and the unit of the scene (`set_units_per_metre`, 1 by default: a scene in metres), which gives the camera the defaults of that unit (`Camera::apply_units`: its clip planes, its speed, and the position that a reset restores, without moving it) and converts lengths given in metres.
  - `Node_Manager` - stores and retrieves nodes by ID.
  - `Selection_Manager` - handles the color picking (a click queues a pick that the next frame renders; a second click on a model climbs to its parent; a gizmo selects its light; `find_node_at` finds a node without selecting it) and the outline of the selection (`Outline_Params`: whether it is drawn, its color, and its thickness).
  - `Input_Manager` - turns the mouse input over the scene viewport into moves of the camera (right drag orbits about the selected node or the origin, middle drag pans so that the point under the mouse follows it, and the wheel dollies towards or away from the point under the mouse, whatever is selected, done by `Camera_Controller` with the speeds and limits of `Camera_Control_Params`; the point is the one of the surface drawn there, found with `Core::find_surface_point`, or, over the sky, one along the line under the mouse at the distance of the selected node or the origin; `Dolly_Target` keeps it for a series of notches, until the mouse moves or the wheel rests), while the application's GUI enables it (`set_camera_control_enabled`), and handles two keys: Delete deletes the selected node (through the selection manager), and Escape closes the window. `GLFW_Renderer` does not pass it the keys that belong to the GUI: those pressed while a text field is being edited, or while a popup of ImGui (a menu, the list of a combo, or a dialog) is open.
- **`Camera`** - The camera of the scene: its view and projection (with clip planes that an application sets, `set_clip_planes`), the defaults of the unit of the scene (`apply_units`), and the ray through a point of the scene viewport (`get_ray`), which the drops onto the scene use.
- **`Shader`** - A shader program, compiled from its stages (it keeps the previous program if a new one does not link), with the active uniforms of the program, the texture slots and the parameter defaults of its descriptor, and a cache of the locations of the uniforms that it has set (`Uniform_Location_Cache`), cleared whenever the program is replaced or released.
- **`Light`** - Abstract base for directional, point, and spot lights. Each light owns a visual gizmo (wireframe shape) that is rendered in the gizmo pass. Its position and direction are relative to its parent, like the transform of a node, so a light placed in a hierarchy (a lamp inside a model, for example) follows it.

The following UML diagrams (Figs. 4-11) detail the package layout, class hierarchies, and subsystem relationships. Fig. 4 is the overview (the modules and how they relate), and Figs. 5-11 detail its boxes: the renderer (Fig. 5), the GUI of the App (Fig. 6), the assets (Fig. 7), the managers and libraries (Fig. 8), the scene entities (Fig. 9), the shader and material model (Fig. 10), and the utilities and the geometry data (Fig. 11). The color of a block says what kind of class it is, and the legend of each diagram lists its colors and its kinds of arrows; a class with a dashed border is detailed in another of these diagrams.

<div style="display:flex; justify-content:center; align-items:center; flex-wrap:wrap; gap:20px;">
<img src="diagrams/uml/architecture_overview.png" alt="architecture_overview" title="Architecture Overview" style="height:1000px; width:auto;" />
</div>
<p><i>Fig 4. Architecture Overview</i></p>

<div style="display:flex; justify-content:center; align-items:center; flex-wrap:wrap; gap:20px;">
<img src="diagrams/uml/rendering_subsystem.png" alt="rendering_subsystem" title="Renderer" style="height:1100px; width:auto;" />
</div>
<p><i>Fig 5. Renderer</i></p>

<div style="display:flex; justify-content:center; align-items:center; flex-wrap:wrap; gap:20px;">
<img src="diagrams/uml/gui_subsystem.png" alt="gui_subsystem" title="GUI of the App" style="height:750px; width:auto;" />
</div>
<p><i>Fig 6. GUI of the App</i></p>

<div style="display:flex; justify-content:center; align-items:center; flex-wrap:wrap; gap:20px;">
<img src="diagrams/uml/assets_subsystem.png" alt="assets_subsystem" title="Assets" style="height:850px; width:auto;" />
</div>
<p><i>Fig 7. Assets</i></p>

<div style="display:flex; justify-content:center; align-items:center; flex-wrap:wrap; gap:20px;">
<img src="diagrams/uml/managers_subsystem.png" alt="managers_subsystem" title="Managers and Libraries" style="height:900px; width:auto;" />
</div>
<p><i>Fig 8. Managers and Libraries</i></p>

<div style="display:flex; justify-content:center; align-items:center; flex-wrap:wrap; gap:20px;">
<img src="diagrams/uml/scene_entities_subsystem.png" alt="scene_entities_subsystem" title="Scene Entities Subsystem" style="height:750px; width:auto;" />
</div>
<p><i>Fig 9. Scene Entities Subsystem</i></p>

<div style="display:flex; justify-content:center; align-items:center; flex-wrap:wrap; gap:20px;">
<img src="diagrams/uml/material_model.png" alt="material_model" title="Shader and Material Model" style="height:1000px; width:auto;" />
</div>
<p><i>Fig 10. Shader and Material Model</i></p>

<div style="display:flex; justify-content:center; align-items:center; flex-wrap:wrap; gap:20px;">
<img src="diagrams/uml/utilities_and_geometry_data.png" alt="utilities_and_geometry_data" title="Utilities and Geometry Data" style="height:800px; width:auto;" />
</div>
<p><i>Fig 11. Utilities and Geometry Data</i></p>

## How It Works

The diagrams of this section show the engine at work rather than its classes.

**The life of an application** (Fig. 12): the application creates a `GLFW_Renderer` with its GUI layer, gives it to the `Core`, and calls `init()`, which finds the resources and assets directories, creates the window and the OpenGL context, starts ImGui, and loads the shaders and then the materials. The application's scene is set up, `run()` renders the frames (each one as the render pipeline above describes), and `shutdown()` releases everything that owns OpenGL objects before the window and its context are destroyed.

<div style="display:flex; justify-content:center; align-items:center; flex-wrap:wrap; gap:20px;">
<img src="diagrams/sequence/startup_and_frame.png" alt="startup_and_frame" title="Startup, Frame, and Shutdown" style="height:1000px; width:auto;" />
</div>
<p><i>Fig 12. Startup, Frame, and Shutdown</i></p>

**The scene graph** (Fig. 13), shown on the App's workshop scene (`--scene workshop`): groups are models without meshes that hold other nodes, whose transforms are relative to their parent; a light holds its gizmo as a child; and the flags of a node say what the user can do with it: the floor, the wall, and the parts of the workbench are protected (they cannot be moved or deleted), and the helper volumes cannot be selected, so that a click goes through them.

<div style="display:flex; justify-content:center; align-items:center; flex-wrap:wrap; gap:20px;">
<img src="diagrams/scene_graph/workshop_scene_graph.png" alt="workshop_scene_graph" title="Scene Graph of the Workshop Scene" style="height:700px; width:auto;" />
</div>
<p><i>Fig 13. Scene Graph of the Workshop Scene</i></p>

**The windows of the App** (Fig. 14): the menu bar, the two side bars that `GUI::configure_gui_layout` lays out every frame (Scene Graph and Assets on the left, Properties and Debug on the right, each a share of its bar, with splitters between them), the scene viewport that the bars leave free, and the floating Material Editor.

<div style="display:flex; justify-content:center; align-items:center; flex-wrap:wrap; gap:20px;">
<img src="diagrams/gui/window_map.png" alt="window_map" title="Windows of the App" style="height:550px; width:auto;" />
</div>
<p><i>Fig 14. Windows of the App</i></p>

**Selecting a node with a click** (Fig. 15): a click over the scene viewport queues a pick; the next frame renders the picking pass, in which every node that can be selected has the color of its identifier, and reads the pixel under the cursor. A gizmo selects its light, a second click on a model climbs to its parent, and selecting a node clears the selection of the ASSETS window.

<div style="display:flex; justify-content:center; align-items:center; flex-wrap:wrap; gap:20px;">
<img src="diagrams/sequence/click_to_select.png" alt="click_to_select" title="Selecting a Node With a Click" style="height:900px; width:auto;" />
</div>
<p><i>Fig 15. Selecting a Node With a Click</i></p>

**Moving assets** (Fig. 16): items dragged onto a folder of the ASSETS window are moved at the start of the next frame, after `Asset_Registry::get_move_error` has found no reason to refuse; the registry never overwrites, rewrites the texture paths of the materials that the move affects, keeps the identifiers, and scans the directory again, and the materials that are loaded take the new paths of their files (`Material_Library::retarget_files`), as after a rename.

<div style="display:flex; justify-content:center; align-items:center; flex-wrap:wrap; gap:20px;">
<img src="diagrams/gui/asset_move.png" alt="asset_move" title="Moving Assets" style="height:1100px; width:auto;" />
</div>
<p><i>Fig 16. Moving Assets</i></p>

## Loading a Model File

`Assimp_Model` loads a model in five steps:

1. **Read the file** with Assimp (`Assimp_Model::IMPORT_FLAGS`): its faces are split into triangles, the transforms of its nodes are applied to the vertices, a mesh without normals gets the ones of its faces, and the triangles, the lines, and the points of an object become meshes of their own.
2. **Read the triangles** of each mesh (`Assimp_Model::read_triangles`): the position, the normal, and the texture coordinates of each vertex, and three indices for each triangle. A mesh of lines or points is left out with a warning, and so is a triangle with an index of no vertex, which a broken file can have (and the whole mesh, if no triangle is left).
3. **Join the identical vertices** (`join_identical_vertices`, in `core/model/mesh/Vertex_Joining.h`), explained below.
4. **Create the material** of the mesh from the textures of the file, unless another mesh of the file already has it.
5. **Upload the mesh** (`Mesh_Geometry::get_or_create`), unless a mesh with the same data is already on the GPU.

Steps 2 and 3 need no OpenGL context, so they are unit tested.

### Joining the Identical Vertices

**The problem.** A vertex is 32 bytes: a position, a normal, and texture coordinates. For many files (the sample `.obj` and `.fbx` models, for example) Assimp gives one vertex for each corner of each face, even when the faces that meet at a point have the same values there. A square of two triangles is then read as six vertices, although it has four corners:

| | Vertices | Indices |
| --- | --- | --- |
| As it is read | `A B C A C D` | `0 1 2`, `3 4 5` |
| With the identical vertices joined | `A B C D` | `0 1 2`, `0 2 3` |

In a closed surface of triangles about six triangles meet at each point, so there are about six times more vertices than needed. They take memory twice, on the GPU and in the copy that `Mesh_Geometry` keeps for the CPU, and they make the GPU slower: it keeps the results of the last vertices that it has transformed, and uses them again only when an index is repeated, which never happens if each corner has a vertex of its own.

**The step.** `join_identical_vertices` goes through the vertices once, in order, with a hash table that finds an equal vertex among the ones that it has kept:

1. It calculates a hash from the 32 bytes of the vertex, which chooses a slot of the table. A slot is free or holds the index of a vertex that was kept.
2. If the slot is free, the vertex is new: it is kept, next to the ones that were kept before it, and the slot takes its index.
3. If the slot holds an equal vertex, that one takes the place of this one. If it holds a different one (two vertices can have the same slot), the search goes on in the next slot, until it finds an equal vertex or a free slot.
4. At the end, each index is replaced by the one of the vertex that was kept.

The table has at least two slots for each vertex, so there is always a free one and the searches are short: the time grows with the number of vertices, and not with its square. The vertices that are kept are written in the same array as the ones that are read, so the step needs only the table and one index for each vertex (12 to 20 bytes for each one), which are released when it ends.

**It is exact.** Two vertices are joined only if all their bits are equal. Every corner of every triangle keeps the values that it had, so the image is the same, pixel by pixel. This has some consequences:

- An edge stays sharp and a seam of the texture stays open: at such a point the faces have different normals or texture coordinates, so their vertices are not joined. A model whose faces are all flat, or a file without normals, gains little.
- Vertices that are only nearly equal are not joined. Assimp has a step of its own for this (`aiProcess_JoinIdenticalVertices`), which the engine does not use, because it can also join the ones that are nearly equal: with Assimp 6.0.6 it changes the normals of 443 of the 2,100 corners of the sample traffic cone, by up to 0.00001. It also takes longer: 2.8 s for 5 million triangles, where a step of this kind took 0.6 s (one run of each).
- The vertices keep the order in which each is first found, and the triangles keep theirs. A vertex that no triangle uses stays too, so the bounding box of the model does not change.

**What it gains.** The sample models, with the same triangles:

| Model | Triangles | Vertices before | Vertices after |
| --- | --- | --- | --- |
| `Teapot.obj`, `Teapot.fbx` | 20,368 | 40,736 | 11,000 |
| `construction_helmet.obj` | 3,574 | 7,148 | 2,423 |
| `traffic_cone.gltf` | 700 | 1,372 | 1,361 |
| `teapot.gltf` (its vertices are already shared in the file) | 20,368 | 11,000 | 11,000 |

Two spheres in `.obj` files, on Windows in Release, with an NVIDIA GTX 1660 SUPER (medians of 3 runs or more; the frame has only the sphere, without vertical synchronization, and without a model it takes 0.23 ms):

| | 1 million triangles, before | after | 5 million triangles, before | after |
| --- | --- | --- | --- | --- |
| Vertices | 2,994,000 | 499,002 | 14,985,672 | 2,497,614 |
| Memory of the GPU | 103 MB | 27 MB | 513 MB | 128 MB |
| Memory that the application keeps | 305 MB | 74 MB | 1,672 MB | 409 MB |
| Time to load the file | 1.46 s | 1.39 s | 7.41 s | 6.87 s |
| GPU time of a frame | 0.73 ms | 0.50 ms | 2.87 ms | 1.14 ms |

The new step does not make the whole load longer, because afterwards there is less data to compare, to copy, and to upload: it was 5 to 7 percent shorter in these medians, although single runs of the two versions overlap.

**For an application:** `Mesh::get_vertices()` is not a list of triangles. The triangles of a mesh are in the indices of its geometry (`Mesh_Geometry::get_indices()`, three for each one). An application that builds its own `Mesh` can call `join_identical_vertices` first; the engine does it only for the models that it reads from files.
