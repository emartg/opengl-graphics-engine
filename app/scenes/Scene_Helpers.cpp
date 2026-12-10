/*
 * Scene_Helpers.cpp
 * This file implements the functions that scenes of the App use to build their contents.
 */

#include "Scene_Helpers.h"

#include "core/camera/Camera.h"
#include "core/managers/Node_Manager.h"
#include "core/managers/Scene_Manager.h"
#include "core/material/Material.h"
#include "core/material/Material_Library.h"
#include "core/utils/string/String_Utils.h"

#include <filesystem>
#include <iostream>
#include <vector>

std::shared_ptr<Shape_Model> add_shape(
	Core*                        engine,
	const std::shared_ptr<Node>& parent,
	const std::string&           name,
	Shape_Primitive              primitive,
	const glm::vec3&             size,
	const glm::vec3&             position,
	std::optional<glm::vec3>     color,
	std::optional<float>         opacity)
{
	Shape_Descriptor descriptor;
	descriptor.name         = name;
	descriptor.primitive    = primitive;
	descriptor.size         = size;
	descriptor.color        = color;
	descriptor.opacity      = opacity;
	descriptor.is_two_sided = primitive == Shape_Primitive::PLANE;

	auto shape = Node_Factory::create_shape(descriptor, position);
	if (parent)
		parent->add_child(shape);
	engine->get_node_manager()->add_node(shape);
	return shape;
}

std::shared_ptr<Model> add_group(Core* engine, const std::shared_ptr<Node>& parent, const std::string& name, const glm::vec3& position)
{
	auto group = std::make_shared<Model>(name, Node_Type::COMPOSITE_MODEL, position);
	group->set_name(String_Utils::generate_id_prefixed_name(group));
	if (parent)
		parent->add_child(group);
	engine->get_node_manager()->add_node(group);
	return group;
}

std::shared_ptr<Light>
add_light(Core* engine, const std::shared_ptr<Node>& parent, const Light_Descriptor& descriptor, const glm::vec3& position)
{
	auto light = Node_Factory::create_light(descriptor, position);
	if (parent)
		parent->add_child(light);
	// the gizmo is registered before its light (the renderer skips it through its parent)
	if (auto gizmo = light->get_gizmo())
		engine->get_node_manager()->add_node(std::move(gizmo));
	engine->get_node_manager()->add_node(light);
	return light;
}

void add_camera(Core* engine, const glm::vec3& position, const glm::vec3& target, float field_of_view)
{
	auto camera = std::make_shared<Camera>("Camera");
	camera->set_name(String_Utils::generate_id_prefixed_name(camera));
	camera->set_position(position);
	camera->look_at(target);
	camera->set_zoom(field_of_view);
	engine->get_scene_manager()->set_camera(camera);
	engine->get_node_manager()->add_node(std::move(camera));
}

void set_material_by_name(Core* engine, const std::shared_ptr<Node>& node, const std::string& name)
{
	if (auto material = engine->get_material_library()->get(name))
		node->set_material(material);
	else
		std::cerr << "[WARNING::SCENE_HELPERS::set_material_by_name] Material not found: " << name << std::endl;
}

void protect(const std::shared_ptr<Node>& node)
{
	node->set_is_movable(false);
	node->set_is_deletable(false);
}

void make_helper(const std::shared_ptr<Node>& node)
{
	node->set_is_selectable(false);
	node->set_is_two_sided(true);
	protect(node);
}

void load_sample_skybox(Core* engine, const std::string& name)
{
	// the faces in the order of Scene_Manager::load_skybox: right, left, top, bottom, front, back
	std::vector<std::string> faces;
	for (const char* face : { "posx", "negx", "posy", "negy", "posz", "negz" })
		faces.push_back(engine->get_asset_path("skyboxes/faces/sample/" + name + "/" + face + ".jpg"));
	if (!engine->get_scene_manager()->load_skybox(faces))
		std::cerr << "[ERROR::SCENE_HELPERS::load_sample_skybox] Skybox not loaded: " << name << std::endl;
}
