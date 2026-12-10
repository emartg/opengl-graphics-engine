/*
 * Scene_Helpers.h
 * This file declares the functions that scenes of the App use to build their contents (shapes,
 * groups, lights, the camera, and a sample skybox), each of which registers what it creates in the
 * Node_Manager. Positions are relative to the parent (nullptr: the scene) and lengths are in metres.
 */

#pragma once

#include "core/Core.h"
#include "core/Node.h"
#include "core/asset/Node_Factory.h"
#include "core/light/Light.h"
#include "core/model/Model.h"
#include "core/model/Shape_Model.h"

#include <memory>
#include <optional>
#include <string>

#include <glm/glm.hpp>

// Adds a basic shape of a size with its centre at a position. A color and an opacity are overrides of the material of
// the shape (without them, the material gives both)
std::shared_ptr<Shape_Model> add_shape(
	Core*                        engine,
	const std::shared_ptr<Node>& parent,
	const std::string&           name,
	Shape_Primitive              primitive,
	const glm::vec3&             size,
	const glm::vec3&             position,
	std::optional<glm::vec3>     color   = std::nullopt,
	std::optional<float>         opacity = std::nullopt);

// Adds an empty group
std::shared_ptr<Model> add_group(Core* engine, const std::shared_ptr<Node>& parent, const std::string& name, const glm::vec3& position);

// Adds a light with its gizmo (a light in a group follows it)
std::shared_ptr<Light>
add_light(Core* engine, const std::shared_ptr<Node>& parent, const Light_Descriptor& descriptor, const glm::vec3& position);

// Adds the camera of the scene at a position, looking at a point, with a vertical field of view in degrees
void add_camera(Core* engine, const glm::vec3& position, const glm::vec3& target, float field_of_view = 45.0f);

// Gives a node a material of the library by its name, or warns and leaves its own if the library does not have it
void set_material_by_name(Core* engine, const std::shared_ptr<Node>& node, const std::string& name);

// Protects a part of a structure: the user cannot move it on its own or delete it (nor, with it, its groups)
void protect(const std::shared_ptr<Node>& node);

// Makes a node a helper volume: drawn, but a click goes through it, and it stays where it is
void make_helper(const std::shared_ptr<Node>& node);

// Loads one of the cubemap skyboxes of assets/skyboxes/faces/sample by the name of its folder
void load_sample_skybox(Core* engine, const std::string& name);
