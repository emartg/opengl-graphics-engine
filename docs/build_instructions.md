
# Build Instructions

This document provides detailed steps to compile and run the OpenGL Graphics Engine.

## Prerequisites

- **Operating System:** Windows (tested on Windows 11) or Linux (tested on Ubuntu 26.04). macOS is not supported, since it only provides OpenGL up to 4.1.
- **GPU and drivers:** OpenGL 4.5 core profile support (any NVIDIA, AMD, or Intel GPU with current drivers on Windows or Linux, or a recent Mesa on Linux, including the `llvmpipe` software renderer).
- **Compiler:** a C++23 compiler: MSVC from Visual Studio, or GCC from a MinGW installation on Windows; GCC or Clang on Linux. The CI builds and tests with MSVC 14.51 (Visual Studio 2026), MinGW GCC 15.2, GCC 13.3, and Clang 18.1; older versions are not tested.
- **CMake:** ≥ 3.26 (the presets in `CMakePresets.json` need no more). The CI configures and tests with CMake 3.26.4, the minimum.
- **vcpkg (Windows):** A Git clone of [vcpkg](https://github.com/microsoft/vcpkg), used by the Windows presets to build the dependencies.
- **VS Code extensions:** CMake Tools and C/C++.
- **Git:** To clone the repository (optional if you download the source).

## Dependency Resolution

The engine depends on GLFW, GLM, Assimp, and nlohmann/json, which are located with CMake's `find_package` through the CMake packages they install. OpenGL (GLAD), `stb_image`, ImGui, and ImGuiFileDialog are part of the source tree (in `external/include` and `core/`): GLAD is generated, and the others are included as sources.

The libraries are provided by:

- **Windows (every preset):** vcpkg. The dependencies are declared in the `vcpkg.json` manifest (vcpkg manifest mode), so vcpkg builds and installs them into the build directory during the first configuration, for the preset's triplet: `x64-windows` with MSVC, and `x64-mingw-dynamic` with MinGW. The manifest's `builtin-baseline` pins the versions of the packages, so every machine and the CI use the same ones. vcpkg is a package manager and CMake toolchain integration; it is not a compiler.
- **Linux:** the system packages (see [Linux with GCC or Clang](#linux-with-gcc-or-clang)).

Clone and bootstrap vcpkg once (any location works):

```powershell
git clone https://github.com/microsoft/vcpkg.git C:\path\to\vcpkg
C:\path\to\vcpkg\bootstrap-vcpkg.bat -disableMetrics
```

The vcpkg clone must contain the `builtin-baseline` commit of `vcpkg.json`. If CMake reports that the baseline cannot be found, update the clone with `git -C $env:VCPKG_ROOT pull` and run `bootstrap-vcpkg.bat` again.

The repository does not contain machine-specific compiler or vcpkg paths. Configure the paths as user environment variables, replacing the examples with the locations on your machine (`MINGW_ROOT` is only needed for the MinGW presets):

```powershell
[Environment]::SetEnvironmentVariable("VCPKG_ROOT", "C:\path\to\vcpkg", "User")
[Environment]::SetEnvironmentVariable("MINGW_ROOT", "C:\path\to\mingw64", "User")
```

Restart VS Code after changing persistent environment variables. Verify the values in a new, ordinary PowerShell terminal:

```powershell
$env:VCPKG_ROOT
$env:MINGW_ROOT
Test-Path "$env:VCPKG_ROOT\scripts\buildsystems\vcpkg.cmake"
```

The first configuration of each triplet builds GLFW, Assimp, and their dependencies from source, in Debug and Release, which can take 10 to 30 minutes. vcpkg stores the built packages in its binary cache (by default in `%LOCALAPPDATA%\vcpkg\archives`), so later configurations, including those of new build directories and of other presets with the same triplet, restore them in seconds. With MSVC, vcpkg also copies the required DLLs beside each executable after it is built; with MinGW, the Engine's build does it (see `engine_stage_runtime_dependencies` in [Using the Engine from Another CMake Project](#using-the-engine-from-another-cmake-project)).

The presets pass the folder `cmake/vcpkg_triplets` to vcpkg (`VCPKG_OVERLAY_TRIPLETS`). It has the triplet `x64-mingw-dynamic` of vcpkg with one change: the `PATH` reaches the build of the packages but is not part of their hash (ABI). With the triplet of vcpkg, any difference in the `PATH` (another terminal, VS Code started from another shell, a runner of the CI) changes the hash of every MinGW package, so vcpkg builds them all again instead of restoring them from its binary cache. The first configuration after this change builds the packages once more, and later ones restore them. The CI uses the triplets of `cmake/vcpkg_triplets_ci`, which also leave the compiler out of the hash (see [Continuous Integration](#continuous-integration)).

The commands that use Ninja with MSVC must run in a Visual Studio Developer PowerShell, which adds `cl.exe`, the Windows SDK, and the MSVC libraries to the environment of the current terminal. Do not count on VS Code to provide it: its integrated terminal does not, and its CMake panel may not either (see [Building with VS Code](#building-with-vs-code)). The Developer PowerShell shortcut of the Start menu targets x86 by default, so enter an x64 one from any PowerShell (including VS Code's terminal) instead:

```powershell
# Enter the x64 developer environment of the latest Visual Studio, keeping the current directory
$vsPath = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath
Import-Module "$vsPath\Common7\Tools\Microsoft.VisualStudio.DevShell.dll"
Enter-VsDevShell -VsInstallPath $vsPath -SkipAutomaticLocation -DevCmdArguments "-arch=x64 -host_arch=x64"

# The developer environment may set VCPKG_ROOT to the vcpkg instance of Visual Studio: restore your own
$env:VCPKG_ROOT = [Environment]::GetEnvironmentVariable("VCPKG_ROOT", "User")
```

The environment only applies to the current terminal, so repeat these commands in every new terminal (`Get-Command cl` shows whether it is active). The Visual Studio generators locate MSVC by themselves, so they do not need it.

**An environment change lasts until the terminal is closed.** Entering the developer shell, putting MinGW on the `PATH`, or setting `VCPKG_ROOT` changes the environment of the whole terminal, also when the commands run inside a script block (`{ ... }`). A later configuration with another compiler then finds the wrong tools (for example MinGW's linker in an MSVC build folder, see [Troubleshooting](#troubleshooting)). Use one terminal for each compiler, and open a new terminal before building with another one. `Get-Command cl, g++ -ErrorAction SilentlyContinue` shows which compilers the current terminal finds.

CMake only reads the toolchain file when a build directory is configured for the first time. Build directories configured before the presets used vcpkg (or without `VCPKG_ROOT`) must be reconfigured from scratch: run **CMake: Delete Cache and Reconfigure** in VS Code, or `cmake --fresh --preset <preset>`, or delete the build directory.

## Build directories and generators

Each CMake build directory belongs to exactly one generator/toolchain/configuration combination. The default presets use Ninja with MSVC:

- Debug: `out/build/ninja-msvc-debug`
- Release: `out/build/ninja-msvc-release`

The generator is part of the directory name because CMake does not allow a build tree to change generators after configuration. A Visual Studio generator, Makefiles, or another toolchain must use a different directory, for example `out/build/vs2022-msvc-debug` or `out/build/mingw-gcc-vcpkg-debug`.

`out/install/<configuration>` is an optional installation prefix. It is populated only by `cmake --install` and is separate from the build tree; normal compilation does not require it. The `.vs` folder contains Visual Studio's local metadata and can remain in place.

## Building with VS Code

The repository contains CMake presets for the supported Windows workflow: MSVC x64 with Ninja or with the Visual Studio generators, and MinGW, with the dependencies built by vcpkg (see [Dependency Resolution](#dependency-resolution)). VS Code, Visual Studio, and a terminal use the same build directories (one per preset), so do not configure or build the same preset from two of them at the same time.

**Which presets work in VS Code:** the Visual Studio presets (`vs2022-msvc-*` and `vs2026-msvc-*`) and the MinGW presets (`mingw-gcc-vcpkg-*`, with `MINGW_ROOT` set) work in any VS Code window, since the Visual Studio generator finds MSVC by itself and the MinGW presets find GCC through `MINGW_ROOT`. The Ninja presets with MSVC (`ninja-msvc-*`) need the developer environment, which VS Code does not always provide: if their configuration reports that `cl` is not found, use a Visual Studio preset in VS Code, or close every VS Code window and start VS Code from an x64 developer PowerShell (`code .` in the repository root, after the commands of [Dependency Resolution](#dependency-resolution)), so that it inherits the environment.

**Turn off the configuration on open:** add `"cmake.configureOnOpen": false` to the workspace settings (`.vscode/settings.json`). Otherwise CMake Tools configures the selected preset when the folder opens, possibly in an environment without its compiler, and the build directory keeps the tools it found (see [Troubleshooting](#troubleshooting)). Configure explicitly instead, after choosing the preset.

1. Install the **CMake Tools** and **C/C++** extensions.
2. Open the repository root in VS Code.
3. Open the Command Palette with `Ctrl+Shift+P` and run **CMake: Select Configure Preset**.
4. Select the desired preset: Visual Studio 2022/2026, MinGW Makefiles with GCC and vcpkg, or Ninja/MSVC (see above). Each preset names its generator, compiler, dependency provider, and configuration.
5. Run **CMake: Configure** (also after changing presets or clearing a cache).
6. Run **CMake: Set Build Target** and select `App`.
7. Run **CMake: Build**. This builds `GLAD`, `STB_IMAGE`, `Core`, and `App`.
8. For Debug, open **Run and Debug**, select `Debug App (CMake)`, and press `F5`. For Release, use **CMake: Build** and launch the resulting executable from its `bin` directory.

The generated executable is `out/build/<preset>/bin/App.exe` (for example `out/build/ninja-msvc-debug/bin/App.exe`; the Visual Studio presets add a `Debug` or `Release` folder, for example `out/build/vs2026-msvc-debug/bin/Debug/App.exe`).

Use **CMake: Delete Cache and Reconfigure** if changing generators, compilers, or dependency locations. Do not use the generated active-file compiler tasks; they compile only one source file and do not link the project.

From a Visual Studio Developer PowerShell, the equivalent commands are:

```powershell
# Use your own vcpkg clone (the Developer PowerShell may point VCPKG_ROOT to the one of Visual Studio)
$env:VCPKG_ROOT = [Environment]::GetEnvironmentVariable("VCPKG_ROOT", "User")

# Configure and build in a fresh preset-specific directory
cmake --preset ninja-msvc-debug
cmake --build --preset ninja-msvc-debug

# Run (the working directory does not matter)
out\build\ninja-msvc-debug\bin\App.exe
```

The VS Code launch configuration uses the CMake-selected target and sets the working directory to the generated `bin` directory.

## Resources and Assets Location

The engine locates two directories at runtime, so the executable can be launched from any working directory: `resources` (the shaders and the fonts) and `assets` (the materials, the models, and the skyboxes, and in the future the textures and other files that users organize). For each one, the first existing location is used, in this order (shown for `resources`, with `Core::set_assets_dir()`, `assets`, and `<prefix>/share/EngineProject/assets` for `assets`):

1. The directory set explicitly with `Core::set_resources_dir()` before `Core::init()`.
2. `resources` beside the executable (e.g., a packaged build).
3. The installation layout: `<prefix>/share/EngineProject/resources`, next to `<prefix>/bin`, as created by `cmake --install`.
4. `resources` in the current working directory.
5. The `resources` directory of the source tree, whose absolute path is embedded at build time.

Resources and assets are not copied into the build tree, so development builds use the source tree directly: changes to shaders, materials, or other files take effect the next time the application runs, without rebuilding (a material saved from the Material Editor is written to the `assets/materials` directory of the source tree). The resolved directories are printed at startup (`Using the resources directory: ...` and `Using the assets directory: ...`).

**A development build changes the files of your source tree.** What the App creates, imports, duplicates, renames, moves, or deletes in its ASSETS window, and what its Material Editor saves, is written to the `assets` directory that it uses, which in a development build is the one of the source tree: the changes then show in `git status`, and a later `git add -A` includes them. To try these things safely, give the App a copy of the assets with `--assets-dir` (see [Command-Line Options and Tests](#command-line-options-and-tests)). An App started without the option, from a terminal or an IDE, uses the originals; the ASSETS window shows the directory that it works on, and the App prints it at startup.

On Windows (PowerShell), from the repository folder, with the executable of your preset:

```powershell
Remove-Item -Recurse -Force "$env:TEMP\engine_assets_copy" -ErrorAction SilentlyContinue
Copy-Item -Recurse assets "$env:TEMP\engine_assets_copy"
out\build\ninja-msvc-debug\bin\App.exe --assets-dir "$env:TEMP\engine_assets_copy"
```

On Linux:

```bash
rm -rf /tmp/engine_assets_copy
cp -r assets /tmp/engine_assets_copy
./out/build/ninja-gcc-debug/bin/App --assets-dir /tmp/engine_assets_copy
```

The first command of each block removes an earlier copy: copying onto a folder that exists would put the new copy inside it.

Build directories created before this behavior may still contain an old `bin/resources` copy, which takes precedence. Delete it (or the whole build directory) so the source tree is used.

## Building with Visual Studio

1. **Clone or download** the source code.

2. **Open the root folder** in Visual Studio. Visual Studio will automatically detect the CMake project.

3. **Configure CMake**:
   - VS will run CMake configuration automatically.
   - You can manually trigger it via `Project > Configure Cache`.
   - Select `Ninja MSVC x64 + vcpkg Debug` or `Ninja MSVC x64 + vcpkg Release` in the CMake configuration dropdown.
   - Visual Studio can use the same Ninja configurations as VS Code because the generator is independent of the IDE.

4. **Build**:
   - Build the entire solution: `Build > Build All`.
   - Alternatively, build only the `App` target.

5. **Run**:
   - Set `App.exe` as the startup item (if not already).
   - Press `F5` (Debug) or `Ctrl+F5` (Run without debugging).

Visual Studio reads these configurations from `CMakePresets.json`, as VS Code does. Do not configure or build in VS Code at the same time, because both IDEs share the same generated CMake files.

## MinGW with GCC and vcpkg

The supported MinGW workflow uses the `MinGW Makefiles` generator, GCC, and vcpkg. The preset name follows that combination: `mingw-gcc-vcpkg-debug` or `mingw-gcc-vcpkg-release`.

Some MinGW distributions include their own `cmake.exe`, built without a certificate bundle, so once MinGW's `bin` folder is first in the `PATH`, a plain `cmake` may be that one, and a new build directory fails to download GoogleTest (see [Troubleshooting](#troubleshooting)). Run CMake and CTest by their full paths instead (the folder below is the default of the CMake installer; `Get-Command cmake -All` lists the CMakes of the `PATH`):

```powershell
# Make GCC discoverable in this terminal, and use your own vcpkg clone
$env:Path = "$env:MINGW_ROOT\bin;$env:Path"
$env:VCPKG_ROOT = [Environment]::GetEnvironmentVariable("VCPKG_ROOT", "User")

# CMake and CTest of the CMake installer, not the ones of MinGW
$cmake = "$env:ProgramFiles\CMake\bin\cmake.exe"
$ctest = "$env:ProgramFiles\CMake\bin\ctest.exe"

# Configure and build Debug
& $cmake --fresh --preset mingw-gcc-vcpkg-debug
& $cmake --build --preset mingw-gcc-vcpkg-debug --parallel
```

```powershell
# Optional: use the release preset for Release builds
& $cmake --fresh --preset mingw-gcc-vcpkg-release
& $cmake --build --preset mingw-gcc-vcpkg-release --parallel
```

MinGW must stay in the `PATH` to run the App and the tests, since they load its runtime DLLs. Build with another compiler in a new terminal.

The preset expands `$env{VCPKG_ROOT}` when configuring, so no developer-specific path is committed to the repository. Use `cmake --fresh` after changing compiler or dependency locations because CMake caches the toolchain file. Do not reuse a build directory configured for a different generator or compiler.

## Visual Studio Presets from the Command Line

The Visual Studio presets (`vs2026-msvc-debug`, `vs2026-msvc-release`, `vs2022-msvc-debug`, and `vs2022-msvc-release`) use the Visual Studio generators, which find MSVC by themselves, so they run from an ordinary PowerShell, without the developer environment. They are multi-configuration: the build directory holds the configuration in a subfolder, and CTest needs it with `-C`:

```powershell
$env:VCPKG_ROOT = [Environment]::GetEnvironmentVariable("VCPKG_ROOT", "User")
cmake --preset vs2026-msvc-debug -DENGINE_BUILD_TESTS=ON
cmake --build --preset vs2026-msvc-debug --target App Engine_Unit_Tests
ctest --test-dir out/build/vs2026-msvc-debug -C Debug --output-on-failure --no-tests=error
out\build\vs2026-msvc-debug\bin\Debug\App.exe
```

Use `-C Release` with the Release presets.

## Linux with GCC or Clang

The Linux presets use Ninja and the system packages for GLFW, Assimp, GLM, and nlohmann/json.
On Ubuntu/Debian, install the toolchain and the dependencies with:

```bash
sudo apt install build-essential clang ninja-build cmake libglfw3-dev libassimp-dev libglm-dev nlohmann-json3-dev libgl-dev
```

Then configure, build, and run with the GCC or Clang presets:

```bash
# Configure and build Debug with GCC (use ninja-clang-debug for Clang)
cmake --preset ninja-gcc-debug
cmake --build --preset ninja-gcc-debug

# Run (the working directory does not matter)
./out/build/ninja-gcc-debug/bin/App
```

The Release presets are `ninja-gcc-release` and `ninja-clang-release`. The presets
are only listed on the OS they apply to (Windows presets on Windows, Linux presets on Linux),
so VS Code and `cmake --list-presets` only show usable configurations.

From Windows, the Linux build can be tested through WSL2 (Windows Subsystem for Linux):
install Ubuntu with `wsl --install`, clone the repository inside the WSL file system (e.g., `~/src`),
and follow the steps above. Do not build a Windows checkout through `/mnt/c`: it is slow, and its files have
Windows line endings, which make the unit test that rewrites the materials byte for byte fail. WSLg displays the window on the Windows desktop, and the OpenGL context is
provided by Mesa (hardware-accelerated through the D3D12 backend, or by the `llvmpipe` software renderer).
VS Code can open the WSL folder directly with the **WSL** extension (`code .` from the WSL terminal).
To run the smoke tests in WSL without opening windows on the Windows desktop (where key presses would reach them),
run them on a virtual display, without the variables of WSLg:
`env -u WAYLAND_DISPLAY -u XDG_RUNTIME_DIR xvfb-run -a ctest --test-dir out/build/ninja-gcc-debug -L smoke --output-on-failure --no-tests=error`.

## Using the Engine from Another CMake Project

The Engine can be consumed by another CMake project (e.g., an application that includes this repository as a Git submodule)
through `add_subdirectory()`. In that case, only the `Core` library is built by default (`ENGINE_BUILD_APP` defaults
to `OFF` when the Engine is not the top-level project), and the consumer keeps
its own C++ standard, build type, and output directories.

```cmake
# Consumer CMakeLists.txt
add_subdirectory(Engine) # path to the Engine sources (e.g., a Git submodule)

add_executable(My_App main.cpp)
target_link_libraries(My_App PRIVATE Engine::Core)
```

`Engine::Core` propagates its include directories and dependencies, so the consumer includes the Engine headers relative
to the Engine root:

```cpp
#include "core/Core.h"
#include "core/camera/Camera.h"
```

The Engine root directory is exposed to consumers in the `ENGINE_ROOT_DIR` variable (e.g., to locate the Engine's resources).

Applications that need a window, input, and ImGui link `Engine::Platform` instead (it includes `Engine::Core`), and implement the `Gui_Layer` interface to draw their own ImGui windows:

```cmake
target_link_libraries(My_App PRIVATE Engine::Platform)
```

```cpp
#include "core/Core.h"
#include "platform/renderer/GLFW_Renderer.h"

class My_Gui : public Gui_Layer
{
public:
    void draw() override { /* ImGui::Begin(...); ...; ImGui::End(); */ }
};

int main()
{
    Core* engine = Core::get_instance();
    GLFW_Renderer* renderer = new GLFW_Renderer();
    renderer->set_gui_layer(std::make_unique<My_Gui>());
    engine->set_renderer(renderer);
    if (engine->init())
        engine->run();
    engine->shutdown();
}
```

The Platform library is built by default (`ENGINE_BUILD_PLATFORM`); consumers that only need the Core library can disable it to skip building it and ImGui (GLFW is still located at configuration time).

The consumer must provide the Engine's dependencies (GLFW, GLM, Assimp, and nlohmann/json) as CMake packages. On Linux, the system packages are enough. On Windows, use the vcpkg toolchain, and either declare the dependencies in the consumer's own `vcpkg.json` (recommended, so that the consumer can add its own dependencies) or point vcpkg to the Engine's manifest with `-DVCPKG_MANIFEST_DIR=<engine-root>`:

```json
{
  "name": "my-app",
  "builtin-baseline": "<same baseline as the Engine's vcpkg.json>",
  "dependencies": [ "assimp", "glfw3", "glm", "nlohmann-json" ]
}
```

With MinGW, vcpkg does not copy the DLLs beside the executables, so consumers should call `engine_stage_runtime_dependencies(<target>)` (defined in `cmake/EngineDependencies.cmake`) for each executable, as the App, the unit tests, and the consumer test do. It copies the DLLs installed by vcpkg (Debug or Release ones, depending on the configuration) after each build, and does nothing with MSVC, whose DLLs are copied by vcpkg, or on Linux. One custom target for each output directory does the copying, and the executables of that directory depend on it, so that executables that share a folder never copy the same files at the same time in a parallel build.

On Windows, a program reads and writes the names of folders and files in the code page of the system, which has the letters of a few languages only: a model under a folder with accents cannot be read, and a file with a Greek name in the assets directory ends the program. To accept any letter, an application works in UTF-8, as the App does, with two steps:

```cmake
engine_use_utf8_code_page(MyApp) # a manifest with the code page UTF-8 (it does nothing on the other platforms)
```

```cpp
#include <clocale>

int main(int argc, char** argv)
{
#ifdef _WIN32
    std::setlocale(LC_CTYPE, ".UTF-8"); // before anything else
#endif
    // ...
}
```

Both are needed: the manifest gives the arguments of the command line and the files that are opened in UTF-8, and `std::setlocale` does the same for the functions of the C library that convert characters, which the file dialog uses. Do not use only `std::setlocale`: a path with accents of the command line would no longer be found. It needs Windows 10 version 1903 or later; an older Windows ignores the manifest. The Engine does not do it by itself, because it changes the text of the whole program. An application that cannot have the manifest can use only `std::setlocale` if it reads its arguments again with `GetCommandLineW` and converts them to UTF-8.

## Building with CMake Presets from the Command Line

The preset workflow can also be run entirely from a Visual Studio Developer PowerShell:

```powershell
# Use your own vcpkg clone
$env:VCPKG_ROOT = [Environment]::GetEnvironmentVariable("VCPKG_ROOT", "User")

# Configure with the Ninja/MSVC x64 Debug preset
cmake --preset ninja-msvc-debug

# Build App and its dependencies
cmake --build --preset ninja-msvc-debug

# Run
out/build/ninja-msvc-debug/bin/App.exe
```

For Release builds, use the `ninja-msvc-release` preset.

## Building Directly with CMake

The project also supports the traditional direct CMake workflow. Run these commands from a Visual Studio Developer PowerShell so that `cl.exe`, the Windows SDK, and the MSVC libraries are available:

```powershell
# Configure a fresh MSVC x64 Release build with Ninja and the dependencies built by vcpkg
cmake -S . -B out/build/manual-ninja-msvc-release -G Ninja `
   -DCMAKE_BUILD_TYPE=Release `
   -DCMAKE_C_COMPILER=cl `
   -DCMAKE_CXX_COMPILER=cl `
   -DCMAKE_TOOLCHAIN_FILE="$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" `
   -DVCPKG_TARGET_TRIPLET=x64-windows

# Build App and its dependencies
cmake --build out/build/manual-ninja-msvc-release --parallel

# Run from the generated bin directory
out\build\manual-ninja-msvc-release\bin\App.exe
```

For a Debug build, replace `Release` with `Debug` and use a separate directory, for example `out/build/manual-ninja-msvc-debug`. With Ninja, `--config Release` is optional because Ninja is a single-configuration generator; `CMAKE_BUILD_TYPE` selects the configuration during configure.

Do not reuse a build directory previously configured with MinGW, Visual Studio, or another generator. Use a new directory or remove the old CMake cache first.

## Command-Line Options and Tests

The App accepts the following command-line options:

- `--scene NAME` (or `--scene=NAME`): load the scene with the given name (`example` by default). The scenes are registered in `app/scenes/Scenes.cpp`: the example scene (which has a mirror and a glass that capture their surroundings), the workshop scene, and the stress scene, to measure the performance.
- `--objects N`, `--surface NAME`, `--lights N`, and `--seed N` (or with `=`): the options of the stress scene, a cloud of randomly placed cubes, all of them in view (e.g., `--scene stress --objects 5000 --lights 64 --seed 1`). The other scenes ignore them, with a warning.
  - `--objects`: how many cubes (1000 by default, or 25 if they are mirrors).
  - `--surface`: `opaque` (by default), `transparent`, or `mirror`. Every mirror captures the scene around it in each frame, so the time of a frame grows with the square of their number: 100 mirrors are very slow.
  - `--lights`: how many point lights, besides the directional light of the scene (none by default).
  - `--seed`: a number from 0 to 4294967295 that gives the same scene each time, with the same build of the App (the random numbers of the standard library differ among compilers). Without it, every run has a different scene, and its seed is printed in the console.
- `--render-path NAME` (or `--render-path=NAME`): draw the opaque objects with deferred shading (`deferred`, the default) or forward (`forward`). The Debug window changes it while the App runs, as it does the shadows.
- `--shadows on|off` (or `--shadows=off`): whether the directional lights cast shadows (`on` by default).
- `--window-size WIDTHxHEIGHT` (or `--window-size=1920x1080`): the size of the window, in pixels (1600x1000 by default). The system can give the window another size (a window with its title bar does not fit in a desktop of the same size, for example): the App draws with the size that the window has, and a warning in the console says it.
- `--no-gui`: draw no windows of the editor, so that the scene fills the window. The camera moves with the mouse as always. With `--window-size`, the image of the scene has exactly that size.
- `--assets-dir PATH` (or `--assets-dir=PATH`): use the assets in `PATH` instead of the assets directory that the engine finds. It must be an existing directory (otherwise the App fails before starting). It is useful to try the ASSETS window and the Material Editor, which change files, on a copy of the assets: without the option, a development build changes the files of the source tree (see [Resources and Assets Location](#resources-and-assets-location)).
- `--list-scenes`: print the available scenes, with their descriptions, and exit.
- `--frames N` (or `--frames=N`): render `N` frames and exit. The main loop does not wait for user input in this mode, so it can run unattended.
- `--measure FILE` (or `--measure=FILE`): measure the time of the `N` frames of `--frames N`, which it needs, write them to `FILE` (which is replaced), and exit. The vertical synchronization is turned off, so that a frame does not wait for the monitor. See [Measuring the Frames](#measuring-the-frames).
- `--warm-up SECONDS` (or `--warm-up=SECONDS`): how long the scene is drawn before the frames are measured, from 0 to 3600 seconds (3 by default). Only with `--measure`.
- `-h`, `--help`: print the usage and exit.

In VS Code, the arguments can be set in the `args` of the launch configuration; in Visual Studio, in the debug settings of the `App` target (**Debug** > **Debug and Launch Settings for App**, `"args"`).

### Measuring the Frames

A measurement draws a scene without waiting for user input, and writes the time of each frame. Use a Release build, and the options that fix what is drawn, so that it can be repeated:

```bash
App --scene stress --objects 5000 --seed 1 --no-gui --window-size 1920x1080 --frames 500 --measure frames.csv
```

The file has lines that start with `#` (the version and the build of the engine, the OpenGL driver and the graphics card, the sizes, the options, and how many objects the last frame had), a line with the names of the columns, and a line for each frame, with its times in milliseconds:

- `total_ms`: from the start of the frame to its end, with the swap of the buffers. 1000 divided by it gives the frames per second.
- `cpu_ms`: what the processor takes to prepare the frame, without the swap, which can wait for the graphics card.
- `gpu_ms`: from the first pass to the last command of the frame in the graphics card. When the card is faster than the processor, it includes the time in which the card waits for more work.
- `gpu_<pass>_ms`: the part of each pass, empty for a pass that the frame does not have. The card can start a pass before it ends the one before, so the division among passes is approximate.

The console shows the median of the frames. The warm-up gives the graphics card time to reach its speed, which is low while it is idle. The App exits with an error code, and `FILE` stays empty, if the window does not have the size of `--window-size`, if its size changes, or if it is closed before the last frame. A driver that is set to force the vertical synchronization, or a limit of frames per second, still changes `total_ms`.

An application can measure its own frames with `Renderer::get_frame_timer()`.

### Tests

With the `ENGINE_BUILD_TESTS` option enabled, the build registers two kinds of tests in CTest:

- **Unit tests** (label `unit`): the `Engine_Unit_Tests` executable, written with [GoogleTest](https://github.com/google/googletest), tests the Core classes that do not require an OpenGL context (e.g., `String_Utils`, `File_System_Utils`, and `Random`), so they run on any machine. GoogleTest is taken from an installed package if one is found (e.g., `libgtest-dev` on Linux), and is otherwise downloaded (pinned version and hash) during the configuration.
- **Smoke tests** (label `smoke`): run `App --frames 120` (the example scene) and a few frames of the workshop scene and of the stress scene (with 10 objects of each surface, and with 64 lights), and fail if the App exits with an error code (e.g., the OpenGL 4.5 context cannot be created, or a shader fails to compile) or prints any `[ERROR` message. Another test draws the example scene forward, without shadows, in a small window, and without the windows of the editor, and another one measures the frames of the stress scene. Other tests check that an unknown scene name, an unknown surface, a wrong size of the window, and a measurement without a number of frames are rejected, that the App runs with `--assets-dir` set to the engine's assets and to a folder whose name has accents, Greek, and Japanese letters, with a file that has them too, and that a missing assets directory is rejected.

The build presets only build the App, so the unit test executable must be requested explicitly. When it was not built, CTest prints `No tests were found!!!` and still returns 0, so a script that checks the exit code would go on as if the tests had passed: `--no-tests=error` makes CTest fail instead.

```bash
# Configure with tests enabled, build, and run the tests (Linux example)
cmake --preset ninja-gcc-debug -DENGINE_BUILD_TESTS=ON
cmake --build --preset ninja-gcc-debug --target App Engine_Unit_Tests
ctest --test-dir out/build/ninja-gcc-debug --output-on-failure --no-tests=error

# Run only the unit tests, or only the smoke tests
ctest --test-dir out/build/ninja-gcc-debug -L unit --output-on-failure --no-tests=error
ctest --test-dir out/build/ninja-gcc-debug -L smoke --output-on-failure --no-tests=error
```

The unit test executable can also be run directly (e.g., `out/build/ninja-gcc-debug/bin/Engine_Unit_Tests`), which accepts GoogleTest's options, such as `--gtest_filter=StringUtilsTest.*`.

On Windows, use the corresponding preset (e.g., `ninja-msvc-debug`). Visual Studio generators are multi-configuration, so they also need the configuration: `ctest --test-dir out/build/vs2026-msvc-debug -C Debug --output-on-failure --no-tests=error`. With MinGW, run CTest by its full path (see [MinGW with GCC and vcpkg](#mingw-with-gcc-and-vcpkg)), with MinGW in the `PATH`. The smoke tests open a window, so they require a display with OpenGL 4.5 support; on a headless Linux machine they can run in a virtual X server with Mesa's software renderer (e.g., `xvfb-run -a ctest --test-dir out/build/ninja-gcc-debug --output-on-failure`).

## Continuous Integration

Every push to `main` and every pull request runs the GitHub Actions workflow in `.github/workflows/ci.yml` (it can also be started manually from the **Actions** tab). Its jobs run in parallel:

- **Format:** checks the formatting of every C++ source file with clang-format 23.1.1, the version used to format the repository (`clang-format --style=file --dry-run --Werror`), and checks that every console message of `app`, `core`, and `platform` starts with `[TYPE::CLASS_NAME::function_name]` (`python tests/scripts/check_console_tags.py`, which needs only Python and Git and can be run locally).
- **Linux:** configures and builds the `ninja-gcc-debug` and `ninja-clang-release` presets with the system packages, and runs the unit tests and the smoke tests in a virtual X server (Xvfb) with Mesa's `llvmpipe` software renderer (OpenGL 4.5).
- **Consumer test (Linux):** builds and runs `tests/consumer`, a standalone project that consumes the Engine with `add_subdirectory()` and links `Engine::Platform`, and checks that the sample App is not built for consumers.
- **Windows:** configures and builds the `ninja-msvc-debug` (MSVC) and `mingw-gcc-vcpkg-release` (MinGW's GCC) presets with the dependencies of `vcpkg.json`, runs the unit tests, and builds the consumer test. vcpkg is checked out at the manifest's `builtin-baseline`, and the built packages are kept in the GitHub Actions cache, so they are only rebuilt when the manifest or the compiler version changes. The smoke tests do not run on Windows, since the GitHub-hosted Windows runners provide no OpenGL 4.5 driver. The jobs build with the triplets of `cmake/vcpkg_triplets_ci` (the compiler is not part of the hash of the packages, because the runner images change its build without changing its version, and the host tools of vcpkg, which every package depends on, are built with `cl.exe`), the key of the cache has the versions of the compiler, of CMake, and of PowerShell (the hash of every package has them too, so an update of the runner image that changes one of them starts a new cache) and the hash of `vcpkg.json` and of the triplet files, and the summary of each job shows how many packages vcpkg restored, whether the versions of the key are the ones that vcpkg records, and the entries of the hash of `zlib` and `vcpkg-cmake`: if a cache does not restore, the entry that differs between two runs is the cause.

The consumer test can also be run locally. It is a separate CMake project, so the compiler and, on Windows, the vcpkg toolchain and the Engine's manifest must be selected explicitly, as the presets do for the Engine. Each compiler needs its own build directory: delete a directory (or configure it with `cmake --fresh`) before reusing it with another compiler.

On Linux:

```bash
cmake -S tests/consumer -B out/build/consumer-gcc -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build out/build/consumer-gcc
ctest --test-dir out/build/consumer-gcc --output-on-failure
```

On Windows with MSVC and vcpkg, from an ordinary PowerShell with `VCPKG_ROOT` pointing to your vcpkg clone (the Visual Studio generator locates MSVC by itself, so no Developer PowerShell is needed; use `"Visual Studio 17 2022"` for Visual Studio 2022):

```powershell
cmake -S tests/consumer -B out/build/consumer-msvc -G "Visual Studio 18 2026" -A x64 `
  -DCMAKE_TOOLCHAIN_FILE="$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" `
  -DVCPKG_TARGET_TRIPLET=x64-windows -DVCPKG_MANIFEST_DIR="$PWD"
cmake --build out/build/consumer-msvc --config Debug
ctest --test-dir out/build/consumer-msvc -C Debug --output-on-failure
```

On Windows with MinGW and vcpkg, from an ordinary PowerShell (with the same environment as the `mingw-gcc-vcpkg-*` presets, including `$env:MINGW_ROOT\bin` in the `PATH`):

```powershell
cmake -S tests/consumer -B out/build/consumer-mingw -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Debug `
  -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++ `
  -DCMAKE_TOOLCHAIN_FILE="$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" `
  -DVCPKG_TARGET_TRIPLET=x64-mingw-dynamic -DVCPKG_OVERLAY_TRIPLETS="$PWD/cmake/vcpkg_triplets" -DVCPKG_MANIFEST_DIR="$PWD"
cmake --build out/build/consumer-mingw
ctest --test-dir out/build/consumer-mingw --output-on-failure
```

Each job has a time limit (10 minutes for formatting, 30 minutes for Linux builds, and 90 minutes for Windows builds, where vcpkg may build the dependencies from source), so a stalled job fails instead of running for hours.

## Release Packages

The `.github/workflows/release.yml` workflow builds the `ninja-msvc-release` preset and packages the App for Windows: when a release is published on GitHub, it attaches `opengl-graphics-engine-<tag>-windows-x64.zip` to it, and when it is started manually (**Actions** > **Release** > **Run workflow**), it uploads the package as an artifact of the run, to check it before a release. It configures with the triplets of the CI (`cmake/vcpkg_triplets_ci`) and restores the cache that the MSVC job of the CI saved on `main`, so vcpkg builds the dependencies again only when there is no cache for the versions of the runner image.

The package is the installation of the `App` component, which contains the App, its DLLs (including the MSVC runtime, so the Visual C++ Redistributable is not required), and the resources and assets, but not the Core and Platform libraries. The same package can be created locally from a Release build:

```powershell
cmake --install out/build/ninja-msvc-release --component App --prefix out/package/opengl-graphics-engine
```

The App is then run from `out/package/opengl-graphics-engine/bin`, and uses the resources and assets of `share/EngineProject/resources` and `share/EngineProject/assets`.

## Clean Build

To clean all generated files:

```bash
cmake --build out/build/ninja-msvc-debug --target clean
```

To delete the entire build directory (nuclear option):

```powershell
# Remove all generated CMake output, including Debug, Release, and manual builds
Remove-Item -Recurse -Force out\build
```

## Troubleshooting

- **`Restored 0 package(s)`: the first configure builds every package:** The first configuration of a preset builds the dependencies (10 to 30 minutes); later ones restore them from vcpkg's binary cache. If a later configuration says `Restored 0 package(s)` and builds everything again, the hash of the packages changed. With MinGW, the usual cause was the `PATH`, which vcpkg's triplet puts in the hash; the presets now use `cmake/vcpkg_triplets`, which leaves it out (the first configuration after updating builds the packages once more). A compiler upgrade also builds them again, on purpose. To find another cause, configure twice with `-DVCPKG_INSTALL_OPTIONS=--debug`, copy the lines between `<abientries for zlib:` and `</abientries>` of each run, and compare them: the entry that differs is what changed.
- **`Restored 0 package(s)` after a runner image update: the cache of the CI does not restore:** The hash of every package has the versions of CMake and PowerShell that vcpkg finds (the entries `cmake|<version>` and `powershell|<version>` in the lines between `<abientries for zlib:` and `</abientries>`), and on GitHub they are the ones of the runner image. The key of the cache has them too (`cmake-<version>-pwsh-<version>`), so the first run after an image update that changes one of them is cold on purpose (about 14 minutes with MinGW and 10 with MSVC), saves a new cache, and the next runs restore it. If the runs stay cold, read the summary of the Windows jobs: it says how many packages were restored and whether the versions of the key are the ones that vcpkg records; if they are not, or all the entries of two runs are equal, compare the full entries of `zlib` of both runs. As a last resort, delete the entries named `vcpkg-...` in **Actions**, **Caches** on GitHub and run the jobs again.
- **vcpkg waits for a filesystem lock, or the installed folder is inconsistent:** Two vcpkg runs on the same vcpkg folder (a configuration, a build, or `vcpkg install`, from two terminals, VS Code, or another project that uses the same clone) wait for each other's lock: the second one prints `waiting to take filesystem lock on ...\buildtrees\vcpkg-running.lock` until the first one finishes, and then goes on by itself. Wait for it, or stop the other run if it is not needed; `Get-CimInstance Win32_Process | Where-Object Name -match 'vcpkg|cmake' | Select-Object ProcessId, Name, CommandLine` shows which one is running. Never delete the lock file while vcpkg runs. A run that was interrupted can leave the installed folder of the build inconsistent (packages missing or half installed): delete `out\build\<preset>\vcpkg_installed` and configure again; the packages come back from the binary cache.
- **A build folder holds the tools of another compiler:** CMake keeps the tools that it found at the first configuration of a build folder in its `CMakeCache.txt`, and a later configuration in another environment does not replace them. This also happens with a preset's own build folder: a `ninja-msvc-*` folder configured first without the developer environment (for example by VS Code when it opened the folder, or in a terminal where MinGW was in the `PATH`) caches MinGW's `ld.exe` and `ar.exe`, and later fails with `ld.exe: unrecognised emulation mode` even in a developer shell, or the compiler identification fails with `cl ... no such file or directory`. `Select-String -Path out\build\<preset>\CMakeCache.txt -Pattern '^CMAKE_LINKER|^CMAKE_AR|^CMAKE_CXX_COMPILER:'` shows them. Configure the folder again from scratch in the right environment with `--fresh` (or delete it), and turn off the configuration on open of VS Code (see [Building with VS Code](#building-with-vs-code)).
- **`cl` is not found:** The Ninja presets with MSVC (`ninja-msvc-debug` and `ninja-msvc-release`) need a Visual Studio developer shell: `cl` is not in the `PATH` of a plain PowerShell, nor in VS Code's integrated terminal, and VS Code's CMake panel may not provide it either. The Visual Studio presets (`vs2022-msvc-*` and `vs2026-msvc-*`) do not need it. Delete the build folder that the failed configuration left (or use `--fresh`), enter an x64 developer shell with the commands of [Dependency Resolution](#dependency-resolution), restore `VCPKG_ROOT` as they show (see the next entry), and check the compiler with `Get-Command cl` before configuring. In VS Code, use a Visual Studio preset, or start VS Code from the developer shell (see [Building with VS Code](#building-with-vs-code)).
- **`VCPKG_ROOT` points to Visual Studio's own vcpkg:** The Visual Studio developer shell sets `VCPKG_ROOT` to the vcpkg that comes with Visual Studio, which failed to build the packages. Use your own clone of vcpkg (one that contains the `builtin-baseline` commit of `vcpkg.json`): set `VCPKG_ROOT` as a user environment variable, and in a developer shell restore it after entering the shell (`$env:VCPKG_ROOT = [Environment]::GetEnvironmentVariable("VCPKG_ROOT", "User")`). Check it with `$env:VCPKG_ROOT` before configuring.
- **The tools that the summary shows locally can differ from the ones of the runner:** The summary of the Windows jobs of the CI (the line `Tool versions of the key`), and the debug output of vcpkg (`-DVCPKG_INSTALL_OPTIONS=--debug`), list `cmake|<version>` and `powershell|<version>` among the entries of the hash of every package. vcpkg uses the CMake and the PowerShell of the `PATH` only when they are at least the versions that its own tool list pins (`scripts\vcpkg-tools.json` in the vcpkg clone), and downloads the pinned ones otherwise, so the versions in a log of this PC can differ from the versions in the summary of the runner, and so can the hashes. Compare logs of the same machine: if the versions differ between two runs on the same machine, the `PATH` changed (another CMake or PowerShell comes first), and the packages are built again.
- **The configuration fails downloading GoogleTest with `SSL peer certificate or SSH remote key was not OK`:** With the tests on (`-DENGINE_BUILD_TESTS=ON`) and `$env:MINGW_ROOT\bin` first in the `PATH`, a plain `cmake` can be the one that some MinGW distributions include. It is built with GnuTLS and has no certificate bundle (`no trust anchors configured` in the log), so it cannot verify github.com when it downloads GoogleTest (status 60). `Get-Command cmake -All` lists the CMakes of the `PATH`: run the one of Kitware (for example `C:\Program Files\CMake\bin\cmake.exe`, which uses the certificates of Windows), or put its folder before the one of MinGW. Do not set `CMAKE_TLS_VERIFY=0`, which turns the verification off.
- **VS Code and a terminal configure the same build folder, and the cache is cleared:** CMake Tools passes the compiler with its full path, while a terminal configuration passes `cl`, so CMake sees another compiler and clears the cache of the build folder, in the environment of whoever configured last. Use one of them for each build folder at a time; for a configuration from a terminal next to VS Code, use another build folder (`cmake --preset <preset> -B out/build/<another name>`).
- **CTest prints `No tests were found!!!`:** The tests were not built: configure with `-DENGINE_BUILD_TESTS=ON` and build `--target App Engine_Unit_Tests` (the build presets only build the App). CTest still returns 0 in that case, so add `--no-tests=error` to make it fail.
- **A unit test fails with `Permission denied` on Windows:** The tests of the asset registry (`AssetReferencesTest` and `AssetOperationsFilesTest`) rename, move, and delete folders in the temporary directory, and Windows refuses that while another program (an antivirus scan, the search indexer, OneDrive, or a File Explorer window open in the folder) holds the folder or a file in it. The registry tries again for about a second before it reports the error, which is enough for a scan of a few files. If a test still fails, a program holds the folder for longer: run the tests in a terminal where `TEMP` and `TMP` point to a folder outside your user profile (for example `$env:TEMP = "C:\Dev\ut_tmp"; $env:TMP = $env:TEMP`) and, if they pass, exclude the temporary directory of your user in the antivirus. To look at a failure, repeat the test alone with `ctest --test-dir out/build/<preset> -R <test name> --repeat until-fail:20 --output-on-failure`.
- **GLFW not found, and no `Running vcpkg install` in the output:** The build directory was configured before without the vcpkg toolchain, and CMake ignores a new toolchain file in an existing build directory. Reconfigure it with `cmake --fresh --preset <preset>` (or **CMake: Delete Cache and Reconfigure** in VS Code).
- **`Could not find toolchain file: /scripts/buildsystems/vcpkg.cmake`:** `VCPKG_ROOT` is not set in the current process. Set it as a user environment variable (see [Dependency Resolution](#dependency-resolution)) and restart VS Code or the terminal.
- **GLFW or Assimp not found on Windows:** Check that `VCPKG_ROOT` points to a vcpkg Git clone (not the vcpkg instance of Visual Studio) that contains the `builtin-baseline` commit of `vcpkg.json`, and that the vcpkg output of the configuration reports no build errors. Then reconfigure with `cmake --fresh --preset <preset>`.
- **Environment value looks correct but CMake uses another path:** The current terminal may have inherited a stale `VCPKG_ROOT`. Run `$env:VCPKG_ROOT = [Environment]::GetEnvironmentVariable("VCPKG_ROOT", "User")`, or close and reopen VS Code.
- **GLAD errors:** `core/glad.c` and `external/include/glad/glad.h` are generated with glad 0.1.36 for OpenGL 4.5 Core, without extensions. If they are missing, regenerate them from the [GLAD service](https://glad.dav1d.de/#profile=core&language=c&specification=gl&loader=on&api=gl%3D4.5) or with `pip install glad==0.1.36` and `python -m glad --profile=core --api="gl=4.5" --generator=c --spec=gl --extensions="" --out-path <dir>`.
- **Failed to create GLFW window:** The engine requires an OpenGL 4.5 core profile context. Update the GPU drivers, and check the version reported by the GPU (e.g., with the `glxinfo -B` command on Linux, or tools such as GPU Caps Viewer or OpenGL Extensions Viewer on Windows). Remote desktop sessions and some virtual machines only provide older OpenGL versions.
- **DLL missing when running an executable (or exit code `0xc0000135`):** With MSVC, vcpkg copies the DLLs beside the executable after each build, and with MinGW, `engine_stage_runtime_dependencies` does; rebuild the target if they are missing. MinGW executables also need the MinGW runtime DLLs (e.g., `libstdc++-6.dll`), so run them with `$env:MINGW_ROOT\bin` in the `PATH`.

For additional help, consult the main [README](../README.md) or raise an issue in the repository (if you have one).
