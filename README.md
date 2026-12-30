
# OpenGL 4.5 based Graphics Engine

[![Language](https://img.shields.io/badge/C%2B%2B-23-blue.svg)](https://isocpp.org/)
[![OpenGL](https://img.shields.io/badge/OpenGL-4.5-red.svg)](https://www.opengl.org/)
[![CI](https://github.com/emartg/opengl-graphics-engine/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/emartg/opengl-graphics-engine/actions/workflows/ci.yml)
[![CMake](https://img.shields.io/badge/CMake-≥3.26-brightgreen.svg)](https://cmake.org/)
[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](https://opensource.org/licenses/MIT)

A **modular, extensible 3D graphics engine** built from scratch with OpenGL 4.5. Initially developed as a Bachelor's Thesis (TFG), it serves as a lightweight prototyping platform for real-time rendering, featuring a composite scene graph, lighting, model import, an immediate-mode GUI editor, among other functionalities.

---

## Features

- **Scene Graph & Composite Pattern** - Hierarchical node system with transform inheritance, grouping, and drag-and-drop reparenting in the GUI.
- **Lighting** - Point lights, spotlights, and directional lights with editable parameters (color, intensity, attenuation, cut-off angles) and visual gizmos.
- **Model Import** - Load 3D models (`.obj`, `.gltf`, `.fbx`, etc.) via **Assimp**.
- **Skyboxes** - HDR environment maps and custom cubemap loading (six face images).
- **Reflection & Refraction** - Dynamic per-object environment maps with ping-pong buffering to avoid recursion.
- **Transparency & Blending** - Alpha channel support with back-to-front sorting for correct blending.
- **Deferred Shading** - The opaque objects whose shaders have a G-buffer stage are drawn into a G-buffer and lit once per pixel, and the other objects are drawn forward after them; on by default, with a switch and debug views in the Debug window.
- **Shadows** - The directional lights cast shadows from the opaque objects, with the holes of their cut-out textures, onto everything that is lit, in both render paths and in the environment maps; on by default, with settings for each light, a switch for each object, and a debug view of the shadow maps.
- **Color Picking & Outlining** - Click-to-select objects using off-screen color encoding; selected objects are highlighted with a depth-aware outline.
- **ImGui Editor** - Rich GUI panels, arranged in a left and a right side bar around the view of the scene:
  - *Scene Graph* - tree view with drag-and-drop reparenting.
  - *Properties* - real-time editing of transforms, light parameters, etc., and a material section for each model: its material, with a preview that shows it as the model has it, and the parameters of its shader, which the model can change for itself, with each override marked and reset on its own.
  - *Debug* - visualisation modes (Normal, Inverted Colors, Picking Colors, Grid Overlay, views of the G-buffer of deferred shading, the render path of each pixel, the difference of the frame drawn forward and with deferred shading, and the shadow map of a directional light), performance stats, the objects by render path, and the rendering settings: frustum culling, instancing, deferred shading and shadows (both on by default), a light that alone lights the frame, and a breakdown of the next frame in the console.
  - *Assets* - browse the folders and assets of the assets directory (whose path on disk the panel shows) as a grid of icons or as a list, with a preview of each material (a sphere drawn with it), select them, and create, rename, move (by dragging), duplicate, and delete folders and assets; create materials and import models (with the files that they refer to), skyboxes, and textures by copying them into the assets; double-click a material to edit it; drag a model, a shape, or a light onto the scene to place it, a skybox to use it, and a material onto a model (in the scene or in the *Scene Graph*) to give it to that model.
  - *Material Editor* - create, duplicate, rename, and edit materials (parameters, which of them objects cannot override, textures, environment map) with a preview that follows each change, while the scene is rendered with them, and save them to (or reload them from) their descriptor files.
- **Shapes, Lights, and Scenes as Data** - Built-in cubes, spheres, cylinders, and planes and the three kinds of light described by small descriptor files in metres, sample skyboxes made by the project, scenes in any unit of length, and two sample scenes in the App (the example scene of basic shapes and a workshop with imported models).
- **Efficient Event-Driven Loop** - Blocks on idle using `glfwWaitEvents()`, reducing CPU usage to near zero when inactive.
- **Rendering Performance** - Frustum culling, geometries shared between identical meshes, instanced rendering of repeated shapes, and a shader storage buffer for any number of lights.
- **Reusable Libraries** - `Engine::Core` and `Engine::Platform` can be consumed by other CMake projects (e.g., as a Git submodule).
- **Cross-Platform Builds & CI** - Windows (MSVC, MinGW) and Linux (GCC, Clang) builds, checked by GitHub Actions on every pull request and push to `main` (unit tests on both platforms, smoke tests on Linux).

---

## Architecture Overview

The engine is split into three CMake modules:

| Module | Description |
| ------ | ----------- |
| **`core`** | Static library containing all rendering logic, scene management, shaders, and resource handling. Dependencies: OpenGL, GLAD, GLM, stb_image, Assimp, nlohmann/json. |
| **`platform`** | Static library providing the reusable window, input, and ImGui integration layer. It depends on `core`, GLFW, ImGui, and ImGuiFileDialog. |
| **`app`** | Executable containing the scene editor and example scenes. It depends on `platform` (and receives `core` transitively). |

This separation allows the `core` to be reused in other projects without pulling GUI or windowing dependencies, while applications that need a window can reuse `platform`.

For a detailed class diagram and pipeline description, see the [Architecture Guide](docs/architecture.md).

---

## Dependencies

| Library | Version | Purpose |
| ------- | ------- | ------- |
| OpenGL | 4.5 Core | Graphics API |
| GLFW | 3.5.1 | Window creation, input, context |
| GLAD | 0.1.36 | OpenGL extension loading |
| GLM | 1.0.3 | Vector/matrix mathematics |
| stb_image | 2.30 | Image loading (`.jpg`, `.png`, etc.) |
| Dear ImGui | 1.91.6 | Immediate-mode GUI |
| Assimp | 6.0.6 | 3D model import |
| nlohmann/json | 3.12.0 | JSON parsing (shader descriptors) |

On Windows, GLFW, GLM, Assimp, and nlohmann/json are built by [vcpkg](https://github.com/microsoft/vcpkg) from the `vcpkg.json` manifest (the versions above); on Linux, the versions of the system packages are used.

CMake (≥3.26) with the Ninja generator is recommended, but any generator works. The Engine is written in C++23 (a compiler that supports it is required, see the build instructions).

---

## Building

See the detailed [Build Instructions](docs/build_instructions.md) for platform-specific steps. In short:

From an x64 Visual Studio Developer PowerShell (the Ninja presets with MSVC need `cl` in the `PATH`; see the build instructions):

```powershell
# Configure the default Ninja/MSVC x64 Debug preset (vcpkg builds the dependencies on the first configuration)
cmake --preset ninja-msvc-debug

# Build App and its dependencies
cmake --build --preset ninja-msvc-debug

# Run (resources are located automatically, whatever the working directory)
./out/build/ninja-msvc-debug/bin/App.exe
```

In VS Code, install **CMake Tools** and **C/C++**, select a Visual Studio preset (for example `vs2026-msvc-debug`, which finds MSVC by itself) or a MinGW preset, configure the project, set `App` as the build target, and use **CMake: Build** or the `Debug App (CMake)` launch configuration. The Ninja presets with MSVC work in VS Code only when it was started from a developer PowerShell, and the build instructions recommend `"cmake.configureOnOpen": false` so that a preset is never configured in the wrong environment. Visual Studio uses the same presets from `CMakePresets.json`, while native Visual Studio or other generators use their own descriptive build directory. See the [Build Instructions](docs/build_instructions.md) for the complete IDE and CLI workflows.

Every Windows preset uses vcpkg: the dependencies are declared in `vcpkg.json` (vcpkg manifest mode), so vcpkg builds and installs them during the first configuration (`x64-windows` triplet with MSVC, `x64-mingw-dynamic` with MinGW). Before configuring, clone and bootstrap [vcpkg](https://github.com/microsoft/vcpkg), and set `VCPKG_ROOT` (and, for MinGW, `MINGW_ROOT`) as user environment variables:

```powershell
[Environment]::SetEnvironmentVariable("VCPKG_ROOT", "C:\path\to\vcpkg", "User")
[Environment]::SetEnvironmentVariable("MINGW_ROOT", "C:\path\to\mingw64", "User")
```

Restart VS Code after changing these variables. For MinGW, use the `mingw-gcc-vcpkg-debug` or `mingw-gcc-vcpkg-release` preset, which use the MinGW Makefiles generator and GCC. In a new ordinary PowerShell terminal, configure and build with the CMake of the CMake installer, called by its full path (a MinGW distribution may include its own `cmake.exe`, which cannot download over HTTPS):

```powershell
$env:Path = "$env:MINGW_ROOT\bin;$env:Path"
$env:VCPKG_ROOT = [Environment]::GetEnvironmentVariable("VCPKG_ROOT", "User")
$cmake = "$env:ProgramFiles\CMake\bin\cmake.exe"
& $cmake --fresh --preset mingw-gcc-vcpkg-debug
& $cmake --build --preset mingw-gcc-vcpkg-debug --parallel
```

These commands change the environment of the terminal until it is closed: build with another compiler in a new terminal.

Use the release preset for Release builds. If CMake reports that GLFW or Assimp is missing, verify that `VCPKG_ROOT` points to an up-to-date vcpkg Git clone that contains the `builtin-baseline` commit of `vcpkg.json`, then reconfigure with `cmake --fresh`. A Visual Studio Developer PowerShell may set `VCPKG_ROOT` to the vcpkg instance of Visual Studio; restore your own with `$env:VCPKG_ROOT = [Environment]::GetEnvironmentVariable("VCPKG_ROOT", "User")`.

Alternatively, build directly with CMake from a Visual Studio Developer PowerShell. Keep manual builds under `out/build/` and use a fresh directory when changing compilers or generators:

```powershell
cmake -S . -B out/build/manual-ninja-msvc-release -G Ninja `
  -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_C_COMPILER=cl `
  -DCMAKE_CXX_COMPILER=cl `
  -DCMAKE_TOOLCHAIN_FILE="$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" `
  -DVCPKG_TARGET_TRIPLET=x64-windows
cmake --build out/build/manual-ninja-msvc-release --parallel
out/build/manual-ninja-msvc-release\bin\App.exe
```

For Debug, change `Release` to `Debug` and use a separate directory such as `out/build/manual-ninja-msvc-debug`. The preset and direct CLI workflows are equivalent; presets simply keep the default configuration choices in the repository.

On Linux, install GLFW, Assimp, GLM, and nlohmann/json from the system package manager
and use the GCC or Clang presets (`ninja-gcc-debug`, `ninja-clang-debug`, and their Release variants):

```bash
sudo apt install build-essential clang ninja-build cmake libglfw3-dev libassimp-dev libglm-dev nlohmann-json3-dev libgl-dev
cmake --preset ninja-gcc-debug
cmake --build --preset ninja-gcc-debug
./out/build/ninja-gcc-debug/bin/App
```

The Engine can also be consumed by other CMake projects (e.g., as a Git submodule)
with `add_subdirectory()` and the `Engine::Core` target; see [Using the Engine from
Another CMake Project](docs/build_instructions.md#using-the-engine-from-another-cmake-project).

---

## Usage

- **Camera** - Drag with the right mouse button to orbit around the selected object (or the origin), drag with the middle button to pan (the point under the mouse follows it), and scroll to move towards or away from what is under the mouse.
- **Select** - Left-click on any renderable object to select it (outline appears). Double-click to select the parent group.
- **GUI Panels** - The panels live in two side bars: the left one holds the *Scene Graph* and *Assets* panels, and the right one the *Properties* and *Debug* panels. Drag the inner edge of a bar to change its width, and the gap between two panels to share the height between them. Each panel can be closed (the others of its bar take its place, and a bar without panels disappears); the *View* menu of the menu bar shows or hides each of them and resets the layout. The scene is drawn in the area between the bars, which no panel covers, and clicks, drags, and the wheel act on the scene only there. The *Material Editor* is a floating window (*View* menu, a double click on a material, or the *Edit* button of the material section of a model).
  - *Scene Graph* - drag nodes to reparent; drop on the bottom area to make the node a root.
  - *Properties* - modify transforms, light parameters, etc. The *Material* section of a model shows the material that draws it, with a preview (a sphere drawn with it and with what the model changes of it, which follows a value while it is dragged), assigns another one or removes it (*Clear*), opens it in the Material Editor (*Edit*), and changes any parameter of its shader for that model alone (the color and the opacity first), with each override marked and reset on its own unless the material blocks it.
  - *Assets* - see the folders and assets as a grid of icons (with a slider for their size; the whole name and the type appear next to the cursor) or as a list, with a preview of each material in place of its icon, which changes with the material while it is edited, select them (click, Ctrl-click, Shift-click), enter folders with a double click, and use the toolbar or the right-click menu to create folders and materials, import models, skyboxes (an `.hdr` image, or six cubemap images), and textures into the current folder, duplicate, rename, or delete them (a double click on a material opens the Material Editor), and drag them onto a folder to move them; their attributes appear in *Properties*. Drag a model, a shape, or a light onto the scene to place it where the cursor is (on the surface under the cursor, or on the ground plane y = 0; a point light or a spotlight 2 m above that point, a directional light resting there with its gizmo) and select it, or a skybox (an `.hdr` image or a cubemap folder) to use it as the skybox; drag a material onto a model of the scene (the model under the cursor is framed) or onto its entry in the *Scene Graph* to give it the material. The text next to the cursor says what the drop does, or why it is refused.
  - *Debug* - switch visualisation modes and reset GUI layout.

---

## Screenshots

| Feature | Example Screenshot |
| ------- | ------------------ |
| **Editor** | <div style="display:flex; justify-content:center; align-items:center; flex-wrap:wrap; gap:20px;"> <img src="docs/images/gallery/editor_example_scene.png" alt="editor_example_scene" title="The editor with the example scene" style="height:400px; width:auto;" /> </div> <i>The editor with the example scene (the default): the Scene Graph and Assets windows on the left, Properties and Debug on the right, and the scene between them.</i> |
| **Workshop Scene** | <div style="display:flex; justify-content:center; align-items:center; flex-wrap:wrap; gap:20px;"> <img src="docs/images/gallery/editor_workshop_scene.png" alt="editor_workshop_scene" title="The workshop scene" style="height:400px; width:auto;" /> </div> <i>The workshop scene (<code>--scene workshop</code>): imported models, a mirror, a glass jar and a plastic curtain, and a desk lamp that carries its spotlight.</i> |
| **Selection and Materials** | <div style="display:flex; justify-content:center; align-items:center; flex-wrap:wrap; gap:20px;"> <img src="docs/images/gallery/selection_and_material.png" alt="selection_and_material" title="The teapot selected, with its outline and the Material section of the Properties window" style="height:400px; width:auto;" /> </div> <i>A model selected with a click: its outline, and the Material section of the Properties window.</i> |
| **Assets** | <div style="display:flex; justify-content:center; align-items:center; flex-wrap:wrap; gap:20px;"> <img src="docs/images/gallery/assets_window_materials.png" alt="assets_window_materials" title="The materials folder in the ASSETS window" style="height:300px; width:auto;" /> </div> <i>The materials folder of the ASSETS window, as a grid of icons.</i> |
| **Blending & Transparency** | <div style="display:flex; justify-content:center; align-items:center; flex-wrap:wrap; gap:20px;"> <img src="docs/images/gallery/transparency.png" alt="transparency" title="Transparent panes and a glass sphere in the example scene" style="height:300px; width:auto;" /> </div> <i>Transparent panes and a glass sphere, drawn back to front after the opaque objects.</i> |
| **Reflection & Refraction** | <div style="display:flex; justify-content:center; align-items:center; flex-wrap:wrap; gap:20px;"> <img src="docs/images/gallery/reflection.png" alt="reflection" title="A reflective plane under a teapot (reflective-1)" style="height:300px; width:auto;" /> <img src="docs/images/gallery/refraction.png" alt="refraction" title="A refractive plane before a teapot (refractive-1)" style="height:300px; width:auto;" /> </div> <i>A reflective plane (<code>--scene reflective-1</code>) and a refractive one (<code>--scene refractive-1</code>), each sampling a dynamic environment map.</i> |

The captures are taken on a virtual display with Mesa's software renderer (the frame rate in the Debug window is that renderer's). Older captures of the rendering features are in the subfolder [Images](docs/images/).

---

## Current Status

This engine is a **beta prototype** (v0.10.0) - functional and usable, but not production-ready. Known limitations include:

- No normal mapping or physically based materials yet, and only the directional lights cast shadows.
- Transparent objects become expensive (>500 objects).
- Dynamic environment maps are computationally heavy (>10 reflective objects).
- Materials can be created, edited, saved, and overridden for each object from the editor, but their shader cannot be changed.
- Scenes are built by code: the editor cannot save or open a scene.
- Limited animation and material import from Assimp.

See the full [Limitations and Known Issues](docs/limitations.md) document for a comprehensive list, and the [Changelog](CHANGELOG.md) for the changes of each version.

---

## Future Roadmap

The planned releases (deferred shading and shadows, normal mapping and PBR, order-independent transparency and particles, editor improvements) and longer-term features are outlined in the [Future Work](docs/future_work.md) document. The development and release process is described in the [Development Workflow](docs/development_workflow.md) document.

---

## License

This project is distributed under the **MIT License**. See the [LICENSE](LICENSE) file for details. All images and documentation are likewise covered by the MIT License.

## Credits

The third-party libraries (GLFW, GLM, Assimp, Dear ImGui, and the others) and the resources that are part of the project are credited, with their authors, sources, and licenses, in [docs/sources.md](docs/sources.md). They keep their own licenses: the MIT License of the project does not apply to them. The libraries and their versions are also listed in [Dependencies](#dependencies).
