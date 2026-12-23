/*
 * Example_Scene.cpp
 * This file implements the example scene of the App, an open-air composition built only with the basic shapes of the
 * engine, in metres: a mirror sphere on a stepped base before a colonnade, a pyramid of cubes, a small planetary system
 * whose planets and moon are in nested groups, three panes of colored glass, a glass sphere, two helper volumes that
 * cannot be selected, a camera, lights, and a skybox. The ground, the colonnade, and the stepped base are protected: they
 * cannot be moved on their own or deleted.
 */

#include "Scenes.h"

#include "Scene_Helpers.h"

#include <iostream>
#include <memory>
#include <string>
#include <tuple>

namespace
{
	// A sun, which matches the one of the skybox, and a soft cool fill light
	void add_sky_lights(Core* engine)
	{
		Light_Descriptor sun;
		sun.name      = "Sun";
		sun.type      = Light_Type::DIRECTIONAL_LIGHT;
		sun.diffuse   = glm::vec3{ 1.0f, 0.97f, 0.9f };
		sun.ambient   = glm::vec3{ 0.22f };
		sun.direction = glm::normalize(glm::vec3{ -0.35f, -0.75f, -0.55f });
		add_light(engine, nullptr, sun, glm::vec3{ 3.0f, 4.5f, 2.5f });

		Light_Descriptor fill;
		fill.name       = "Fill Light";
		fill.type       = Light_Type::POINT_LIGHT;
		fill.diffuse    = glm::vec3{ 0.25f, 0.4f, 0.6f };
		fill.ambient    = glm::vec3{ 0.08f };
		fill.range      = 7.0f;
		fill.gizmo_size = 0.15f;
		add_light(engine, nullptr, fill, glm::vec3{ -2.8f, 1.8f, 1.8f });
	}

	// The ground, protected. It casts no shadow, since there is nothing below it, so that the shadow maps cover only what is on it
	void add_ground(Core* engine)
	{
		auto ground =
			add_shape(engine, nullptr, "Ground", Shape_Primitive::PLANE, { 14.0f, 0.0f, 14.0f }, glm::vec3{ 0.0f }, glm::vec3{ 0.6f });
		ground->set_is_shadow_caster(false);
		protect(ground);
	}

	// A row of columns under a beam at the back, with a spotlight that hangs from the beam; its parts are protected
	void add_colonnade(Core* engine)
	{
		const glm::vec3 stone{ 0.85f, 0.82f, 0.75f };

		auto colonnade = add_group(engine, nullptr, "Colonnade", { 0.0f, 0.0f, -1.7f });
		for (int column{ 0 }; column < 5; ++column)
		{
			const std::string number = std::to_string(column + 1);
			const float       x      = -2.0f + static_cast<float>(column);
			protect(add_shape(
				engine,
				colonnade,
				"Column " + number,
				Shape_Primitive::CYLINDER,
				{ 0.22f, 1.9f, 0.22f },
				{ x, 0.95f, 0.0f },
				stone));
		}
		protect(add_shape(engine, colonnade, "Beam", Shape_Primitive::CUBE, { 4.5f, 0.18f, 0.36f }, { 0.0f, 1.99f, 0.0f }, stone));

		Light_Descriptor spot;
		spot.name         = "Beam Spotlight";
		spot.type         = Light_Type::SPOTLIGHT;
		spot.diffuse      = glm::vec3{ 1.0f, 0.7f, 0.35f };
		spot.ambient      = glm::vec3{ 0.0f };
		spot.direction    = glm::normalize(glm::vec3{ 0.0f, -0.75f, 0.66f });
		spot.range        = 6.0f;
		spot.inner_cutoff = 18.0f;
		spot.outer_cutoff = 28.0f;
		spot.gizmo_size   = 0.1f;
		add_light(engine, colonnade, spot, { 0.0f, 1.86f, 0.2f });
	}

	// A large mirror sphere on two steps; the steps are protected
	void add_monument(Core* engine)
	{
		const glm::vec3 slate{ 0.22f, 0.24f, 0.28f };

		auto monument = add_group(engine, nullptr, "Mirror Monument", { 0.0f, 0.0f, -0.25f });
		protect(
			add_shape(engine, monument, "Lower Step", Shape_Primitive::CYLINDER, { 1.35f, 0.12f, 1.35f }, { 0.0f, 0.06f, 0.0f }, slate));
		protect(
			add_shape(engine, monument, "Upper Step", Shape_Primitive::CYLINDER, { 0.95f, 0.12f, 0.95f }, { 0.0f, 0.18f, 0.0f }, slate));
		auto mirror = add_shape(engine, monument, "Mirror Sphere", Shape_Primitive::SPHERE, glm::vec3{ 0.78f }, { 0.0f, 0.63f, 0.0f });
		set_material_by_name(engine, mirror, "Mirror");
	}

	// A pyramid of six cubes of warm colors, in rows of three, two, and one
	void add_pyramid(Core* engine)
	{
		constexpr float SIDE{ 0.3f };

		auto pyramid = add_group(engine, nullptr, "Cube Pyramid", { -1.38f, 0.0f, 0.1f });
		pyramid->set_rotation_in_euler_angles(glm::vec3{ 0.0f, 22.0f, 0.0f });
		for (const auto& [name, column, row, color] : { std::tuple{ "Red Cube", -1.0f, 0, glm::vec3{ 0.8f, 0.1f, 0.08f } },
														std::tuple{ "Crimson Cube", 0.0f, 0, glm::vec3{ 0.65f, 0.08f, 0.25f } },
														std::tuple{ "Brick Cube", 1.0f, 0, glm::vec3{ 0.7f, 0.25f, 0.12f } },
														std::tuple{ "Orange Cube", -0.5f, 1, glm::vec3{ 0.95f, 0.45f, 0.05f } },
														std::tuple{ "Amber Cube", 0.5f, 1, glm::vec3{ 0.95f, 0.62f, 0.08f } },
														std::tuple{ "Yellow Cube", 0.0f, 2, glm::vec3{ 0.98f, 0.82f, 0.15f } } })
		{
			add_shape(
				engine,
				pyramid,
				name,
				Shape_Primitive::CUBE,
				glm::vec3{ SIDE },
				{ column * (SIDE + 0.015f), SIDE * (static_cast<float>(row) + 0.5f), 0.0f },
				color);
		}
	}

	// A star on a pole with two planets and a moon, in nested groups: turning a group turns what orbits in it
	void add_planetary_system(Core* engine)
	{
		auto system = add_group(engine, nullptr, "Planetary System", { 1.33f, 0.0f, 0.25f });
		add_shape(engine, system, "Stand", Shape_Primitive::CYLINDER, { 0.42f, 0.05f, 0.42f }, { 0.0f, 0.025f, 0.0f }, glm::vec3{ 0.18f });
		add_shape(engine, system, "Pole", Shape_Primitive::CYLINDER, { 0.04f, 0.95f, 0.04f }, { 0.0f, 0.5f, 0.0f }, glm::vec3{ 0.18f });
		add_shape(
			engine,
			system,
			"Star",
			Shape_Primitive::SPHERE,
			glm::vec3{ 0.34f },
			{ 0.0f, 1.1f, 0.0f },
			glm::vec3{ 1.0f, 0.75f, 0.1f });

		auto blue_orbit = add_group(engine, system, "Blue Orbit", { 0.0f, 1.1f, 0.0f });
		auto blue_world = add_group(engine, blue_orbit, "Blue World", { -0.42f, -0.12f, 0.2f });
		add_shape(
			engine,
			blue_world,
			"Blue Planet",
			Shape_Primitive::SPHERE,
			glm::vec3{ 0.16f },
			glm::vec3{ 0.0f },
			glm::vec3{ 0.1f, 0.35f, 0.9f });
		add_shape(engine, blue_world, "Moon", Shape_Primitive::SPHERE, glm::vec3{ 0.06f }, { -0.05f, 0.17f, 0.04f }, glm::vec3{ 0.75f });

		auto steel_orbit = add_group(engine, system, "Steel Orbit", { 0.0f, 1.1f, 0.0f });
		auto steel = add_shape(engine, steel_orbit, "Steel Planet", Shape_Primitive::SPHERE, glm::vec3{ 0.22f }, { 0.36f, 0.3f, -0.1f });
		set_material_by_name(engine, steel, "Chrome");
	}

	// Three panes of colored glass that overlap, and a glass sphere, in front of the monument
	void add_glass(Core* engine)
	{
		auto panes = add_group(engine, nullptr, "Colored Panes", { -0.6f, 0.0f, 1.55f });
		panes->set_rotation_in_euler_angles(glm::vec3{ 0.0f, 18.0f, 0.0f });
		for (const auto& [name, offset, color] :
			 { std::tuple{ "Magenta Pane", glm::vec3{ -0.22f, 0.3f, -0.1f }, glm::vec3{ 0.95f, 0.1f, 0.6f } },
			   std::tuple{ "Cyan Pane", glm::vec3{ 0.0f, 0.3f, 0.0f }, glm::vec3{ 0.05f, 0.75f, 0.95f } },
			   std::tuple{ "Lime Pane", glm::vec3{ 0.22f, 0.3f, 0.1f }, glm::vec3{ 0.45f, 0.95f, 0.1f } } })
		{
			add_shape(engine, panes, name, Shape_Primitive::CUBE, { 0.36f, 0.6f, 0.02f }, offset, color, 0.4f);
		}

		auto glass = add_shape(engine, nullptr, "Glass Sphere", Shape_Primitive::SPHERE, glm::vec3{ 0.46f }, { 0.7f, 0.23f, 1.3f });
		set_material_by_name(engine, glass, "Dynamic Glass");
	}

	// Two faint volumes that cannot be selected, around the planetary system and around the pyramid
	void add_helpers(Core* engine)
	{
		make_helper(add_shape(
			engine,
			nullptr,
			"Orbit Helper",
			Shape_Primitive::SPHERE,
			glm::vec3{ 1.15f },
			{ 1.33f, 1.1f, 0.25f },
			glm::vec3{ 0.35f, 0.55f, 1.0f },
			0.1f));
		auto bounds = add_shape(
			engine,
			nullptr,
			"Pyramid Bounds Helper",
			Shape_Primitive::CUBE,
			{ 1.05f, 1.0f, 0.42f },
			{ -1.38f, 0.501f, 0.1f },
			glm::vec3{ 1.0f, 0.8f, 0.2f },
			0.1f);
		bounds->set_rotation_in_euler_angles(glm::vec3{ 0.0f, 22.0f, 0.0f });
		make_helper(bounds);
	}
}

void setup_example_scene(Core* engine)
{
	add_camera(engine, glm::vec3{ 0.0f, 2.1f, 6.2f }, glm::vec3{ 0.0f, 0.8f, -0.2f });
	add_sky_lights(engine);
	add_ground(engine);
	add_colonnade(engine);
	add_monument(engine);
	add_pyramid(engine);
	add_planetary_system(engine);
	add_glass(engine);
	add_helpers(engine);
	load_sample_skybox(engine, "day_sky");

	std::cout << "[SUCCESS::EXAMPLE_SCENE::setup_example_scene] Example scene setup completed successfully" << std::endl;
}
