
# Limitations and Known Issues

As of version **v0.10.0**, the engine is functional but has several known constraints. These are grouped into architectural and performance limitations.

## Architectural Limitations

| Limitation | Description | Affected Areas |
| ---------- | ----------- | -------------- |
| **Incomplete Material System** | Materials are loaded from descriptor files, assigned to objects, created, edited, and saved from the Material Editor at runtime, and overridden parameter by parameter for each object, but the shader of a material cannot be changed, and deleting the file of a material in the ASSETS window does not remove the material from the library: the objects keep it until the application restarts. Whether a shader supports instanced rendering or samples an environment map is declared by its materials (a new material copies it from the first material of its shader), not by the shader. An object that overrides a parameter other than its color and its opacity is drawn on its own, without instancing. | Flexibility, extensibility. |
| **No Scene Files** | Scenes are built by code (the setup functions of the App's scenes). The editor cannot save a scene or open one, so what is placed or changed in it is lost when the application closes, and a scene refers to its assets by path, so moving or renaming an asset that a scene uses is not followed. | Workflow, persistence. |
| **Limited Assimp Import** | Assimp is used only for static geometry extraction, and only the triangles are drawn: the lines and points of a file are left out with a warning. Animations, bones, morph targets, and complex material maps (normals, specular, etc.) are not imported. Some embedded textures fail to load. | Model import quality. |
| **Partial Shadows** | Only the directional lights cast shadows, at most 4 of them at a time; the point lights and the spotlights cast none. Each light has one shadow map for all the objects that cast shadows (there are no cascaded maps), so the shadows are coarse in a scene whose objects are spread over a large area. The transparent objects cast no shadow, and the softness of an edge does not grow with the distance to the object that casts it. | Visual realism. |
| **Rotation Instability** | *Y-axis rotation ghosting* and *rotation axis coupling* appear due to quaternion-Euler conversions, causing abrupt jumps when rotating in certain orientations. | Usability. |
| **Residual Flicker** | In dense reflective/refractive scenes, minor flicker can persist on environment maps, despite ping-pong buffering mitigation. | Visual quality. |
| **Limited Automated Tests** | Unit tests cover the utilities and geometry classes, and a smoke test checks that the App renders without errors, but the rendered images are not compared automatically (rendering changes are still validated manually). | QA, regression prevention. |
| **Names with Any Letter on Windows** | The Core converts paths to text and back with the code page of the program, which by default is one of the system's, with the letters of a few languages. The App sets UTF-8. An application that does not (see [Using the Engine from Another CMake Project](build_instructions.md#using-the-engine-from-another-cmake-project)) cannot read a model under a folder with accents, and ends with an exception when its assets directory has a file whose name has other letters. In every application, a letter that the font of its GUI does not have is drawn as `?` (Japanese or Chinese ones, in the App). | Portability. |
| **No macOS Support** | Windows and Linux are supported and built by the CI. macOS only provides OpenGL up to 4.1, below the required 4.5. | Portability. |

## Performance Limitations

| Limitation | Scenario | Impact |
| ---------- | -------- | ------ |
| **Draw Call Bottleneck** | Opaque objects (Scenario A). Since v0.9.0, the objects outside the view are culled and repeated untextured shapes are drawn with instancing, while the remaining objects (textured, two-sided, or imported models) still issue individual draw calls. | ~120 FPS at 1000 and ~28 FPS at 5000 with culling and instancing (~76 and ~16 FPS before v0.9.0). |
| **Blending Overhead** | Transparent objects (Scenario B). Back-to-front sorting adds `O(n log n)` CPU cost, while blending increases fragment operations (overdraw). | >500 transparent objects becomes impractical (~19 FPS at 500, ~9 FPS at 1000, measured on v0.8.0). |
| **Dynamic Environment Maps** | Reflective/refractive objects (Scenario C). Each object renders the entire scene six times per frame for its cubemap. | >10 reflective objects tanks performance (~99 FPS at 10, ~7 FPS at 50, measured on v0.8.0). |

These figures are indications from earlier versions, measured on one machine. The performance is measured again, with charts, in v0.11.0, after deferred shading changes the cost of a frame.

## Missing Features (Unfulfilled Objectives)

The following objectives from the thesis plan were not implemented due to time and health constraints:

- Multiple selection of non-sibling nodes.
- Direct manipulation gizmos (translate/rotate/scale widgets in the viewport).
- Post-processing (anti-aliasing, gamma correction, HDR, bloom).
- Multi-camera support.
- Procedural generation and particle systems (geometry/compute shaders).
- Advanced window adaptation (fullscreen mode, embedded mode, custom icon, console hiding).

For planned improvements to address these, see the [Future Work](future_work.md) document.
