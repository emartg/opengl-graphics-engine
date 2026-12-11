# Future Work

Based on the experience gained and the limitations identified, the following improvements are proposed. The planned releases come first, followed by the improvements not yet assigned to a release, ordered by estimated effort and priority.

## Completed in v0.9.0

- **Instanced rendering and frustum culling** (draw call bottleneck, Scenario A).
- **Shader storage buffer for lights** (any number of lights).
- **Cross-platform portability and CI/CD**: Windows (MSVC, MinGW) and Linux (GCC, Clang) builds with GitHub Actions, GoogleTest unit tests, and smoke tests rendered headlessly with Mesa's software renderer.

## Planned Releases

| Version | Content |
| ------- | ------- |
| **v0.10.0** | Asset and material workflow of the editor: shaders and materials as assets defined in files (with their shader, parameters, textures, and render state), assigned to objects and created, edited, and saved at runtime from the editor, replacing the hard-coded shader assignment, with reflective and refractive materials sampling the environment maps; an assets directory organized in folders on disk, with an Assets window that creates, imports, browses, and moves the assets (materials, models, skyboxes, shapes, lights, and textures) and drops models, shapes, lights, skyboxes, and materials onto the scene, with icons, replacing the Creation window; a layout with side panels around a central viewport; the material of an object edited in the Properties window, where every parameter of its shader can be overridden for that object unless its material blocks it, with its color and opacity as parameters of the material; built-in spheres and cylinders, sample skyboxes made by the project, and scenes in any unit of length. |
| **v0.11.0** | Deferred shading (G-buffer and lighting pass) and shadow mapping (directional lights first), previews of the materials in the ASSETS window, then new performance measurements of the stress scenes, with their charts. |
| **v0.12.0** | Normal mapping, Physically Based Rendering (PBR), Screen Space Ambient Occlusion (SSAO), and post-processing (tone mapping, gamma correction). |
| **v0.13.0** | Order-independent transparency, compute shaders, and particles. |
| **v0.14.0** | Editor improvements: multi-selection, viewport gizmos, and multi-camera support. |
| **v1.0.0** | Stable interfaces, once the Engine has been used by a real consumer project. |

The timeline below shows the releases and milestones so far and the planned releases. The merged work, by topic and on its real dates, is in the gantt charts of the [diagrams folder](diagrams/README.md): [up to v0.9.0](diagrams/chronology/engine_gantt_to_v0_9_0.png), and v0.10.0 [part 1](diagrams/chronology/engine_gantt_v0_10_0_part_1.png), [part 2](diagrams/chronology/engine_gantt_v0_10_0_part_2.png), and [part 3](diagrams/chronology/engine_gantt_v0_10_0_part_3.png).

<div style="display:flex; justify-content:center; align-items:center; flex-wrap:wrap; gap:20px;">
<img src="diagrams/chronology/engine_timeline.png" alt="engine_timeline" title="The engine since September 2026" style="width:100%; height:auto;" />
</div>
<p><i>The engine since September 2026</i></p>

## Short-Term (1 - 3 Months)

1. **Optimise Cubemap Updates**  
   - Reduce capture resolution (e.g., 128×128 or 256×256).  
   - Update environment maps only when the object moves, or at a lower frequency (e.g., every N frames).  
   - *Addresses:* Dynamic environment map cost (Scenario C).

2. **Geometry Shaders for Cubemap Arrays**  
   - Render all six faces of a cubemap in a single pass using `gl_Layer` in the geometry shader.  
   - *Addresses:* Cubemap capture overhead.

## Medium-Term (3 - 6 Months)

1. **Full Assimp Integration**  
   - Import animations, bones, morph targets, and all material maps (normal, specular, roughness, etc.).  
   - Implement skinning in the vertex shader.

2. **Automated Rendering Tests**  
   - Compare the rendered images of the test scenes with reference images in the CI (with a tolerance), to detect rendering regressions automatically.

## Long-Term (6 - 12 Months)

1. **Additional Post-Processing**  
    - Anti-aliasing (MSAA/FXAA).  
    - Bloom (Gaussian blur + additive composition).

2. **Additional Lighting Effects**  
    - Shadow mapping for point and spot lights (directional lights come first, in v0.11.0).  
    - Parallax mapping.

3. **Advanced Window Customisation**  
    - Hide the console (`/SUBSYSTEM:WINDOWS`, `FreeConsole()`).  
    - Custom icon (via `.rc` resources).  
    - Fullscreen mode and embedded (child) window modes.

4. **Procedural Generation**  
    - Compute shaders for mesh generation (terrain, noise).

These enhancements would transform the academic prototype into a robust, production-ready engine suitable for games, simulations, and scientific visualisation.
