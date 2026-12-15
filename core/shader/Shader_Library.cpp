/*
 * Shader_Library.cpp
 * This file implements the Shader_Library class, which manages the shader programs of the engine as assets:
 * each program is described by a descriptor file (<name>.shader.json) with its name and the files of its
 * stages, so that shaders are added or changed without modifying the engine's code. The library loads every
 * descriptor of a directory, compiles the programs, finds them by name, and reloads them at runtime.
 */

#include "Shader_Library.h"

#include "Shader.h"
#include "../material/Material_Json.h"
#include "../utils/string/String_Utils.h"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <sstream>
#include <system_error>
#include <utility>

#include <nlohmann/json.hpp>

// Destructor
// ----------
Shader_Library::~Shader_Library()
{
	clear();
}

// Public Static Methods
// ---------------------
std::optional<Shader_Descriptor>
Shader_Library::parse_descriptor(const std::string& text, const std::filesystem::path& base_dir, std::string& error)
{
	// parse the text without exceptions (a discarded value means that the text is not valid JSON)
	const nlohmann::json json = nlohmann::json::parse(text, nullptr, false);
	if (json.is_discarded() || !json.is_object())
	{
		error = "The descriptor is not a valid JSON object";
		return std::nullopt;
	}

	// reads a string field (an empty string if it is missing and optional), reporting a missing required
	// field or a field of another type
	auto read_string = [&json, &error](const char* field, bool required, std::string& value) {
		if (!json.contains(field))
		{
			if (required)
				error = std::string("Missing required field \"") + field + "\"";
			return !required;
		}
		if (!json[field].is_string() || json[field].get<std::string>().empty())
		{
			error = std::string("The field \"") + field + "\" must be a non-empty string";
			return false;
		}
		value = json[field].get<std::string>();
		return true;
	};

	std::string name, vertex_file, geometry_file, fragment_file, gbuffer_fragment_file;
	if (!read_string("name", true, name) || !read_string("vertex", true, vertex_file) || !read_string("geometry", false, geometry_file) ||
		!read_string("fragment", true, fragment_file) || !read_string("gbuffer_fragment", false, gbuffer_fragment_file))
		return std::nullopt;

	// optional field: the names of the texture slots (an array of non-empty, unique strings)
	std::vector<std::string> texture_slots;
	if (json.contains("textures"))
	{
		const auto& slots = json["textures"];
		const bool  valid = slots.is_array() && std::all_of(slots.begin(), slots.end(), [](const nlohmann::json& slot) {
							   return slot.is_string() && String_Utils::is_glsl_identifier(slot.get<std::string>());
							});
		if (!valid)
		{ // the slots become the names of members of the shader's u_material struct, so they must be GLSL identifiers
			error = "The field \"textures\" must be an array of GLSL identifiers (e.g., \"albedo_map\")";
			return std::nullopt;
		}
		if (slots.size() > MAX_TEXTURE_SLOTS)
		{
			error = "The field \"textures\" can have at most " + std::to_string(MAX_TEXTURE_SLOTS) + " texture slots";
			return std::nullopt;
		}
		for (const auto& slot : slots)
		{
			if (std::find(texture_slots.begin(), texture_slots.end(), slot.get<std::string>()) != texture_slots.end())
			{
				error = "The texture slot \"" + slot.get<std::string>() + "\" is repeated";
				return std::nullopt;
			}
			texture_slots.push_back(slot.get<std::string>());
		}
	}

	// optional field: the values of the parameters that a material does not set, by name
	Material_Parameters parameter_defaults;
	if (json.contains("parameter_defaults"))
	{
		if (!json["parameter_defaults"].is_object())
		{
			error = "The field \"parameter_defaults\" must be an object with a value for each parameter name";
			return std::nullopt;
		}
		for (const auto& [parameter_name, json_value] : json["parameter_defaults"].items())
		{
			// a parameter is a member of the shader's u_material struct, other than the members of the texture slots
			const bool is_slot_member = std::any_of(texture_slots.begin(), texture_slots.end(), [&parameter_name](const auto& slot) {
				return parameter_name == slot || parameter_name == "has_" + slot;
			});
			if (!String_Utils::is_glsl_identifier(parameter_name) || is_slot_member)
			{
				error = "The name \"" + parameter_name + "\" of \"parameter_defaults\" is not the name of a parameter";
				return std::nullopt;
			}
			const auto value = Material_Json::to_material_value(json_value);
			if (!value)
			{
				error = "The default of \"" + parameter_name + "\" must be a number, a boolean, or an array of 2, 3, or 4 numbers";
				return std::nullopt;
			}
			parameter_defaults[parameter_name] = *value;
		}
	}

	// optional field: the channel that the shader reads as opacity, by texture slot
	std::map<std::string, int> opacity_channels;
	if (json.contains("opacity_channels"))
	{
		if (!json["opacity_channels"].is_object())
		{
			error =
				"The field \"opacity_channels\" must be an object with a channel for each texture slot (e.g., { \"albedo_map\": \"a\" })";
			return std::nullopt;
		}
		for (const auto& [slot, json_channel] : json["opacity_channels"].items())
		{
			// the channel is read from the texture of the slot, so the slot must be one of the shader's
			if (std::find(texture_slots.begin(), texture_slots.end(), slot) == texture_slots.end())
			{
				error = "The name \"" + slot + "\" of \"opacity_channels\" is not a texture slot of the shader";
				return std::nullopt;
			}
			const std::string channel_names{ "rgba" };
			const std::string channel = json_channel.is_string() ? json_channel.get<std::string>() : std::string{};
			if (channel.size() != 1 || channel_names.find(channel[0]) == std::string::npos)
			{
				error = "The channel of \"" + slot + "\" in \"opacity_channels\" must be \"r\", \"g\", \"b\", or \"a\"";
				return std::nullopt;
			}
			opacity_channels[slot] = static_cast<int>(channel_names.find(channel[0]));
		}
	}

	// resolve the stage files relative to the directory of the descriptor
	Shader_Descriptor descriptor;
	descriptor.name                  = name;
	descriptor.vertex_path           = base_dir / vertex_file;
	descriptor.geometry_path         = geometry_file.empty() ? std::filesystem::path{} : base_dir / geometry_file;
	descriptor.fragment_path         = base_dir / fragment_file;
	descriptor.gbuffer_fragment_path = gbuffer_fragment_file.empty() ? std::filesystem::path{} : base_dir / gbuffer_fragment_file;
	descriptor.texture_slots         = std::move(texture_slots);
	descriptor.parameter_defaults    = std::move(parameter_defaults);
	descriptor.opacity_channels      = std::move(opacity_channels);
	return descriptor;
}

std::vector<std::string>
Shader_Library::find_unused_defaults(const Material_Parameters& shader_parameters, const Material_Parameters& parameter_defaults)
{
	std::vector<std::string> messages;
	for (const auto& [parameter_name, value] : parameter_defaults)
	{
		const auto parameter = shader_parameters.find(parameter_name);
		if (parameter == shader_parameters.end())
			messages.push_back("The shader has no parameter \"" + parameter_name + "\" in use, so its default has no effect");
		else if (parameter->second.index() != value.index())
			messages.push_back("The default of \"" + parameter_name + "\" is not of the type of the parameter, so it has no effect");
	}
	return messages;
}

std::vector<std::filesystem::path> Shader_Library::find_descriptor_files(const std::filesystem::path& dir)
{
	std::vector<std::filesystem::path> files;
	std::error_code                    error; // an inaccessible directory has no descriptors
	for (const auto& entry : std::filesystem::directory_iterator(dir, error))
	{
		const std::string file_name = entry.path().filename().string();
		if (entry.is_regular_file(error) && file_name.ends_with(DESCRIPTOR_EXTENSION))
			files.push_back(entry.path());
	}
	// sort the files, since the order of a directory iteration is unspecified
	std::sort(files.begin(), files.end());
	return files;
}

// Public Methods
// --------------
bool Shader_Library::load_directory(const std::filesystem::path& dir)
{
	const std::vector<std::filesystem::path> files = find_descriptor_files(dir);
	if (files.empty())
	{
		std::cerr << "[ERROR::SHADER_LIBRARY::load_directory] No shader descriptors (*" << DESCRIPTOR_EXTENSION << ") found in "
				  << dir.string() << std::endl;
		return false;
	}

	bool        all_loaded   = true;
	std::size_t loaded_count = 0; // number of shaders loaded from this directory
	std::string gbuffer_names;    // names of the shaders loaded with a G-buffer program, separated by commas
	for (const auto& file : files)
	{
		// read and parse the descriptor
		std::ifstream     stream{ file };
		std::stringstream text;
		text << stream.rdbuf();
		std::string error;
		const auto  descriptor = parse_descriptor(text.str(), file.parent_path(), error);
		if (!descriptor)
		{
			std::cerr << "[ERROR::SHADER_LIBRARY::load_directory] Invalid shader descriptor " << file.string() << ": " << error
					  << std::endl;
			all_loaded = false;
			continue;
		}

		// shader names identify the shaders, so they must be unique
		if (get(descriptor->name))
		{
			std::cerr << "[ERROR::SHADER_LIBRARY::load_directory] A shader named '" << descriptor->name << "' already exists, "
					  << "so the descriptor " << file.string() << " is ignored" << std::endl;
			all_loaded = false;
			continue;
		}

		// create and compile the shader, and add it to the library
		auto shader = std::make_shared<Shader>(
			descriptor->name,
			descriptor->vertex_path.string(),
			descriptor->geometry_path.string(),
			descriptor->fragment_path.string());
		shader->set_texture_slots(descriptor->texture_slots);
		shader->set_parameter_defaults(descriptor->parameter_defaults);
		shader->set_opacity_channels(descriptor->opacity_channels);
		shader->set_gbuffer_fragment_shader_path(descriptor->gbuffer_fragment_path.string());
		const bool compiled = shader->compile();
		if (!shader->get_last_compile_succeeded())
		{
			std::cerr << "[ERROR::SHADER_LIBRARY::load_directory] Failed to compile the shader '" << descriptor->name << "' ("
					  << file.string() << ")" << std::endl;
			all_loaded = false;
			continue;
		}
		if (!compiled)
		{ // the shader's own program works, so its materials can still be drawn without the G-buffer stage
			std::cerr << "[ERROR::SHADER_LIBRARY::load_directory] Failed to compile the G-buffer stage of the shader '" << descriptor->name
					  << "' (" << file.string() << "), so it has no G-buffer program" << std::endl;
			all_loaded = false;
		}
		// a default that no parameter of the compiled program can use is most likely a mistake in the descriptor
		const Material_Parameters shader_parameters = Material::get_shader_parameters(shader->get_uniforms(), shader->get_texture_slots());
		for (const auto& message : find_unused_defaults(shader_parameters, descriptor->parameter_defaults))
			std::cerr << "[WARNING::SHADER_LIBRARY::load_directory] " << descriptor->name << " (" << file.string() << "): " << message
					  << std::endl;
		if (compiled && shader->get_gbuffer_variant())
			gbuffer_names += (gbuffer_names.empty() ? "" : ", ") + descriptor->name;
		shaders.push_back(std::move(shader));
		++loaded_count;
	}

	std::cout << "[INFO::SHADER_LIBRARY::load_directory] Loaded " << loaded_count << " of " << files.size() << " shaders from "
			  << dir.string() << (gbuffer_names.empty() ? "" : " (with a G-buffer stage: " + gbuffer_names + ")") << std::endl;
	return all_loaded;
}

bool Shader_Library::reload(const std::string& name)
{
	const auto shader = get(name);
	if (!shader)
	{
		std::cerr << "[ERROR::SHADER_LIBRARY::reload] Unknown shader '" << name << "'" << std::endl;
		return false;
	}
	return shader->compile();
}

std::size_t Shader_Library::reload_all()
{
	std::size_t failed_count = 0;
	for (const auto& shader : shaders)
		if (!shader->compile())
			++failed_count;
	return failed_count;
}

void Shader_Library::clear()
{
	for (const auto& shader : shaders) shader->deallocate_resources();
	shaders.clear();
}

std::shared_ptr<Shader> Shader_Library::get(const std::string& name) const
{
	auto it = std::find_if(shaders.begin(), shaders.end(), [&name](const auto& shader) { return shader->get_name() == name; });
	return it != shaders.end() ? *it : nullptr;
}
