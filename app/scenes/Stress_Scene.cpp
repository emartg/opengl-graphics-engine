/*
 * Stress_Scene.cpp
 * This file implements the stress scene of the App: a cloud of cubes of one kind of surface, with any number of
 * lights, to measure the performance of the renderer. Its options choose what the frame has to draw, and its seed
 * makes the same scene again.
 */

#include "Scene_Helpers.h"
#include "Scenes.h"

#include "core/managers/Scene_Manager.h"
#include "core/utils/random/Random.h"

#include <cstdint>
#include <iostream>
#include <random>
#include <string>

namespace
{
	// number of objects without the --objects option: few mirrors, since each one draws all the others six times per frame
	constexpr int DEFAULT_OBJECT_COUNT{ 1000 };
	constexpr int DEFAULT_MIRROR_COUNT{ 25 };

	// the objects are in a cube around the origin, and the camera is far enough to have all of them in view while the scene viewport
	// is not narrower than 0.82 times its height (the one of the default window of the App), so that every object is drawn
	constexpr float HALF_EXTENT{ 12.0f };     // half of the side of the cube that holds the objects
	constexpr float OBJECT_SIZE{ 0.75f };     // side of each object
	constexpr float CAMERA_DISTANCE{ 51.0f }; // from the camera to the origin
	constexpr float LIGHT_RANGE{ 20.0f };     // distance that each point light reaches

	// Returns a random vector whose components are in the given range
	glm::vec3 generate_vector(Random& random, float min_value, float max_value)
	{
		// one statement for each number: the order in which the arguments of a call are evaluated depends on the compiler
		const float x = random.generate_random_float(min_value, max_value);
		const float y = random.generate_random_float(min_value, max_value);
		const float z = random.generate_random_float(min_value, max_value);
		return glm::vec3{ x, y, z };
	}

	// The objects. Each one takes the same random numbers whatever its surface is, so with the same seed the surfaces are drawn on
	// the same cubes, and a scene with more objects has those of a scene with fewer
	void add_objects(Core* engine, int object_count, Object_Surface surface, std::uint32_t seed)
	{
		Random random{ seed };
		for (int i{ 0 }; i < object_count; ++i)
		{
			const glm::vec3 position = generate_vector(random, -HALF_EXTENT, HALF_EXTENT);
			const glm::vec3 rotation = generate_vector(random, 0.0f, 360.0f);
			const glm::vec3 color    = generate_vector(random, 0.0f, 1.0f);
			const float     opacity  = random.generate_random_float(0.2f, 0.8f);

			const bool is_mirror      = surface == Object_Surface::MIRROR;
			const bool is_transparent = surface == Object_Surface::TRANSPARENT_COLOR;

			auto object = add_shape(
				engine,
				nullptr,
				"Object " + std::to_string(i + 1),
				Shape_Primitive::CUBE,
				glm::vec3{ OBJECT_SIZE },
				position,
				is_mirror ? glm::vec3{ 0.8f } : color, // a mirror tints its reflection a little grey
				is_transparent ? std::optional<float>{ opacity } : std::nullopt);
			object->set_rotation_in_euler_angles(rotation);
			if (is_mirror)
				set_material_by_name(engine, object, "Mirror");
		}
	}

	// The point lights, among the objects. Their gizmos are hidden: they would be drawn over the objects, and measured with them
	void add_point_lights(Core* engine, int light_count, std::uint32_t seed)
	{
		// a sequence of their own, so that the lights stay where they are when the number of objects changes
		Random random{ ~seed };
		for (int i{ 0 }; i < light_count; ++i)
		{
			Light_Descriptor light;
			light.name               = "Point Light " + std::to_string(i + 1);
			light.type               = Light_Type::POINT_LIGHT;
			light.ambient            = glm::vec3{ 0.0f }; // the ambient of many lights would add up to white
			const glm::vec3 position = generate_vector(random, -HALF_EXTENT, HALF_EXTENT);
			light.diffuse            = generate_vector(random, 0.1f, 1.0f);
			light.specular           = light.diffuse;
			light.range              = LIGHT_RANGE;
			if (auto gizmo = add_light(engine, nullptr, light, position)->get_gizmo())
				gizmo->set_is_visible(false);
		}
	}
}

void setup_stress_scene(Core* engine, const Scene_Options& options)
{
	const int default_count = options.surface == Object_Surface::MIRROR ? DEFAULT_MIRROR_COUNT : DEFAULT_OBJECT_COUNT;
	const int object_count  = options.object_count.value_or(default_count);
	// without a seed, a different scene each time, whose seed is printed so that it can be made again
	const std::uint32_t seed = options.seed.has_value() ? *options.seed : std::random_device{}();

	add_camera(engine, glm::vec3{ 0.0f, 0.0f, CAMERA_DISTANCE }, glm::vec3{ 0.0f });

	Light_Descriptor sun;
	sun.name      = "Directional Light";
	sun.type      = Light_Type::DIRECTIONAL_LIGHT;
	sun.diffuse   = glm::vec3{ 1.0f, 1.0f, 0.7f };
	sun.direction = glm::vec3{ -0.2f, -0.8f, -0.5f };
	add_light(engine, nullptr, sun, glm::vec3{ 0.0f, HALF_EXTENT + 3.0f, 0.0f });

	add_objects(engine, object_count, options.surface, seed);
	add_point_lights(engine, options.light_count, seed);

	// a high dynamic range skybox, which the renderer converts to a cubemap: the other scenes have the six images of one
	const std::string skybox_file_path = engine->get_asset_path("skyboxes/hdr/puresky_4k.hdr");
	if (!engine->get_scene_manager()->load_skybox(skybox_file_path))
		std::cerr << "[ERROR::STRESS_SCENE::setup_stress_scene] Skybox not loaded: " << skybox_file_path << std::endl;

	std::cout << "[SUCCESS::STRESS_SCENE::setup_stress_scene] Stress scene setup completed successfully: " << object_count << " objects ("
			  << get_object_surface_name(options.surface) << "), " << options.light_count
			  << " point lights and a directional light, --seed " << seed << std::endl;
}
