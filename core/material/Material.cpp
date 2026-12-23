/*
 * Material.cpp
 * This file implements the Material class, which describes how the surface of an object is shaded: the shader
 * program that draws it, the values of the shader's material parameters (e.g., the shininess), and the textures
 * of its texture slots (e.g., the albedo map). Materials are assets, shared by every object that uses them,
 * and objects can override parameters for themselves, except the ones that the material blocks. The color and the
 * opacity of what a material draws are two of its parameters. A material loaded from a descriptor file (or saved to
 * one) remembers its file, so that it can be saved again or reloaded (see Material_Library).
 */

#include "Material.h"

#include "../shader/Shader.h"
#include "../texture/Texture.h"
#include "../utils/string/String_Utils.h"

#include <algorithm>
#include <optional>
#include <string_view>
#include <type_traits>
#include <utility>

namespace
{
	// Returns the zero value of a material parameter of the given OpenGL type, or an empty optional if a material
	// parameter cannot have that type (it is not a float, a boolean, or a vector of 2, 3, or 4 floats)
	std::optional<Material_Value> get_zero_value(GLenum type)
	{
		switch (type)
		{
			case GL_FLOAT: return Material_Value{ 0.0f };
			case GL_BOOL: return Material_Value{ false };
			case GL_FLOAT_VEC2: return Material_Value{ glm::vec2{ 0.0f } };
			case GL_FLOAT_VEC3: return Material_Value{ glm::vec3{ 0.0f } };
			case GL_FLOAT_VEC4: return Material_Value{ glm::vec4{ 0.0f } };
			default: return std::nullopt;
		}
	}

	// Returns true if a value can be set to a material parameter of the given OpenGL type. Types that a material
	// parameter cannot have are not checked
	bool has_parameter_type(const Material_Value& value, GLenum type)
	{
		const auto zero_value = get_zero_value(type);
		return !zero_value || zero_value->index() == value.index();
	}

	// Returns the default value of a material parameter of the given OpenGL type: the one that is given for its name, if
	// it has that type, or else its zero value. Returns an empty optional if a material parameter cannot have the type
	std::optional<Material_Value> get_default_value(const std::string& parameter_name, GLenum type, const Material_Parameters& defaults)
	{
		const auto zero_value = get_zero_value(type);
		if (!zero_value)
			return std::nullopt;
		const auto given = defaults.find(parameter_name);
		if (given != defaults.end() && given->second.index() == zero_value->index())
			return given->second;
		return zero_value;
	}

	// Returns the name of the material parameter that a uniform sets (its member of the u_material struct, e.g.,
	// "shininess" for "u_material.shininess"), or an empty string if the uniform does not set a material parameter
	std::string get_parameter_name(const std::string& uniform_name, const std::vector<std::string>& texture_slots)
	{
		const std::string_view prefix{ Material::UNIFORM_PREFIX };
		if (!uniform_name.starts_with(prefix))
			return {};
		// only the members of the struct (not the elements of an array member, nor the members of a nested struct)
		std::string parameter_name = uniform_name.substr(prefix.size());
		if (!String_Utils::is_glsl_identifier(parameter_name))
			return {};
		// the samplers of the texture slots and their has_<slot> booleans are set from the textures of the material
		for (const auto& slot : texture_slots)
			if (parameter_name == slot || parameter_name == "has_" + slot)
				return {};
		return parameter_name;
	}
}

// Constructors
// ------------
Material::Material(
	const std::string&         name,
	std::shared_ptr<Shader>    shader,
	const Material_Parameters& parameters,
	bool                       supports_instancing) :
	name{ name },
	shader{ std::move(shader) },
	parameters{ parameters },
	supports_instancing{ supports_instancing }
{}

// Public Static Methods
// ---------------------
Material_Parameters Material::get_shader_parameters(
	const std::map<std::string, unsigned int>& uniforms,
	const std::vector<std::string>&            texture_slots,
	const Material_Parameters&                 parameter_defaults)
{
	Material_Parameters shader_parameters;
	for (const auto& [uniform_name, type] : uniforms)
	{
		const std::string parameter_name = get_parameter_name(uniform_name, texture_slots);
		if (parameter_name.empty())
			continue;
		if (const auto default_value = get_default_value(parameter_name, type, parameter_defaults))
			shader_parameters[parameter_name] = *default_value;
	}
	return shader_parameters;
}

Material_Parameters Material::get_shader_parameters(const Shader& shader)
{
	return get_shader_parameters(shader.get_uniforms(), shader.get_texture_slots(), shader.get_parameter_defaults());
}

bool Material::is_material_shader(const std::map<std::string, unsigned int>& uniforms)
{
	return std::any_of(uniforms.begin(), uniforms.end(), [](const auto& uniform) { return uniform.first.starts_with(UNIFORM_PREFIX); });
}

bool Material::is_material_shader(const Shader& shader)
{
	return is_material_shader(shader.get_uniforms());
}

// Public Methods
// --------------
void Material::apply() const
{
	if (shader)
		apply_to(*shader);
}

void Material::apply(const Material_Parameters& parameters) const
{
	if (shader)
		apply_to(*shader, parameters);
}

void Material::apply_to(const Shader& program) const
{
	if (!shader)
		return;
	apply_to(program, parameters);
	const auto& slots = program.get_texture_slots();

	// set the parameters of the shader that the material does not have to their default values
	for (const auto& [uniform_name, type] : program.get_uniforms())
	{
		const std::string parameter_name = get_parameter_name(uniform_name, slots);
		if (parameter_name.empty())
			continue;
		const auto parameter = parameters.find(parameter_name);
		if (parameter != parameters.end() && has_parameter_type(parameter->second, type))
			continue; // already set with the material's value
		if (const auto default_value = get_default_value(parameter_name, type, program.get_parameter_defaults()))
			set_uniform(program, uniform_name, *default_value);
	}

	// bind the texture of each texture slot of the shader to the unit of the slot (or no texture, if the material
	// has none for it), and tell the shader which slots have a texture
	for (GLuint unit = 0; unit < slots.size(); ++unit)
	{
		const std::string& slot        = slots[unit];
		const auto         it          = textures.find(slot);
		const bool         has_texture = it != textures.end() && it->second;
		if (has_texture)
			it->second->bind(unit);
		else
		{
			glActiveTexture(GL_TEXTURE0 + unit);
			glBindTexture(GL_TEXTURE_2D, 0);
		}
		program.set_int(UNIFORM_PREFIX + slot, static_cast<GLint>(unit));
		program.set_bool(std::string(UNIFORM_PREFIX) + "has_" + slot, has_texture);
	}
	glActiveTexture(GL_TEXTURE0); // leave the first unit active, as the rest of the renderer expects
}

void Material::apply_to(const Shader& program, const Material_Parameters& parameters) const
{
	if (!shader)
		return;

	const auto& uniforms = program.get_uniforms();
	for (const auto& [parameter_name, value] : parameters)
	{
		const std::string uniform_name = UNIFORM_PREFIX + parameter_name;
		// OpenGL would refuse a value of another type, and the uniform would keep the value of the previous draw call
		const auto uniform = uniforms.find(uniform_name);
		if (uniform != uniforms.end() && !has_parameter_type(value, uniform->second))
			continue;
		set_uniform(program, uniform_name, value);
	}
}

Material_Parameters Material::get_allowed_overrides(const Material_Parameters& overrides) const
{
	Material_Parameters allowed_overrides = overrides;
	std::erase_if(allowed_overrides, [this](const auto& override_entry) { return !is_override_allowed(override_entry.first); });
	return allowed_overrides;
}

glm::vec3 Material::get_color(const Material_Parameters& overrides) const
{
	return get_value_in_effect(COLOR_PARAMETER, overrides, glm::vec3{ 1.0f });
}

float Material::get_opacity(const Material_Parameters& overrides) const
{
	return get_value_in_effect(OPACITY_PARAMETER, overrides, 1.0f);
}

std::vector<Opacity_Map> Material::get_opacity_maps() const
{
	std::vector<Opacity_Map> opacity_maps;
	if (!shader)
		return opacity_maps;
	for (const auto& [slot, channel] : shader->get_opacity_channels())
	{
		const auto it = textures.find(slot);
		if (it != textures.end() && it->second && channel >= 0 && channel < 4 && it->second->get_lowest_channel_values()[channel] < 1.0f)
			opacity_maps.push_back(Opacity_Map{ it->second, channel });
	}
	return opacity_maps;
}

Material_Value
Material::get_parameter_value(const std::string& parameter_name, const Material_Value& fallback, const Material_Parameters& overrides) const
{
	// the value that a set of values has for the parameter, if it has the type of the fallback
	const auto find_in = [&](const Material_Parameters& values) -> const Material_Value* {
		const auto it = values.find(parameter_name);
		return it != values.end() && it->second.index() == fallback.index() ? &it->second : nullptr;
	};

	if (is_override_allowed(parameter_name))
		if (const Material_Value* value = find_in(overrides))
			return *value;
	if (const Material_Value* value = find_in(parameters))
		return *value;
	if (shader)
		if (const Material_Value* value = find_in(shader->get_parameter_defaults()))
			return *value;
	return fallback;
}

bool Material::can_instance_overrides(const Material_Parameters& overrides) const
{
	return std::all_of(overrides.begin(), overrides.end(), [this](const auto& override_entry) {
		const std::string& parameter_name = override_entry.first;
		return parameter_name == COLOR_PARAMETER || parameter_name == OPACITY_PARAMETER || !is_override_allowed(parameter_name);
	});
}

// Private Methods
// ---------------
template<typename Type>
Type Material::get_value_in_effect(const std::string& parameter_name, const Material_Parameters& overrides, const Type& fallback) const
{
	// the value of type Type that a set of values has for the parameter, or nullptr
	const auto find_in = [&parameter_name](const Material_Parameters& values) -> const Type* {
		const auto it = values.find(parameter_name);
		return it != values.end() ? std::get_if<Type>(&it->second) : nullptr;
	};

	if (is_override_allowed(parameter_name))
		if (const Type* value = find_in(overrides))
			return *value;
	if (const Type* value = find_in(parameters))
		return *value;
	if (shader)
		if (const Type* value = find_in(shader->get_parameter_defaults()))
			return *value;
	return fallback;
}

void Material::set_uniform(const Shader& program, const std::string& uniform_name, const Material_Value& value)
{
	std::visit(
		[&program, &uniform_name](const auto& typed_value) {
			using Type = std::decay_t<decltype(typed_value)>;
			if constexpr (std::is_same_v<Type, float>)
				program.set_float(uniform_name, typed_value);
			else if constexpr (std::is_same_v<Type, bool>)
				program.set_bool(uniform_name, typed_value);
			else if constexpr (std::is_same_v<Type, glm::vec2>)
				program.set_vec2(uniform_name, typed_value);
			else if constexpr (std::is_same_v<Type, glm::vec3>)
				program.set_vec3(uniform_name, typed_value);
			else if constexpr (std::is_same_v<Type, glm::vec4>)
				program.set_vec4(uniform_name, typed_value);
		},
		value);
}
