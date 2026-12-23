/*
 * Material.h
 * This file defines the Material class, which describes how the surface of an object is shaded: the shader
 * program that draws it, the values of the shader's material parameters (e.g., the shininess), and the textures
 * of its texture slots (e.g., the albedo map). Materials are assets, shared by every object that uses them,
 * and objects can override parameters for themselves, except the ones that the material blocks. The color and the
 * opacity of what a material draws are two of its parameters. A material loaded from a descriptor file (or saved to
 * one) remembers its file, so that it can be saved again or reloaded (see Material_Library).
 */

#pragma once

#include <filesystem>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <variant>
#include <vector>

#include <glm/glm.hpp>

class Shader;
class Texture;

// Value of a material parameter, set as a uniform of the shader (float, bool, or vector of floats)
using Material_Value = std::variant<float, bool, glm::vec2, glm::vec3, glm::vec4>;

// Material parameters by name (the name of the uniform without its "u_material." prefix, e.g., "shininess")
using Material_Parameters = std::map<std::string, Material_Value>;

// Material textures by the name of their texture slot (e.g., "albedo_map", see Shader::get_texture_slots)
using Material_Textures = std::map<std::string, std::shared_ptr<Texture>>;

// Texture of a material that makes parts of what it draws translucent or cut out, and the channel (0 to 3, for r, g, b, and a)
// that its shader reads as opacity
struct Opacity_Map
{
	std::shared_ptr<Texture> texture;
	int                      channel{ 0 };
};

// Environment map sampled by a material's shader (as the cubemap u_environment_map, e.g., for reflections)
enum class Environment_Mode
{
	NONE,   // the material does not sample an environment map
	SKYBOX, // the skybox of the scene (cheap, but without the objects of the scene)
	DYNAMIC // a cubemap captured every frame from the position of each object (expensive: 6 scene renders)
};

class Material
{
public:
	// Public Constants
	// ----------------
	// prefix of the uniforms that receive the material parameters (the members of the shader's u_material struct)
	static constexpr const char* UNIFORM_PREFIX{ "u_material." };
	// names of the parameters that give the color (a vec3) and the opacity (a float, from 0 to 1) of what a material
	// draws, which the engine's material shaders declare. Objects override them like any other parameter, and the
	// renderer reads their values to draw the transparent objects apart and to draw objects with instancing
	static constexpr const char* COLOR_PARAMETER{ "color" };
	static constexpr const char* OPACITY_PARAMETER{ "opacity" };
	// default, minimum, and maximum resolution of the faces of the dynamic environment cubemaps
	static constexpr unsigned int DEFAULT_ENVIRONMENT_RESOLUTION{ 512 };
	static constexpr unsigned int MIN_ENVIRONMENT_RESOLUTION{ 16 };
	static constexpr unsigned int MAX_ENVIRONMENT_RESOLUTION{ 4096 };

	// Constructors
	// ------------
	// Creates a material with a name, the shader that draws it, its parameters, and whether its shader supports
	// instanced rendering (drawing many objects with one draw call, with per-instance model matrices, colors, and
	// opacities)
	Material(
		const std::string&         name,
		std::shared_ptr<Shader>    shader,
		const Material_Parameters& parameters          = {},
		bool                       supports_instancing = false);

	// Public Static Methods
	// ---------------------
	// Returns the material parameters of a shader, each with its default value: the members of its u_material struct
	// that are floats, booleans, or vectors of floats, except the samplers of its texture slots and their has_<slot>
	// booleans. They are found from the active uniforms of the shader's program (by name, with their OpenGL types, see
	// Shader::get_uniforms), so a member that the shader does not use is not a parameter. The default value of a
	// parameter is the one that is given for it, if it has the parameter's type (see Shader::get_parameter_defaults),
	// and otherwise its zero value (0, false, or a zero vector)
	static Material_Parameters get_shader_parameters(
		const std::map<std::string, unsigned int>& uniforms,
		const std::vector<std::string>&            texture_slots,
		const Material_Parameters&                 parameter_defaults = {});
	static Material_Parameters get_shader_parameters(const Shader& shader);
	// Returns true if a shader can draw materials, i.e., if its program uses a member of its u_material struct (a parameter,
	// or the sampler or the has_<slot> boolean of a texture slot), which is what a material sets. It is found from the active
	// uniforms of the program (see Shader::get_uniforms), so it does not depend on whether a material uses the shader yet. The
	// renderer's internal shaders (e.g., the picking and skybox shaders) have no such member, and neither has a shader that is
	// not compiled
	static bool is_material_shader(const std::map<std::string, unsigned int>& uniforms);
	static bool is_material_shader(const Shader& shader);

	// Public Methods
	// --------------
	// Sets every parameter of the material as a uniform of its shader (which must be in use), and binds the textures
	// of the shader's texture slots: the slot i uses the texture unit i (set as u_material.<slot>), and the boolean
	// u_material.has_<slot> tells the shader whether the material has a texture for it. The parameters of the shader
	// that the material does not have (or has with a value of another type) are set to their default values, the
	// shader's or else zero (uniforms keep their values until they are set again, so they would otherwise keep the
	// values of the previous material drawn with the same shader)
	void apply() const;
	// Sets the given parameters as uniforms of the material's shader (which must be in use), e.g., the parameters
	// that an object overrides and the material allows (see get_allowed_overrides), after applying the material. A
	// value of another type than its parameter's is passed over
	void apply(const Material_Parameters& parameters) const;
	// Applies the material (see apply) to another program than its shader's, which must be in use: the G-buffer variant
	// of its shader (see Shader::get_gbuffer_variant), whose uniforms, texture slots, and parameter defaults are read
	// from that program. Nothing is set without a shader of the material
	void apply_to(const Shader& program) const;
	// Sets the given parameters as uniforms of another program than the material's shader (see apply_to), e.g., the
	// overrides of an object drawn with the G-buffer variant
	void apply_to(const Shader& program, const Material_Parameters& parameters) const;
	// Returns true if an object can override the parameter with the given name, i.e., if the material does not block it
	bool is_override_allowed(const std::string& parameter_name) const { return !blocked_overrides.contains(parameter_name); }
	// Returns the overrides, among the given ones (e.g., those of an object drawn with the material), of the parameters
	// that the material does not block. The others are left out, so that the object is drawn with the material's values
	Material_Parameters get_allowed_overrides(const Material_Parameters& overrides) const;
	// Returns the color that the material draws an object with, given the parameters that the object overrides: the
	// object's color if the material allows it, else the material's, else the shader's default, else white. A value
	// that is not a vec3 is passed over
	glm::vec3 get_color(const Material_Parameters& overrides = {}) const;
	// Returns the opacity that the material draws an object with, given the parameters that the object overrides: the
	// object's opacity if the material allows it, else the material's, else the shader's default, else 1 (opaque). A
	// value that is not a float is passed over
	float get_opacity(const Material_Parameters& overrides = {}) const;
	// Returns the value that an object is drawn with for a parameter, given the parameters that the object overrides: the
	// object's value if the material allows it, else the material's, else the shader's default, else the fallback. A value
	// of another type than the fallback's is passed over (so the fallback also gives the type of the parameter)
	Material_Value
	get_parameter_value(const std::string& parameter_name, const Material_Value& fallback, const Material_Parameters& overrides = {}) const;
	// Returns true if every override that the material allows, among the given ones, is one that each instance of an
	// instanced draw call carries (the color and the opacity), so that the object can be drawn with instancing
	bool can_instance_overrides(const Material_Parameters& overrides) const;

	// Returns the textures of the material that its shader reads as opacity (see Shader::get_opacity_channels) and that have a texel
	// below 1 in that channel, in the order of the names of their slots: none for a material whose textures are opaque
	std::vector<Opacity_Map> get_opacity_maps() const;

	// Getters
	const std::string&             get_name() const { return name; }
	const std::filesystem::path&   get_file_path() const { return file_path; }
	Environment_Mode               get_environment_mode() const { return environment_mode; }
	unsigned int                   get_environment_resolution() const { return environment_resolution; }
	const std::shared_ptr<Shader>& get_shader() const { return shader; }
	const Material_Parameters&     get_parameters() const { return parameters; }
	const Material_Textures&       get_textures() const { return textures; }
	const std::set<std::string>&   get_blocked_overrides() const { return blocked_overrides; }
	bool                           get_supports_instancing() const { return supports_instancing; }

	// Setters
	void set_name(const std::string& name) { this->name = name; }
	// sets the descriptor file of the material (see Material_Library::save), or no file (an empty path)
	void set_file_path(const std::filesystem::path& file_path) { this->file_path = file_path; }
	void set_parameter(const std::string& parameter_name, const Material_Value& value) { parameters[parameter_name] = value; }
	void remove_parameter(const std::string& parameter_name) { parameters.erase(parameter_name); }
	void set_texture(const std::string& slot, const std::shared_ptr<Texture>& texture) { textures[slot] = texture; }
	void remove_texture(const std::string& slot) { textures.erase(slot); }
	// sets the names of the parameters that objects cannot override (replacing the previous ones)
	void set_blocked_overrides(const std::set<std::string>& parameter_names) { blocked_overrides = parameter_names; }
	// blocks or allows the override of one parameter by objects (every parameter is allowed until it is blocked)
	void set_is_override_allowed(const std::string& parameter_name, bool is_allowed)
	{
		if (is_allowed)
			blocked_overrides.erase(parameter_name);
		else
			blocked_overrides.insert(parameter_name);
	}
	// sets the environment map of the material, and the resolution of the faces of its dynamic cubemaps. Returns false
	// (keeping the current values) if the resolution is outside [MIN_ENVIRONMENT_RESOLUTION, MAX_ENVIRONMENT_RESOLUTION]
	bool set_environment(Environment_Mode mode, unsigned int resolution = DEFAULT_ENVIRONMENT_RESOLUTION)
	{
		if (resolution < MIN_ENVIRONMENT_RESOLUTION || resolution > MAX_ENVIRONMENT_RESOLUTION)
			return false;
		environment_mode       = mode;
		environment_resolution = resolution;
		return true;
	}

private:
	// Private Attributes
	// ------------------
	std::string             name;
	std::filesystem::path   file_path;           // descriptor file of the material (empty if it has none, e.g., a new material)
	std::shared_ptr<Shader> shader;              // shader program that draws the material
	Material_Parameters     parameters;          // values of the material parameters
	Material_Textures       textures;            // textures of the material, by texture slot
	std::set<std::string>   blocked_overrides;   // parameters that objects cannot override
	bool                    supports_instancing; // whether the shader supports instanced rendering
	Environment_Mode        environment_mode{ Environment_Mode::NONE };               // environment map of the shader
	unsigned int            environment_resolution{ DEFAULT_ENVIRONMENT_RESOLUTION }; // resolution of dynamic cubemaps

	// Private Methods
	// ---------------
	// Sets a uniform of a program (which must be in use) with the setter of the value's type
	static void set_uniform(const Shader& program, const std::string& uniform_name, const Material_Value& value);
	// Returns the value of type Type that is in effect for a parameter (see get_color and get_opacity), or the
	// fallback if neither an allowed override, the material, nor the shader's defaults give one
	template<typename Type>
	Type get_value_in_effect(const std::string& parameter_name, const Material_Parameters& overrides, const Type& fallback) const;
};
