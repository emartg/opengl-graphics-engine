/*
 * Shader.cpp
 * This file implements the Shader class (a derived class of Node),
 * which is used to read, compile, and link shaders to a shader program.
 * It also provides methods to set uniform variables in the shader program,
 * and compiles the G-buffer variant of a shader that has a G-buffer stage.
 */

#include "Shader.h"

#include <algorithm>
#include <utility>

// Constructors
// ------------
Shader::Shader(
	const std::string& name,
	const std::string& vertex_path,
	const std::string& fragment_path,
	const GLboolean    deferred_compilation) :
	Node(name, Node_Type::SHADER), // set the node type to SHADER
	shader_program_id{},           // initialize the id to 0
	vertex_shader_path{ vertex_path },
	geometry_shader_path{ "" },
	fragment_shader_path{ fragment_path }
{
	// compile the shader if deferred_compilation is set to false
	if (!deferred_compilation)
		compile();
}

Shader::Shader(
	const std::string& name,
	const std::string& vertex_path,
	const std::string& geometryPath,
	const std::string& fragment_path,
	const GLboolean    deferred_compilation) :
	Node(name, Node_Type::SHADER), // set the node type to SHADER
	shader_program_id{},           // initialize the id to 0
	vertex_shader_path{ vertex_path },
	geometry_shader_path{ geometryPath },
	fragment_shader_path{ fragment_path }
{
	// compile the shader if deferred_compilation is set to false
	if (!deferred_compilation)
		compile();
}

// Public Methods
// --------------
bool Shader::compile()
{
	const bool program_compiled = compile_program();
	// the G-buffer stage is linked into a program of its own (see get_gbuffer_variant), compiled even if the shader's own
	// program failed, so that each program reports its own errors and keeps its previous version on its own
	const bool gbuffer_variant_compiled = !gbuffer_variant || gbuffer_variant->compile();
	return program_compiled && gbuffer_variant_compiled;
}

void Shader::deallocate_resources()
{
	if (shader_program_id)
		glDeleteProgram(shader_program_id);
	shader_program_id = 0;
	uniforms.clear();
	uniform_locations.clear();
	if (gbuffer_variant)
		gbuffer_variant->deallocate_resources();
}

void Shader::use() const
{
	glUseProgram(shader_program_id);
}

// Setters
// -------
void Shader::set_texture_slots(const std::vector<std::string>& slots)
{
	texture_slots = slots;
	if (gbuffer_variant)
		gbuffer_variant->set_texture_slots(slots);
}

void Shader::set_parameter_defaults(const Material_Parameters& defaults)
{
	parameter_defaults = defaults;
	if (gbuffer_variant)
		gbuffer_variant->set_parameter_defaults(defaults);
}

void Shader::set_gbuffer_fragment_shader_path(const std::string& path)
{
	// a variant compiled from another file is released first (a new one is compiled by the next compile())
	if (gbuffer_variant)
	{
		gbuffer_variant->deallocate_resources();
		gbuffer_variant.reset();
	}
	if (path.empty())
		return;

	// the variant has the same vertex and geometry stages as the shader, so that it draws the same geometry, and the
	// texture slots and parameter defaults of the shader, so that its materials set the same values on it
	gbuffer_variant = std::make_unique<Shader>(name + " (G-buffer stage)", vertex_shader_path, geometry_shader_path, path);
	gbuffer_variant->set_texture_slots(texture_slots);
	gbuffer_variant->set_parameter_defaults(parameter_defaults);
}

// Uniform Setters
// ---------------
void Shader::set_bool(const std::string& name, GLboolean value) const
{
	glUniform1i(get_uniform_location(name), (GLint)value);
}

void Shader::set_int(const std::string& name, GLint value) const
{
	glUniform1i(get_uniform_location(name), value);
}

void Shader::set_float(const std::string& name, GLfloat value) const
{
	glUniform1f(get_uniform_location(name), value);
}

void Shader::set_vec2(const std::string& name, const glm::vec2& vec) const
{
	glUniform2fv(get_uniform_location(name), 1, glm::value_ptr(vec));
}

void Shader::set_vec3(const std::string& name, const glm::vec3& vec) const
{
	glUniform3fv(get_uniform_location(name), 1, glm::value_ptr(vec));
}

void Shader::set_vec4(const std::string& name, const glm::vec4& vec) const
{
	glUniform4fv(get_uniform_location(name), 1, glm::value_ptr(vec));
}

void Shader::set_mat3(const std::string& name, const glm::mat3& mat) const
{
	glUniformMatrix3fv(get_uniform_location(name), 1, GL_FALSE, glm::value_ptr(mat));
}

void Shader::set_mat4(const std::string& name, const glm::mat4& mat) const
{
	glUniformMatrix4fv(get_uniform_location(name), 1, GL_FALSE, glm::value_ptr(mat));
}

// Private Methods
// ---------------
bool Shader::compile_program()
{
	// the result of this compilation (until it succeeds, the shader keeps its previous program, if any)
	last_compile_succeeded = false;

	// load the source code of each stage from its file, resolving the #include directives
	const Shader_Source vertex_shader_source = Shader_Preprocessor::load(vertex_shader_path);
	const Shader_Source geometry_shader_source =
		geometry_shader_path.empty() ? Shader_Source{} : Shader_Preprocessor::load(geometry_shader_path);
	const Shader_Source fragment_shader_source = Shader_Preprocessor::load(fragment_shader_path);
	for (const Shader_Source* source : { &vertex_shader_source, &geometry_shader_source, &fragment_shader_source })
	{
		if (!source->is_valid())
		{ // if a file could not be read, print the error message and return false
			std::cerr << "[ERROR::SHADER::compile_program] Shader file reading error in '" << name << "': " << source->error << std::endl;
			return false;
		}
	}
	// convert strings to GLchar pointers
	const GLchar* vertex_shader_code   = vertex_shader_source.code.c_str();
	const GLchar* geometry_shader_code = nullptr;
	if (!geometry_shader_path.empty())
		geometry_shader_code = geometry_shader_source.code.c_str();
	const GLchar* fragment_shader_code = fragment_shader_source.code.c_str();

	// compile shaders and create shader program
	GLuint vertex_shader{}, geometry_shader{}, fragment_shader{};
	// vertex shader compilation
	vertex_shader = glCreateShader(GL_VERTEX_SHADER);
	glShaderSource(vertex_shader, 1, &vertex_shader_code, NULL);
	glCompileShader(vertex_shader);
	if (!check_compilation_linking_errors(vertex_shader, "VERTEX", vertex_shader_source.files))
	{ // if compilation of the vertex shader failed, delete it and return false
		glDeleteShader(vertex_shader);
		return false;
	}
	// geometry shader compilation (if provided)
	if (!geometry_shader_path.empty())
	{
		geometry_shader = glCreateShader(GL_GEOMETRY_SHADER);
		glShaderSource(geometry_shader, 1, &geometry_shader_code, NULL);
		glCompileShader(geometry_shader);
		if (!check_compilation_linking_errors(geometry_shader, "GEOMETRY", geometry_shader_source.files))
		{ // if compilation of the geometry shader failed, delete the created shaders and return false
			glDeleteShader(vertex_shader);
			glDeleteShader(geometry_shader);
			return false;
		}
	}
	// fragment shader compilation
	fragment_shader = glCreateShader(GL_FRAGMENT_SHADER);
	glShaderSource(fragment_shader, 1, &fragment_shader_code, NULL);
	glCompileShader(fragment_shader);
	if (!check_compilation_linking_errors(fragment_shader, "FRAGMENT", fragment_shader_source.files))
	{ // if compilation of the fragment shader failed, delete the created shaders and return false
		glDeleteShader(vertex_shader);
		if (!geometry_shader_path.empty())
			glDeleteShader(geometry_shader);
		glDeleteShader(fragment_shader);
		return false;
	}
	// shader program
	// (it is linked into a new program, which replaces the current one only if linking succeeds,
	// so that a shader that fails to recompile keeps working with its previous program)
	const GLuint program = glCreateProgram();
	glAttachShader(program, vertex_shader);
	if (!geometry_shader_path.empty())
		glAttachShader(program, geometry_shader);
	glAttachShader(program, fragment_shader);
	glLinkProgram(program);

	// delete the shaders, as they're either linked into the program or no longer needed
	// (they are only flagged for deletion until the program is deleted)
	glDeleteShader(vertex_shader);
	if (!geometry_shader_path.empty())
		glDeleteShader(geometry_shader);
	glDeleteShader(fragment_shader);

	if (!check_compilation_linking_errors(program, "PROGRAM", {}))
	{ // if linking the program failed, delete it and return false
		glDeleteProgram(program);
		return false;
	}

	// read the active uniforms of the new program, with their types (e.g., for the material editor, which lists
	// the material parameters of the shader)
	std::map<std::string, GLenum> program_uniforms;
	GLint                         uniform_count{ 0 }, max_name_length{ 0 };
	glGetProgramiv(program, GL_ACTIVE_UNIFORMS, &uniform_count);
	glGetProgramiv(program, GL_ACTIVE_UNIFORM_MAX_LENGTH, &max_name_length);
	std::vector<GLchar> uniform_name(static_cast<std::size_t>(std::max(max_name_length, 1)));
	for (GLint i = 0; i < uniform_count; ++i)
	{
		GLsizei length{ 0 };
		GLint   size{ 0 };
		GLenum  type{ 0 };
		glGetActiveUniform(
			program,
			static_cast<GLuint>(i),
			static_cast<GLsizei>(uniform_name.size()),
			&length,
			&size,
			&type,
			uniform_name.data());
		program_uniforms[std::string(uniform_name.data(), static_cast<std::size_t>(length))] = type;
	}

	// replace the previous program (if any) with the new one
	if (shader_program_id)
		glDeleteProgram(shader_program_id);
	shader_program_id = program;
	uniforms          = std::move(program_uniforms);
	uniform_locations.clear(); // the locations of the previous program mean nothing in the new one
	last_compile_succeeded = true;
	++compile_count;

	std::cout << "[SUCCESS::SHADER::compile_program] Shader with name '" << name << "' compiled and linked successfully" << std::endl;
	return true; // return true if compilation and linking were successful
}

GLint Shader::get_uniform_location(const std::string& name) const
{
	return uniform_locations.get(name, [this](const std::string& uniform_name) {
		return glGetUniformLocation(shader_program_id, uniform_name.c_str());
	});
}

bool Shader::check_compilation_linking_errors(GLuint shader, std::string type, const std::vector<std::filesystem::path>& files) const
{
	GLint  success;        // variable to store the success status of the compilation/linking process
	GLchar info_log[1024]; // buffer to store the information log in case of errors

	if (type != "PROGRAM")
	{ // if the type is not PROGRAM, it means we are checking a shader, so we check for compilation errors
		glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
		if (!success)
		{ // if compilation failed, retrieve the info log, print it, and return false
			glGetShaderInfoLog(shader, 1024, NULL, info_log);
			std::cerr << "[ERROR::SHADER::check_compilation_linking_errors] Shader compilation error in '" << name << "' of type: " << type
					  << "\n"
					  << info_log << std::endl;
			// list the files of the source, since the messages identify them by their source string number
			// (e.g., "0:12" or "0(12)" is line 12 of file 0, depending on the driver)
			if (files.size() > 1)
			{
				std::cerr << "Source files:" << std::endl;
				for (std::size_t i = 0; i < files.size(); ++i) std::cerr << "  " << i << ": " << files[i].string() << std::endl;
			}
			return false;
		}
	}
	else
	{ // if the type is PROGRAM, it means we are checking a program, so we check for linking errors
		glGetProgramiv(shader, GL_LINK_STATUS, &success);
		if (!success)
		{ // if linking the program failed, retrieve the info log, print it, and return false
			glGetProgramInfoLog(shader, 1024, NULL, info_log);
			std::cerr << "[ERROR::SHADER::check_compilation_linking_errors] Shader linking error in '" << name << "' of type: " << type
					  << "\n"
					  << info_log << std::endl;
			return false;
		}
	}

	return true; // return true if no errors occurred during the compilation/linking process of the shader
}
