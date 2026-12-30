/*
 * Scenes.h
 * This file declares the scenes of the App (an example scene, a workshop scene, and a stress scene) and the
 * registry that names them, so that the scene to load is chosen when the App starts (see the --scene command-line
 * option) instead of by editing the code.
 */

#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

class Core;

// Surface of the objects of the stress scene (the --surface option): each one is drawn by a different path of the renderer
enum class Object_Surface
{
	OPAQUE_COLOR,      // opaque, with a color of its own: through the G-buffer with deferred shading, and instanced
	TRANSPARENT_COLOR, // with a color and an opacity below 1: forward, from back to front
	MIRROR             // a mirror that captures the scene around it in every frame (a dynamic environment map)
};

// Options of a scene that are chosen on the command line (only the scenes with has_options use them)
struct Scene_Options
{
	std::optional<int>           object_count;                            // number of objects (the scene's default without it)
	Object_Surface               surface{ Object_Surface::OPAQUE_COLOR }; // surface of the objects
	int                          light_count{ 0 };                        // number of point lights, besides the lights that the scene has
	std::optional<std::uint32_t> seed; // seed of the random numbers (a different scene each time without it)
};

// Scene of the registry: its name (used by the --scene option), a description, whether it uses the options of the command
// line, and the function that sets it up
struct Scene_Info
{
	std::string_view name;
	std::string_view description;
	bool             has_options;
	void (*setup)(Core* engine, const Scene_Options& options);
};

// Returns the scenes of the registry, with the default scene ("example") first
std::span<const Scene_Info> get_scenes();

// Returns the scene with the given name, or nullptr if there is none
const Scene_Info* find_scene(std::string_view name);

// Returns the name of a surface, as the --surface option takes it
std::string_view get_object_surface_name(Object_Surface surface);

// Returns the surface with the given name ("opaque", "transparent", or "mirror"), or nothing if there is none
std::optional<Object_Surface> find_object_surface(std::string_view name);

// Sets up an example scene of basic shapes in metres (a mirror monument, a colonnade, a pyramid of cubes, and planets), with a
// camera, lights, and a skybox
void setup_example_scene(Core* engine);

// Sets up a workshop scene in metres (a workbench with models, a wall with a mirror, and helper volumes), with a camera,
// lights, and a skybox
void setup_workshop_scene(Core* engine);

// Sets up a stress scene, to measure the performance of the renderer: a cloud of randomly placed cubes, all of them in view, with
// the number, the surface, the point lights, and the seed of the options, a camera, a directional light, and a skybox
void setup_stress_scene(Core* engine, const Scene_Options& options);
