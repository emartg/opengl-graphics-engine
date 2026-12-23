/*
 * Shader_Library.h
 * This file defines the Shader_Library class, which manages the shader programs of the engine as assets:
 * each program is described by a descriptor file (<name>.shader.json) with its name and the files of its
 * stages, so that shaders are added or changed without modifying the engine's code. The library loads every
 * descriptor of a directory, compiles the programs, finds them by name, and reloads them at runtime.
 *
 * Example of a descriptor (the stage files are relative to the descriptor, and the geometry stage is optional):
 * {
 *     "name": "Skybox Shader",
 *     "vertex": "skybox.vert.glsl",
 *     "fragment": "skybox.frag.glsl"
 * }
 * A shader whose materials have textures lists its texture slots (optional): "textures": [ "albedo_map" ]. Each
 * slot is a sampler of the shader's u_material struct, with a boolean u_material.has_<slot> that tells the shader
 * whether the material has a texture for it (see Material::apply).
 * A shader can also give default values to its material parameters (optional):
 * "parameter_defaults": { "tint": [ 1.0, 1.0, 1.0 ], "strength": 0.5 }. A material that does not set a parameter is
 * drawn with its default, or with zero without one. Each name is a member of the shader's u_material struct, and each
 * value is a number, a boolean, or an array of 2, 3, or 4 numbers, of the type of that member.
 * A shader whose materials can be drawn with deferred shading gives its G-buffer stage (optional):
 * "gbuffer_fragment": "lit_gbuffer.frag.glsl", a fragment stage that writes the surface of each fragment into the
 * G-buffer instead of lighting it, linked with the shader's vertex (and geometry) stage into its G-buffer variant (see
 * Shader::get_gbuffer_variant)
 * A shader whose textures can make a material translucent says which channel of which texture slot it reads as opacity
 * (optional): "opacity_channels": { "opacity_map": "r", "albedo_map": "a" }. Each name is one of its texture slots, and
 * each channel is "r", "g", "b", or "a". An object whose material has a texture with a texel below 1 in such a channel
 * may blend with what is behind it, so it is not drawn through the G-buffer (see Renderer::get_render_path), and the
 * texels below 0.5 let the light through in its shadow (see Renderer::bind_shadow_map_shader)
 */

#pragma once

#include "../material/Material.h"

#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

class Shader;

// Contents of a shader descriptor file, with the paths of the stage files resolved
struct Shader_Descriptor
{
	std::string              name;
	std::filesystem::path    vertex_path;
	std::filesystem::path    geometry_path; // empty if the program has no geometry stage
	std::filesystem::path    fragment_path;
	std::filesystem::path    gbuffer_fragment_path; // empty if the shader has no G-buffer stage
	std::vector<std::string> texture_slots;         // names of the texture slots of the shader's materials (if any)
	Material_Parameters      parameter_defaults;    // values of the parameters that a material does not set (if any)
	// channel (0 to 3, for r, g, b, and a) that the shader reads as opacity, by texture slot (if any)
	std::map<std::string, int> opacity_channels;
};

class Shader_Library
{
public:
	// Public Constants
	// ----------------
	// maximum number of texture slots of a shader (units 0 to 13), so that every shader can also sample the units that the
	// renderer reserves after them, the shadow maps (14) and an environment map (15), within the 16 texture units that OpenGL
	// 4.5 guarantees for a fragment shader (see Renderer::SHADOW_MAP_UNIT and Renderer::ENVIRONMENT_MAP_UNIT)
	static constexpr std::size_t MAX_TEXTURE_SLOTS{ 14 };
	// extension of the shader descriptor files
	static constexpr const char* DESCRIPTOR_EXTENSION{ ".shader.json" };

	// Constructors
	// ------------
	Shader_Library() = default;

	// Destructor
	// ----------
	// releases the programs of the shaders (it must be destroyed while the OpenGL context still exists)
	~Shader_Library();

	// Public Static Methods
	// ---------------------
	// Parses the text of a shader descriptor (JSON), resolving the stage files relative to the given base
	// directory (the directory of the descriptor). Returns the descriptor, or an empty optional (and an error
	// message) if the text is not valid JSON, lacks a required field ("name", "vertex", and "fragment"), or has
	// a field of an invalid type (the optional "geometry" and "gbuffer_fragment" are non-empty strings; the names of
	// "parameter_defaults" are GLSL identifiers, other than the ones of the texture slots and their has_<slot> booleans;
	// the names of "opacity_channels" are texture slots of the descriptor, each with "r", "g", "b", or "a")
	static std::optional<Shader_Descriptor>
	parse_descriptor(const std::string& text, const std::filesystem::path& base_dir, std::string& error);

	// Returns a message for each default of a shader that its parameters cannot use, given the parameters in use of
	// the shader (see Material::get_shader_parameters): a name that is not one of them, or a value of another type.
	// Those defaults have no effect (a parameter of another type than its default keeps its zero value)
	static std::vector<std::string>
	find_unused_defaults(const Material_Parameters& shader_parameters, const Material_Parameters& parameter_defaults);

	// Returns the descriptor files of a directory (not its subdirectories), sorted by file name
	static std::vector<std::filesystem::path> find_descriptor_files(const std::filesystem::path& dir);

	// Public Methods
	// --------------
	// Loads and compiles the shaders of every descriptor file of a directory (it can be called for several
	// directories, e.g., the engine's shaders and an application's own). Shader names must be unique: a descriptor
	// with the name of a shader of the library is ignored. Returns true if every shader was loaded and compiled with its
	// G-buffer stage, false otherwise (the errors are printed, and the shaders whose own program failed are not added; a
	// shader whose G-buffer stage alone failed is added without a G-buffer program, and the result is still false)
	bool load_directory(const std::filesystem::path& dir);

	// Recompiles a shader from its files (see Shader::compile, which keeps the previous programs if it fails).
	// Returns true if the shader exists and was recompiled successfully with its G-buffer stage, false otherwise
	bool reload(const std::string& name);
	// Recompiles every shader from its files, and returns the number of shaders that failed (in their own program or in
	// their G-buffer stage)
	std::size_t reload_all();

	// Releases the programs of every shader and empties the library
	void clear();

	// Getters
	// returns the shader with the given name, or nullptr if there is none
	std::shared_ptr<Shader> get(const std::string& name) const;
	// returns every shader, in loading order
	const std::vector<std::shared_ptr<Shader>>& get_shaders() const { return shaders; }

private:
	// Private Attributes
	// ------------------
	std::vector<std::shared_ptr<Shader>> shaders; // shaders of the library, in loading order
};
