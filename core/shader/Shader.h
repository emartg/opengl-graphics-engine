/*
 * Shader.h
 * This file defines the Shader class (a derived class of Node),
 * which is used to read, compile, and link shaders to a shader program.
 * It also provides methods to set uniform variables in the shader program.
 */

#pragma once

#include "../Node.h"
#include "Shader_Preprocessor.h"
#include "Uniform_Location_Cache.h"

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

	// Compiles the shader from its source files and links it to a shader program. It can be called again
	// to reload the shader after its files change: the new program replaces the previous one only if
	// compilation and linking succeed, so that a shader with errors keeps working with its previous program.
	// Returns true if compilation and linking were successful, false otherwise
	bool compile();

	// Activates the shader program
	void use() const;

	// Getters
	GLuint get_shader_program_id() const { return shader_program_id; }
	bool   get_last_compile_succeeded() const { return last_compile_succeeded; }
	// names of the texture slots of the shader's materials (samplers of its u_material struct, see Material::apply)
	const std::vector<std::string>& get_texture_slots() const { return texture_slots; }
	// values of the material parameters that a material does not set (the others are zero, see Material::apply)
	const Material_Parameters& get_parameter_defaults() const { return parameter_defaults; }
	// active uniforms of the program (those that its stages use), by name (e.g., "u_material.shininess"), with their
	// OpenGL types (e.g., GL_FLOAT). They are read when the program is linked, and are empty before it is compiled
	const std::map<std::string, GLenum>& get_uniforms() const { return uniforms; }

	// Setters
	void        set_texture_slots(const std::vector<std::string>& slots) { texture_slots = slots; }
	void        set_parameter_defaults(const Material_Parameters& defaults) { parameter_defaults = defaults; }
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

	bool last_compile_succeeded{ false }; // whether the last compilation (or reload) succeeded

	std::vector<std::string> texture_slots; // names of the texture slots of the shader's materials

	Material_Parameters parameter_defaults; // values of the material parameters that a material does not set

	std::map<std::string, GLenum> uniforms; // active uniforms of the program, with their types

	// locations of the uniforms that were set, by name (cleared when the program is replaced or released)
	mutable Uniform_Location_Cache uniform_locations;

	// Private Methods
	// ---------------
	// Returns the location of a uniform of the program, which OpenGL is asked for only the first time (-1 if the program has none
	// with that name, which OpenGL ignores when the uniform is set)
	GLint get_uniform_location(const std::string& name) const;
	// Utility method to check for shader compilation/linking errors, printing the files of the source
	// (used to identify the file of each error message) if there are compilation errors.
	// Returns true if there were no compilation/linking errors, false otherwise
	bool check_compilation_linking_errors(GLuint shader, std::string type, const std::vector<std::filesystem::path>& files) const;
};
