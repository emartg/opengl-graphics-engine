/*
 * Shader.h
 * This file defines the Shader class (a derived class of Node),
 * which is used to read, compile, and link shaders to a shader program.
 * It also provides methods to set uniform variables in the shader program.
 * A shader can also have a G-buffer stage: a second fragment stage that writes the surface of each fragment into the
 * G-buffer of deferred shading instead of lighting it, linked with the same vertex (and geometry) stage into a program
 * of its own, which the shader owns as its G-buffer variant.
 */

#pragma once

#include "../Node.h"
#include "Shader_Preprocessor.h"
#include "Uniform_Location_Cache.h"

#include <cstdint>
#include <filesystem>
#include <iostream>
#include <map>
#include <string>
#include <memory>
#include <vector>

#include <glad/glad.h> // holds all OpenGL type declarations
#include <glm/glm.hpp>
#include <glm/gtc/type_ptr.hpp>

class Shader : public Node
{
public:
	// Public Attributes
	// -----------------
	GLuint shader_program_id;

	// Constructors
	// ------------
	// Constructor without geometry shader
	Shader(
		const std::string& name,
		const std::string& vertex_path,
		const std::string& fragment_path,
		const GLboolean    deferred_compilation = true);

	// Constructor with geometry shader
	Shader(
		const std::string& name,
		const std::string& vertex_path,
		const std::string& geometry_path,
		const std::string& fragment_path,
		const GLboolean    deferred_compilation = true);

	// Destructor
	// ----------
	~Shader() = default;

	// Public Methods
	// --------------
	// Loads the shader
	void load() override {}

	// Deallocates all the resources of the shader (its program)
	void deallocate_resources() override;

	// Does not draw anything by default, as a shader program has no visual representation
	virtual void draw() const override {}
	// Does not draw anything by default, as a shader program has no visual representation
	virtual void draw(const Shader& shader) const override {}

	// Compiles the shader from its source files and links it to a shader program, and then its G-buffer variant (if it
	// has one). It can be called again to reload the shader after its files change: each new program replaces the previous
	// one only if compilation and linking succeed, so that a shader with errors keeps working with its previous programs.
	// Returns true if every program of the shader was compiled and linked, false otherwise (get_last_compile_succeeded
	// tells whether the shader's own program was)
	bool compile();

	// Activates the shader program
	void use() const;

	// Getters
	GLuint get_shader_program_id() const { return shader_program_id; }
	bool   get_last_compile_succeeded() const { return last_compile_succeeded; }
	// number of times that the shader's own program was replaced by a new one (0 before it is compiled). It tells that a shader was
	// reloaded, which the identifier of the program does not: OpenGL can give a new program the identifier of a deleted one
	std::uint32_t get_compile_count() const { return compile_count; }
	// names of the texture slots of the shader's materials (samplers of its u_material struct, see Material::apply)
	const std::vector<std::string>& get_texture_slots() const { return texture_slots; }
	// values of the material parameters that a material does not set (the others are zero, see Material::apply)
	const Material_Parameters& get_parameter_defaults() const { return parameter_defaults; }
	// channel (0 to 3, for r, g, b, and a) that the shader reads as opacity, by texture slot: a material with a texture that has
	// a texel below 1 in that channel may be drawn translucent (see Renderer::get_render_path)
	const std::map<std::string, int>& get_opacity_channels() const { return opacity_channels; }
	// active uniforms of the program (those that its stages use), by name (e.g., "u_material.shininess"), with their
	// OpenGL types (e.g., GL_FLOAT). They are read when the program is linked, and are empty before it is compiled
	const std::map<std::string, GLenum>& get_uniforms() const { return uniforms; }
	// G-buffer variant of the shader: a shader named "<name> (G-buffer stage)" with the same vertex and geometry stages, the
	// G-buffer stage as its fragment stage, and the texture slots and parameter defaults of this shader, which compile()
	// compiles with it. It is nullptr if the shader has no G-buffer stage. Materials set their values on it with
	// Material::apply_to (its uniforms are its own, with locations of their own)
	const Shader* get_gbuffer_variant() const { return gbuffer_variant.get(); }
	// path to the G-buffer stage file (empty if the shader has none)
	std::string get_gbuffer_fragment_shader_path() const { return gbuffer_variant ? gbuffer_variant->fragment_shader_path : ""; }

	// Setters
	// (the texture slots and the parameter defaults are also those of the G-buffer variant, if the shader has one)
	void set_texture_slots(const std::vector<std::string>& slots);
	void set_parameter_defaults(const Material_Parameters& defaults);
	void set_opacity_channels(const std::map<std::string, int>& channels) { opacity_channels = channels; }
	// Gives the shader a G-buffer stage, read from the given fragment shader file (see get_gbuffer_variant), or removes it
	// with an empty path (releasing the program of its variant). The variant is compiled by the next compile()
	void set_gbuffer_fragment_shader_path(const std::string& path);

	std::string get_vertex_shader_path() const { return vertex_shader_path; }
	std::string get_geometry_shader_path() const { return geometry_shader_path; }
	std::string get_fragment_shader_path() const { return fragment_shader_path; }

	// Uniform setters
	void set_bool(const std::string& name, GLboolean value) const;
	void set_int(const std::string& name, GLint value) const;
	void set_float(const std::string& name, GLfloat value) const;
	void set_vec2(const std::string& name, const glm::vec2& vec) const;
	void set_vec3(const std::string& name, const glm::vec3& vec) const;
	void set_vec4(const std::string& name, const glm::vec4& vec) const;
	void set_mat3(const std::string& name, const glm::mat3& mat) const;
	void set_mat4(const std::string& name, const glm::mat4& mat) const;

private:
	// Private Attributes
	// ------------------
	std::string vertex_shader_path;   // path to the vertex shader file
	std::string geometry_shader_path; // path to the geometry shader file (optional)
	std::string fragment_shader_path; // path to the fragment shader file

	bool          last_compile_succeeded{ false }; // whether the last compilation (or reload) succeeded
	std::uint32_t compile_count{ 0 };              // number of compilations (and reloads) that succeeded, see get_compile_count

	std::vector<std::string> texture_slots; // names of the texture slots of the shader's materials

	Material_Parameters parameter_defaults; // values of the material parameters that a material does not set

	std::map<std::string, int> opacity_channels; // channel that the shader reads as opacity, by texture slot

	std::map<std::string, GLenum> uniforms; // active uniforms of the program, with their types

	// locations of the uniforms that were set, by name (cleared when the program is replaced or released)
	mutable Uniform_Location_Cache uniform_locations;

	// G-buffer variant of the shader (nullptr if it has no G-buffer stage), see get_gbuffer_variant
	std::unique_ptr<Shader> gbuffer_variant;

	// Private Methods
	// ---------------
	// Compiles the stages of the shader's own program and links them, replacing the previous program only if both succeed
	// (see compile). Returns true if compilation and linking were successful, false otherwise
	bool compile_program();
	// Returns the location of a uniform of the program, which OpenGL is asked for only the first time (-1 if the program has none
	// with that name, which OpenGL ignores when the uniform is set)
	GLint get_uniform_location(const std::string& name) const;
	// Utility method to check for shader compilation/linking errors, printing the files of the source
	// (used to identify the file of each error message) if there are compilation errors.
	// Returns true if there were no compilation/linking errors, false otherwise
	bool check_compilation_linking_errors(GLuint shader, std::string type, const std::vector<std::filesystem::path>& files) const;
};
