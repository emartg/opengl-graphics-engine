/*
 * Workshop_Scene.cpp
 * This file implements the workshop scene of the App, in metres: a corner of a workshop in a basement (the skybox), with
 * a floor, a wall panel with a mirror, a workbench with a teapot, a construction helmet, a toolbox, a glass jar, a steel
 * ball, and a desk lamp, a traffic cone, a plastic curtain, two helper volumes that cannot be selected, a camera, and
 * lights. The floor, the wall, and the parts of the workbench cannot be moved on their own or deleted.
 */

#include "Scenes.h"

#include "Scene_Helpers.h"

#include "core/managers/Node_Manager.h"
#include "core/model/Assimp_Model.h"
#include "core/utils/string/String_Utils.h"

#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <tuple>

#include <glm/gtc/quaternion.hpp>

namespace
{
	// height of the top surface of the workbench (in metres)
	constexpr float BENCH_HEIGHT{ 0.85f };
	// thickness of the top of the workbench (in metres)
	constexpr float BENCH_TOP_THICKNESS{ 0.06f };

	// Adds a model of the assets, scaled and turned around the vertical axis (in degrees), or warns if it is not there
	std::shared_ptr<Model> add_asset_model(
		Core*                        engine,
		const std::shared_ptr<Node>& parent,
		const std::string&           name,
		const std::string&           asset_path,
		const glm::vec3&             position,
		float                        scale,
		float                        degrees)
	{
		const std::string file_path = engine->get_asset_path(asset_path);
		if (!std::filesystem::exists(file_path))
		{
			std::cerr << "[WARNING::WORKSHOP_SCENE::add_asset_model] Model not found: " << file_path << std::endl;
			return nullptr;
		}
		auto model = std::make_shared<Assimp_Model>(
			name,
			file_path,
			position,
			glm::quat{ glm::vec3{ 0.0f, glm::radians(degrees), 0.0f } },
			glm::vec3{ scale });
		model->set_name(String_Utils::generate_id_prefixed_name(model));
		if (parent)
			parent->add_child(model);
		engine->get_node_manager()->add_node(model);
		return model;
	}

	// Adds a desk lamp of basic shapes, a group that carries its spotlight; the position is the centre of its base
	void add_desk_lamp(Core* engine, const std::shared_ptr<Node>& parent, const glm::vec3& position)
	{
		const glm::vec3 metal{ 0.15f, 0.16f, 0.18f };

		auto lamp = add_group(engine, parent, "Desk Lamp", position);
		add_shape(engine, lamp, "Lamp Base", Shape_Primitive::CYLINDER, { 0.18f, 0.02f, 0.18f }, { 0.0f, 0.01f, 0.0f }, metal);
		add_shape(engine, lamp, "Lamp Pole", Shape_Primitive::CYLINDER, { 0.02f, 0.5f, 0.02f }, { 0.0f, 0.27f, 0.0f }, metal);
		auto arm = add_shape(engine, lamp, "Lamp Arm", Shape_Primitive::CYLINDER, { 0.02f, 0.28f, 0.02f }, { 0.14f, 0.52f, 0.0f }, metal);
		arm->set_rotation_in_euler_angles(glm::vec3{ 0.0f, 0.0f, 90.0f });
		add_shape(engine, lamp, "Lamp Head", Shape_Primitive::SPHERE, glm::vec3{ 0.11f }, { 0.3f, 0.52f, 0.0f }, metal);

		Light_Descriptor light;
		light.name         = "Lamp Spotlight";
		light.type         = Light_Type::SPOTLIGHT;
		light.diffuse      = glm::vec3{ 1.0f, 0.75f, 0.4f };
		light.ambient      = glm::vec3{ 0.0f };
		light.direction    = glm::normalize(glm::vec3{ 0.35f, -1.0f, 0.3f });
		light.range        = 3.0f;
		light.inner_cutoff = 25.0f;
		light.outer_cutoff = 40.0f;
		light.gizmo_size   = 0.08f;
		add_light(engine, lamp, light, { 0.3f, 0.45f, 0.0f });
	}

	// A bulb under the ceiling and the cold light of the window (the lamp adds its own spotlight)
	void add_workshop_lights(Core* engine)
	{
		Light_Descriptor bulb;
		bulb.name    = "Ceiling Bulb";
		bulb.type    = Light_Type::POINT_LIGHT;
		bulb.diffuse = glm::vec3{ 1.35f, 1.1f, 0.8f };
		bulb.ambient = glm::vec3{ 0.42f, 0.36f, 0.3f };
		bulb.range   = 7.0f;
		// a small gizmo, which does not cover the view
		bulb.gizmo_size = 0.12f;
		add_light(engine, nullptr, bulb, glm::vec3{ 0.6f, 2.25f, 0.9f });

		Light_Descriptor window;
		window.name      = "Window Light";
		window.type      = Light_Type::DIRECTIONAL_LIGHT;
		window.diffuse   = glm::vec3{ 0.5f, 0.58f, 0.75f };
		window.ambient   = glm::vec3{ 0.12f };
		window.direction = glm::normalize(glm::vec3{ -0.55f, -0.6f, -0.35f });
		// a small gizmo, high and to the side, so that it stays out of the view
		window.gizmo_size = 0.2f;
		add_light(engine, nullptr, window, glm::vec3{ 2.4f, 3.0f, 0.4f });
	}

	// The floor and a panel of a wall with a mirror in a frame, all protected
	void add_corner(Core* engine)
	{
		protect(add_shape(
			engine,
			nullptr,
			"Floor",
			Shape_Primitive::PLANE,
			{ 4.6f, 0.0f, 3.6f },
			{ 0.0f, 0.0f, 0.1f },
			glm::vec3{ 0.46f, 0.4f, 0.33f }));

		auto wall = add_group(engine, nullptr, "Wall", { -1.15f, 0.0f, -0.9f });
		protect(add_shape(
			engine,
			wall,
			"Wall Panel",
			Shape_Primitive::CUBE,
			{ 1.3f, 2.0f, 0.08f },
			{ 0.0f, 1.0f, 0.0f },
			glm::vec3{ 0.42f, 0.39f, 0.34f }));
		protect(add_shape(
			engine,
			wall,
			"Mirror Frame",
			Shape_Primitive::CUBE,
			{ 0.76f, 1.16f, 0.03f },
			{ 0.0f, 1.25f, 0.05f },
			glm::vec3{ 0.2f, 0.12f, 0.06f }));
		auto mirror = add_shape(engine, wall, "Mirror", Shape_Primitive::CUBE, { 0.68f, 1.08f, 0.01f }, { 0.0f, 1.25f, 0.07f });
		set_material_by_name(engine, mirror, "Mirror");
		protect(mirror);
	}

	// The workbench: a group that can be moved as a whole, whose own parts are protected
	std::shared_ptr<Model> add_workbench(Core* engine)
	{
		const glm::vec3 wood{ 0.48f, 0.3f, 0.15f };
		const glm::vec3 dark_wood{ 0.24f, 0.15f, 0.08f };
		const float     leg_height = BENCH_HEIGHT - BENCH_TOP_THICKNESS;

		auto bench = add_group(engine, nullptr, "Workbench", { 0.25f, 0.0f, -0.2f });
		protect(add_shape(
			engine,
			bench,
			"Bench Top",
			Shape_Primitive::CUBE,
			{ 1.7f, BENCH_TOP_THICKNESS, 0.75f },
			{ 0.0f, BENCH_HEIGHT - BENCH_TOP_THICKNESS * 0.5f, 0.0f },
			wood));
		for (const auto& [name, x, z] : { std::tuple{ "Front Left Leg", -0.78f, 0.3f },
										  std::tuple{ "Front Right Leg", 0.78f, 0.3f },
										  std::tuple{ "Back Left Leg", -0.78f, -0.3f },
										  std::tuple{ "Back Right Leg", 0.78f, -0.3f } })
		{
			protect(add_shape(
				engine,
				bench,
				name,
				Shape_Primitive::CUBE,
				{ 0.08f, leg_height, 0.08f },
				{ x, leg_height * 0.5f, z },
				dark_wood));
		}
		protect(add_shape(engine, bench, "Lower Shelf", Shape_Primitive::CUBE, { 1.56f, 0.03f, 0.6f }, { 0.0f, 0.25f, 0.0f }, dark_wood));
		return bench;
	}

	// What lies on the workbench and on its shelf
	void add_bench_objects(Core* engine, const std::shared_ptr<Node>& bench)
	{
		auto objects = add_group(engine, bench, "Bench Objects", { 0.0f, BENCH_HEIGHT, 0.0f });

		// the models are made in centimetres (the teapot is a little under 25 cm wide at this scale)
		add_asset_model(engine, objects, "Teapot", "models/gltf/teapot/teapot.gltf", { -0.1f, 0.0f, 0.1f }, 0.0147f, -30.0f);
		add_asset_model(
			engine,
			objects,
			"Construction Helmet",
			"models/obj/construction_helmet/construction_helmet.obj",
			{ 0.55f, 0.0f, 0.05f },
			0.01f,
			-45.0f);

		auto toolbox = add_group(engine, objects, "Toolbox", { 0.2f, 0.0f, -0.2f });
		add_shape(
			engine,
			toolbox,
			"Toolbox Body",
			Shape_Primitive::CUBE,
			{ 0.42f, 0.16f, 0.2f },
			{ 0.0f, 0.08f, 0.0f },
			glm::vec3{ 0.65f, 0.07f, 0.05f });
		for (const auto& [name, x] : { std::tuple{ "Left Handle Post", -0.1f }, std::tuple{ "Right Handle Post", 0.1f } })
			add_shape(engine, toolbox, name, Shape_Primitive::CYLINDER, { 0.015f, 0.07f, 0.015f }, { x, 0.195f, 0.0f }, glm::vec3{ 0.2f });
		auto handle = add_shape(
			engine,
			toolbox,
			"Handle",
			Shape_Primitive::CYLINDER,
			{ 0.025f, 0.23f, 0.025f },
			{ 0.0f, 0.23f, 0.0f },
			glm::vec3{ 0.2f });
		handle->set_rotation_in_euler_angles(glm::vec3{ 0.0f, 0.0f, 90.0f });

		add_shape(
			engine,
			objects,
			"Glass Jar",
			Shape_Primitive::CYLINDER,
			{ 0.13f, 0.2f, 0.13f },
			{ 0.28f, 0.1f, 0.18f },
			glm::vec3{ 0.7f, 0.9f, 0.85f },
			0.3f);
		auto ball = add_shape(engine, objects, "Steel Ball", Shape_Primitive::SPHERE, glm::vec3{ 0.09f }, { 0.08f, 0.045f, 0.24f });
		set_material_by_name(engine, ball, "Chrome");

		add_desk_lamp(engine, objects, { -0.65f, 0.0f, -0.18f });

		// two boxes on the lower shelf
		add_shape(
			engine,
			bench,
			"Cardboard Box",
			Shape_Primitive::CUBE,
			{ 0.45f, 0.26f, 0.4f },
			{ -0.4f, 0.395f, 0.0f },
			glm::vec3{ 0.55f, 0.38f, 0.2f });
		add_shape(
			engine,
			bench,
			"Parts Box",
			Shape_Primitive::CUBE,
			{ 0.35f, 0.16f, 0.35f },
			{ 0.35f, 0.345f, 0.0f },
			glm::vec3{ 0.1f, 0.22f, 0.42f });
	}

	// A traffic cone and a translucent plastic curtain standing beside the workbench
	void add_floor_objects(Core* engine)
	{
		add_asset_model(
			engine,
			nullptr,
			"Traffic Cone",
			"models/gltf/traffic_cone/traffic_cone.gltf",
			{ 1.15f, 0.0f, 0.55f },
			0.01f,
			15.0f);
		auto curtain = add_shape(
			engine,
			nullptr,
			"Plastic Curtain",
			Shape_Primitive::CUBE,
			{ 0.8f, 1.7f, 0.01f },
			{ 1.18f, 0.85f, -0.75f },
			glm::vec3{ 0.75f, 0.9f, 1.0f },
			0.28f);
		curtain->set_rotation_in_euler_angles(glm::vec3{ 0.0f, -35.0f, 0.0f });
	}

	// Two faint volumes that cannot be selected: the space above the workbench and the zone around the cone
	void add_workshop_helpers(Core* engine)
	{
		make_helper(add_shape(
			engine,
			nullptr,
			"Work Area Helper",
			Shape_Primitive::CUBE,
			{ 1.8f, 0.75f, 0.85f },
			{ 0.25f, BENCH_HEIGHT + 0.376f, -0.2f },
			glm::vec3{ 1.0f, 0.85f, 0.2f },
			0.06f));
		make_helper(add_shape(
			engine,
			nullptr,
			"Safety Zone Helper",
			Shape_Primitive::CYLINDER,
			{ 0.9f, 0.02f, 0.9f },
			{ 1.15f, 0.011f, 0.55f },
			glm::vec3{ 1.0f, 0.45f, 0.05f },
			0.4f));
	}
}

void setup_workshop_scene(Core* engine)
{
	// a wider view than usual, which shows more of the room behind the workbench
	add_camera(engine, glm::vec3{ 0.45f, 1.8f, 3.1f }, glm::vec3{ 0.05f, 0.85f, -0.2f }, 58.0f);
	add_workshop_lights(engine);
	add_corner(engine);
	auto bench = add_workbench(engine);
	add_bench_objects(engine, bench);
	add_floor_objects(engine);
	add_workshop_helpers(engine);
	load_sample_skybox(engine, "basement_workshop");

	std::cout << "[SUCCESS::WORKSHOP_SCENE::setup_workshop_scene] Workshop scene setup completed successfully" << std::endl;
}
