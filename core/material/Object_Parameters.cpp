/*
 * Object_Parameters.cpp
 * This file implements the Object_Parameters class, which tells what an object can change of the materials that draw it:
 * the material parameters of their shaders, each with the value that the object is drawn with, the value that its
 * material gives, whether the object overrides it, and why it cannot change it, if a material blocks it. It needs no
 * OpenGL context.
 */

#include "Object_Parameters.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <set>
#include <sstream>
#include <variant>

#include "../shader/Shader.h"

// Public Static Methods
// ---------------------
std::vector<Object_Parameter> Object_Parameters::get_parameters(const std::vector<Source>& sources, const Material_Parameters& overrides)
{
	// every name of the shaders, the color and the opacity first
	std::set<std::string> names;
	for (const auto& source : sources)
		if (source.material)
			for (const auto& [name, value] : source.shader_parameters) names.insert(name);
	std::vector<std::string> ordered_names;
	for (const char* first : { Material::COLOR_PARAMETER, Material::OPACITY_PARAMETER })
		if (names.erase(first) > 0)
			ordered_names.push_back(first);
	ordered_names.insert(ordered_names.end(), names.begin(), names.end());

	std::vector<Object_Parameter> parameters;
	for (const auto& name : ordered_names)
	{
		// the first material that lets the object change the parameter, or else the first that has it
		const Source* shown{ nullptr };
		for (const auto& source : sources)
		{
			if (!source.material || !source.shader_parameters.contains(name))
				continue;
			if (!shown)
				shown = &source;
			if (source.material->is_override_allowed(name))
			{
				shown = &source;
				break;
			}
		}
		if (!shown)
			continue;

		const Material&       material    = *shown->material;
		const Material_Value& fallback    = shown->shader_parameters.at(name);
		const bool            is_allowed  = material.is_override_allowed(name);
		const auto            override_it = overrides.find(name);

		Object_Parameter parameter;
		parameter.name           = name;
		parameter.value          = material.get_parameter_value(name, fallback, overrides);
		parameter.material_value = material.get_parameter_value(name, fallback);
		parameter.material       = &material;
		parameter.is_overridden  = is_allowed && override_it != overrides.end() && override_it->second.index() == fallback.index();
		if (!is_allowed)
			parameter.disabled_reason = "Blocked by the material \"" + material.get_name() + "\"";
		parameters.push_back(std::move(parameter));
	}
	return parameters;
}

std::vector<Object_Parameter>
Object_Parameters::get_parameters(const std::vector<std::shared_ptr<Material>>& materials, const Material_Parameters& overrides)
{
	std::vector<Source> sources;
	for (const auto& material : materials)
		if (material && material->get_shader())
			sources.push_back({ material.get(), Material::get_shader_parameters(*material->get_shader()) });
	return get_parameters(sources, overrides);
}

std::size_t Object_Parameters::count_overridden(const std::vector<Object_Parameter>& parameters)
{
	return static_cast<std::size_t>(
		std::count_if(parameters.begin(), parameters.end(), [](const Object_Parameter& parameter) { return parameter.is_overridden; }));
}

bool Object_Parameters::is_color(const std::string& parameter_name, const Material_Value& value)
{
	return parameter_name.find("color") != std::string::npos &&
		(std::holds_alternative<glm::vec3>(value) || std::holds_alternative<glm::vec4>(value));
}

std::string Object_Parameters::describe_value(const std::string& parameter_name, const Material_Value& value)
{
	std::ostringstream text;
	text << std::fixed << std::setprecision(3);
	// a channel of a color from 0 to 1 as a whole number from 0 to 255
	const auto channel = [](float component) {
		return std::lround(std::clamp(component, 0.0f, 1.0f) * 255.0f);
	};

	if (const auto* float_value = std::get_if<float>(&value))
		text << *float_value;
	else if (const auto* bool_value = std::get_if<bool>(&value))
		text << (*bool_value ? "On" : "Off");
	else if (const auto* vec2_value = std::get_if<glm::vec2>(&value))
		text << vec2_value->x << ", " << vec2_value->y;
	else if (const auto* vec3_value = std::get_if<glm::vec3>(&value))
	{
		if (is_color(parameter_name, value))
			text << "R " << channel(vec3_value->x) << ", G " << channel(vec3_value->y) << ", B " << channel(vec3_value->z);
		else
			text << vec3_value->x << ", " << vec3_value->y << ", " << vec3_value->z;
	}
	else if (const auto* vec4_value = std::get_if<glm::vec4>(&value))
	{
		if (is_color(parameter_name, value))
			text << "R " << channel(vec4_value->x) << ", G " << channel(vec4_value->y) << ", B " << channel(vec4_value->z) << ", A "
				 << channel(vec4_value->w);
		else
			text << vec4_value->x << ", " << vec4_value->y << ", " << vec4_value->z << ", " << vec4_value->w;
	}
	return text.str();
}
