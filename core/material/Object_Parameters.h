/*
 * Object_Parameters.h
 * This file defines the Object_Parameter struct and the Object_Parameters class, which tell what an object can change of
 * the materials that draw it: the material parameters of their shaders, each with the value that the object is drawn with,
 * the value that its material gives, whether the object overrides it, and why it cannot change it, if a material blocks it.
 * An application draws one control for each parameter of the list, and the control sets or removes the object's override
 * (see Node::set_material_override). The list needs no OpenGL context, so it is unit tested.
 */

#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include "Material.h"

// One parameter of the materials that draw an object
struct Object_Parameter
{
	std::string     name;
	Material_Value  value;                  // the value that the object is drawn with (its override, if the material allows it)
	Material_Value  material_value;         // the value that the material gives, without the object's override
	const Material* material{ nullptr };    // the material whose value is shown: the first that lets the object change the parameter
	bool            is_overridden{ false }; // whether the object has its own value, and the material allows it
	std::string     disabled_reason;        // why the object cannot change the parameter (empty if it can)
};

class Object_Parameters
{
public:
	// A material that draws an object, with the material parameters of its shader (see Material::get_shader_parameters)
	struct Source
	{
		const Material*     material;
		Material_Parameters shader_parameters;
	};

	// Public Static Methods
	// ---------------------
	// Returns the parameters of the given sources, each name once, the color and the opacity first and the others sorted by
	// name, given the parameters that the object overrides. The material that a parameter shows is the first whose shader has
	// it and that does not block it; when every material that has it blocks it, the first of them, and the parameter says
	// that it is blocked. The type of a parameter is the one that its shader gives it (an override of another type is
	// passed over, as the renderer does)
	static std::vector<Object_Parameter> get_parameters(const std::vector<Source>& sources, const Material_Parameters& overrides);
	// Returns the same for materials, finding the parameters of each one's shader (the shader must be compiled to have
	// them; a material without a shader has none)
	static std::vector<Object_Parameter>
	get_parameters(const std::vector<std::shared_ptr<Material>>& materials, const Material_Parameters& overrides);
	// Returns how many of the parameters are overridden by the object (and allowed by its materials)
	static std::size_t count_overridden(const std::vector<Object_Parameter>& parameters);
	// Returns true if the value of a parameter is a color (a vector of 3 or 4 floats whose name contains "color"), which an
	// application edits with a color editor and shows in 0 to 255
	static bool is_color(const std::string& parameter_name, const Material_Value& value);
	// Returns the value of a parameter as text for a label: a float with 3 decimals, a boolean as "On" or "Off", a color as
	// its channels from 0 to 255 ("R 204, G 204, B 204", and "A" for a fourth one), and other vectors as their components
	static std::string describe_value(const std::string& parameter_name, const Material_Value& value);
};
