/*
 * Object_Parameters.cpp
 * This file implements the Object_Parameters class, which tells what an object can change of the materials that draw it:
 * the material parameters of their shaders, each with the value that the object is drawn with, the value that its
 * material gives, whether the object overrides it, and why it cannot change it, if a material blocks it. It needs no
 * OpenGL context.
 */

#include "Object_Parameters.h"

#include <set>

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
