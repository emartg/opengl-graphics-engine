/*
 * Scenes.cpp
 * This file implements the registry of the scenes of the App (an example scene, a workshop scene, and a stress
 * scene), which names them, so that the scene to load is chosen when the App starts (see the --scene command-line
 * option) instead of by editing the code.
 */

#include "Scenes.h"

#include <array>

namespace
{
	// Scenes of the App, with the default scene first
	constexpr std::array<Scene_Info, 3> SCENES{ {
		{ "example",
		  "Basic shapes in the open: a mirror monument, a colonnade, a cube pyramid, and planets",
		  false,
		  [](Core* engine, const Scene_Options&) { setup_example_scene(engine); } },
		{ "workshop",
		  "A workshop in a basement: a workbench with models, a mirror, and helper volumes",
		  false,
		  [](Core* engine, const Scene_Options&) { setup_workshop_scene(engine); } },
		{ "stress",
		  "Many cubes, opaque, transparent, or mirrors, with any number of lights, to measure the performance",
		  true,
		  [](Core* engine, const Scene_Options& options) { setup_stress_scene(engine, options); } },
	} };

	// Names of the surfaces, in the order of Object_Surface
	constexpr std::array<std::string_view, 3> SURFACE_NAMES{ "opaque", "transparent", "mirror" };
}

std::span<const Scene_Info> get_scenes()
{
	return SCENES;
}

const Scene_Info* find_scene(std::string_view name)
{
	for (const auto& scene : SCENES)
		if (scene.name == name)
			return &scene;
	return nullptr;
}

std::string_view get_object_surface_name(Object_Surface surface)
{
	return SURFACE_NAMES[static_cast<std::size_t>(surface)];
}

std::optional<Object_Surface> find_object_surface(std::string_view name)
{
	for (std::size_t i{ 0 }; i < SURFACE_NAMES.size(); ++i)
		if (SURFACE_NAMES[i] == name)
			return static_cast<Object_Surface>(i);
	return std::nullopt;
}
