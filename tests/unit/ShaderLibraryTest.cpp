/*
 * ShaderLibraryTest.cpp
 * This file contains the unit tests of the Shader_Library class that do not require an OpenGL context:
 * the parsing of shader descriptors (their G-buffer stage and opacity channels included), the defaults that no parameter can
 * use, the search of descriptor files, and the validity of the descriptors of the engine's own shaders and of the files of their
 * stages.
 */

#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "core/shader/Shader_Library.h"
#include "core/shader/Shader_Preprocessor.h"

namespace fs = std::filesystem;

// Descriptor Parsing
// ------------------
TEST(ShaderLibraryTest, ParsesADescriptorAndResolvesItsFilesRelativeToTheBaseDirectory)
{
	std::string error;
	const auto  descriptor = Shader_Library::parse_descriptor(
		R"({ "name": "Test Shader", "vertex": "test.vert.glsl", "fragment": "test.frag.glsl" })",
		fs::path{ "shaders" },
		error);

	ASSERT_TRUE(descriptor.has_value()) << error;
	EXPECT_EQ(descriptor->name, "Test Shader");
	EXPECT_EQ(descriptor->vertex_path, fs::path("shaders") / "test.vert.glsl");
	EXPECT_EQ(descriptor->fragment_path, fs::path("shaders") / "test.frag.glsl");
	EXPECT_TRUE(descriptor->geometry_path.empty());         // the geometry stage is optional
	EXPECT_TRUE(descriptor->gbuffer_fragment_path.empty()); // and so is the G-buffer stage
	EXPECT_TRUE(descriptor->parameter_defaults.empty());
}

TEST(ShaderLibraryTest, ParsesTheOptionalGeometryStage)
{
	std::string error;
	const auto  descriptor = Shader_Library::parse_descriptor(
		R"({ "name": "Test", "vertex": "a.vert", "geometry": "a.geom", "fragment": "a.frag" })",
		fs::path{ "dir" },
		error);

	ASSERT_TRUE(descriptor.has_value()) << error;
	EXPECT_EQ(descriptor->geometry_path, fs::path("dir") / "a.geom");
}

TEST(ShaderLibraryTest, ParsesTheOptionalGBufferStage)
{
	std::string error;
	const auto  descriptor = Shader_Library::parse_descriptor(
		R"({ "name": "Test", "vertex": "a.vert", "fragment": "a.frag", "gbuffer_fragment": "a_gbuffer.frag" })",
		fs::path{ "dir" },
		error);

	ASSERT_TRUE(descriptor.has_value()) << error;
	EXPECT_EQ(descriptor->gbuffer_fragment_path, fs::path("dir") / "a_gbuffer.frag");
	EXPECT_EQ(descriptor->fragment_path, fs::path("dir") / "a.frag"); // the forward stage is still the fragment stage
}

TEST(ShaderLibraryTest, RejectsAGBufferStageThatIsNotANonEmptyString)
{
	for (const char* stage : { "3", R"("")", "true", R"(["a_gbuffer.frag"])", "null" })
	{
		std::string       error;
		const std::string text =
			std::string(R"({ "name": "T", "vertex": "a.vert", "fragment": "a.frag", "gbuffer_fragment": )") + stage + " }";
		EXPECT_FALSE(Shader_Library::parse_descriptor(text, fs::path{}, error).has_value()) << stage;
		EXPECT_NE(error.find("gbuffer_fragment"), std::string::npos) << error;
	}
}

TEST(ShaderLibraryTest, ParsesTheOptionalTextureSlotsInOrder)
{
	std::string error;
	const auto  descriptor = Shader_Library::parse_descriptor(
		R"({ "name": "T", "vertex": "a.vert", "fragment": "a.frag", "textures": [ "albedo_map", "opacity_map" ] })",
		fs::path{},
		error);

	ASSERT_TRUE(descriptor.has_value()) << error;
	EXPECT_EQ(descriptor->texture_slots, (std::vector<std::string>{ "albedo_map", "opacity_map" }));
}

TEST(ShaderLibraryTest, RejectsInvalidRepeatedOrNonIdentifierTextureSlots)
{
	for (const char* slots : { R"("albedo_map")", "[1]", R"([""])", R"(["albedo_map", "albedo_map"])", R"(["base-color"])", R"(["1map"])" })
	{
		std::string       error;
		const std::string text = std::string(R"({ "name": "T", "vertex": "a.vert", "fragment": "a.frag", "textures": )") + slots + " }";
		EXPECT_FALSE(Shader_Library::parse_descriptor(text, fs::path{}, error).has_value()) << slots;
		EXPECT_FALSE(error.empty());
	}
}

TEST(ShaderLibraryTest, LimitsTheNumberOfTextureSlots)
{
	// builds a descriptor with the given number of texture slots (slot_0, slot_1, ...)
	const auto descriptor_with_slots = [](std::size_t count) {
		std::string slots;
		for (std::size_t i = 0; i < count; ++i) slots += std::string(i > 0 ? ", " : "") + "\"slot_" + std::to_string(i) + "\"";
		return std::string(R"({ "name": "T", "vertex": "a.vert", "fragment": "a.frag", "textures": [ )") + slots + " ] }";
	};

	std::string error;
	EXPECT_TRUE(Shader_Library::parse_descriptor(descriptor_with_slots(Shader_Library::MAX_TEXTURE_SLOTS), fs::path{}, error).has_value())
		<< error;
	EXPECT_FALSE(
		Shader_Library::parse_descriptor(descriptor_with_slots(Shader_Library::MAX_TEXTURE_SLOTS + 1), fs::path{}, error).has_value());
	EXPECT_NE(error.find("at most"), std::string::npos) << error;
}

TEST(ShaderLibraryTest, ParsesTheOptionalParameterDefaults)
{
	std::string error;
	const auto  descriptor = Shader_Library::parse_descriptor(
		R"({ "name": "T", "vertex": "a.vert", "fragment": "a.frag", "textures": [ "albedo_map" ],
		     "parameter_defaults": { "tint": [ 1.0, 0.5, 0.25 ], "strength": 2, "enabled": true, "offset": [ 1, 2 ],
		                             "area": [ 1, 2, 3, 4 ] } })",
		fs::path{},
		error);

	ASSERT_TRUE(descriptor.has_value()) << error;
	EXPECT_EQ(
		descriptor->parameter_defaults,
		(Material_Parameters{ { "tint", glm::vec3{ 1.0f, 0.5f, 0.25f } },
							  { "strength", 2.0f },
							  { "enabled", true },
							  { "offset", glm::vec2{ 1.0f, 2.0f } },
							  { "area", glm::vec4{ 1.0f, 2.0f, 3.0f, 4.0f } } }));
}

TEST(ShaderLibraryTest, RejectsInvalidParameterDefaults)
{
	// a field that is not an object, names that are not the ones of parameters, and values of other types
	for (const char* defaults : { "1",
								  "[ 1.0 ]",
								  R"({ "base-color": 1.0 })",
								  R"({ "1st": 1.0 })",
								  R"({ "albedo_map": 1.0 })",
								  R"({ "has_albedo_map": true })",
								  R"({ "tint": "white" })",
								  R"({ "tint": null })",
								  R"({ "tint": [ 1.0 ] })",
								  R"({ "tint": [ 1, 2, 3, 4, 5 ] })",
								  R"({ "tint": [ 1, "2", 3 ] })",
								  R"({ "tint": { "r": 1 } })" })
	{
		std::string       error;
		const std::string text = std::string(R"({ "name": "T", "vertex": "a.vert", "fragment": "a.frag", "textures": [ "albedo_map" ], )") +
			R"("parameter_defaults": )" + defaults + " }";
		EXPECT_FALSE(Shader_Library::parse_descriptor(text, fs::path{}, error).has_value()) << defaults;
		EXPECT_FALSE(error.empty()) << defaults;
	}
}

TEST(ShaderLibraryTest, ParsesTheOptionalOpacityChannels)
{
	std::string error;
	const auto  descriptor = Shader_Library::parse_descriptor(
		R"({ "name": "T", "vertex": "a.vert", "fragment": "a.frag", "textures": [ "albedo_map", "mask_map", "opacity_map" ],
		     "opacity_channels": { "albedo_map": "a", "mask_map": "g", "opacity_map": "r" } })",
		fs::path{},
		error);

	ASSERT_TRUE(descriptor.has_value()) << error;
	EXPECT_EQ(descriptor->opacity_channels, (std::map<std::string, int>{ { "albedo_map", 3 }, { "mask_map", 1 }, { "opacity_map", 0 } }));

	// without the field, the shader reads no opacity from its textures
	const auto without =
		Shader_Library::parse_descriptor(R"({ "name": "T", "vertex": "a.vert", "fragment": "a.frag" })", fs::path{}, error);
	ASSERT_TRUE(without.has_value()) << error;
	EXPECT_TRUE(without->opacity_channels.empty());
}

TEST(ShaderLibraryTest, RejectsInvalidOpacityChannels)
{
	// a field that is not an object, a name that is not a texture slot of the shader, and channels that are not r, g, b, or a
	for (const char* channels : { R"("a")",
								  R"([ "albedo_map" ])",
								  R"({ "normal_map": "a" })",
								  R"({ "albedo_map": "alpha" })",
								  R"({ "albedo_map": "A" })",
								  R"({ "albedo_map": "x" })",
								  R"({ "albedo_map": "" })",
								  R"({ "albedo_map": 3 })",
								  R"({ "albedo_map": null })" })
	{
		std::string       error;
		const std::string text = std::string(R"({ "name": "T", "vertex": "a.vert", "fragment": "a.frag", "textures": [ "albedo_map" ], )") +
			R"("opacity_channels": )" + channels + " }";
		EXPECT_FALSE(Shader_Library::parse_descriptor(text, fs::path{}, error).has_value()) << channels;
		EXPECT_NE(error.find("opacity_channels"), std::string::npos) << error;
	}
}

TEST(ShaderLibraryTest, ReportsTheDefaultsThatNoParameterCanUse)
{
	const Material_Parameters shader_parameters{ { "strength", 0.0f }, { "tint", glm::vec3{ 0.0f } } };

	EXPECT_TRUE(Shader_Library::find_unused_defaults(shader_parameters, {}).empty());
	EXPECT_TRUE(Shader_Library::find_unused_defaults(shader_parameters, { { "tint", glm::vec3{ 1.0f } } }).empty());

	const auto messages = Shader_Library::find_unused_defaults(shader_parameters, { { "missing", 1.0f }, { "tint", glm::vec4{ 1.0f } } });

	ASSERT_EQ(messages.size(), 2u);
	EXPECT_NE(messages[0].find("missing"), std::string::npos) << messages[0];
	EXPECT_NE(messages[1].find("tint"), std::string::npos) << messages[1];
}

TEST(ShaderLibraryTest, RejectsInvalidJson)
{
	std::string error;
	EXPECT_FALSE(Shader_Library::parse_descriptor(R"({ "name": "Test", )", fs::path{}, error).has_value());
	EXPECT_FALSE(error.empty());
}

TEST(ShaderLibraryTest, RejectsAJsonValueThatIsNotAnObject)
{
	std::string error;
	EXPECT_FALSE(Shader_Library::parse_descriptor(R"(["name", "vertex", "fragment"])", fs::path{}, error).has_value());
	EXPECT_FALSE(error.empty());
}

TEST(ShaderLibraryTest, RejectsADescriptorWithoutARequiredField)
{
	for (const char* field : { "name", "vertex", "fragment" })
	{
		// build a descriptor with every required field except one
		std::string text = "{";
		for (const char* other : { "name", "vertex", "fragment" })
			if (std::string(other) != field)
				text += std::string(text.size() > 1 ? ", " : "") + "\"" + other + "\": \"value\"";
		text += "}";

		std::string error;
		EXPECT_FALSE(Shader_Library::parse_descriptor(text, fs::path{}, error).has_value()) << text;
		EXPECT_NE(error.find(field), std::string::npos) << error;
	}
}

TEST(ShaderLibraryTest, RejectsFieldsThatAreNotNonEmptyStrings)
{
	std::string error;
	EXPECT_FALSE(Shader_Library::parse_descriptor(R"({ "name": 1, "vertex": "a", "fragment": "b" })", fs::path{}, error).has_value());
	EXPECT_NE(error.find("name"), std::string::npos);
	EXPECT_FALSE(Shader_Library::parse_descriptor(R"({ "name": "a", "vertex": "", "fragment": "b" })", fs::path{}, error).has_value());
	EXPECT_NE(error.find("vertex"), std::string::npos);
}

// Descriptor Files
// ----------------
TEST(ShaderLibraryTest, FindsOnlyTheDescriptorFilesOfADirectorySorted)
{
	const fs::path dir = fs::temp_directory_path() / "engine_unit_tests_FindsOnlyTheDescriptorFilesOfADirectorySorted";
	fs::remove_all(dir);
	fs::create_directories(dir / "nested");
	for (const char* file : { "b.shader.json", "a.shader.json", "c.vert.glsl", "settings.json", "nested/d.shader.json" })
		std::ofstream{ dir / file } << "{}";

	const auto files = Shader_Library::find_descriptor_files(dir);

	ASSERT_EQ(files.size(), 2u);
	EXPECT_EQ(files[0].filename(), "a.shader.json");
	EXPECT_EQ(files[1].filename(), "b.shader.json");

	std::error_code error;
	fs::remove_all(dir, error);
}

TEST(ShaderLibraryTest, FindsNoDescriptorFilesInAMissingDirectory)
{
	EXPECT_TRUE(Shader_Library::find_descriptor_files(fs::temp_directory_path() / "engine_unit_tests_missing_directory").empty());
}

// Engine Shaders
// --------------
TEST(ShaderLibraryTest, TheEngineMaterialShadersDefaultToAnOpaqueWhite)
{
	for (const char* file_name : { "lit.shader.json", "reflective.shader.json", "refractive.shader.json" })
	{
		const fs::path    file = fs::path{ ENGINE_UNIT_TESTS_RESOURCES_DIR } / "shaders" / file_name;
		std::ifstream     stream{ file };
		std::stringstream text;
		text << stream.rdbuf();

		std::string error;
		const auto  descriptor = Shader_Library::parse_descriptor(text.str(), file.parent_path(), error);

		ASSERT_TRUE(descriptor.has_value()) << file << ": " << error;
		EXPECT_EQ(descriptor->parameter_defaults, (Material_Parameters{ { "color", glm::vec3{ 1.0f } }, { "opacity", 1.0f } }))
			<< file_name;
	}
}

TEST(ShaderLibraryTest, TheEngineShaderDescriptorsAreValidAndTheirFilesExist)
{
	const fs::path shaders_dir = fs::path{ ENGINE_UNIT_TESTS_RESOURCES_DIR } / "shaders";
	const auto     files       = Shader_Library::find_descriptor_files(shaders_dir);
	ASSERT_FALSE(files.empty());

	std::set<std::string> names;
	for (const auto& file : files)
	{
		std::ifstream     stream{ file };
		std::stringstream text;
		text << stream.rdbuf();

		std::string error;
		const auto  descriptor = Shader_Library::parse_descriptor(text.str(), file.parent_path(), error);
		ASSERT_TRUE(descriptor.has_value()) << file << ": " << error;

		EXPECT_TRUE(names.insert(descriptor->name).second) << "Duplicate shader name: " << descriptor->name;
		EXPECT_TRUE(fs::exists(descriptor->vertex_path)) << descriptor->vertex_path;
		EXPECT_TRUE(fs::exists(descriptor->fragment_path)) << descriptor->fragment_path;
		if (!descriptor->geometry_path.empty())
			EXPECT_TRUE(fs::exists(descriptor->geometry_path)) << descriptor->geometry_path;
		if (!descriptor->gbuffer_fragment_path.empty())
			EXPECT_TRUE(fs::exists(descriptor->gbuffer_fragment_path)) << descriptor->gbuffer_fragment_path;
	}
}

TEST(ShaderLibraryTest, OnlyTheEngineLitShaderHasAGBufferStage)
{
	// the materials of a shader with a G-buffer stage can be drawn through the G-buffer, so the shaders that cannot
	// (the reflective and refractive ones, which sample an environment map without lighting) must not declare one
	for (const auto& file : Shader_Library::find_descriptor_files(fs::path{ ENGINE_UNIT_TESTS_RESOURCES_DIR } / "shaders"))
	{
		std::ifstream     stream{ file };
		std::stringstream text;
		text << stream.rdbuf();

		std::string error;
		const auto  descriptor = Shader_Library::parse_descriptor(text.str(), file.parent_path(), error);
		ASSERT_TRUE(descriptor.has_value()) << file << ": " << error;

		if (file.filename() == "lit.shader.json")
			EXPECT_EQ(descriptor->gbuffer_fragment_path.filename(), "lit_gbuffer.frag.glsl");
		else
			EXPECT_TRUE(descriptor->gbuffer_fragment_path.empty()) << file;
	}
}

TEST(ShaderLibraryTest, TheEngineLitShaderReadsOpacityFromItsAlbedoAndOpacityMaps)
{
	// the channels that lit_material.glsl reads as opacity (get_opacity_component), so that an object whose maps have translucent
	// texels is drawn forward, where it can blend; the other shaders of the engine read no opacity from a texture
	for (const auto& file : Shader_Library::find_descriptor_files(fs::path{ ENGINE_UNIT_TESTS_RESOURCES_DIR } / "shaders"))
	{
		std::ifstream     stream{ file };
		std::stringstream text;
		text << stream.rdbuf();

		std::string error;
		const auto  descriptor = Shader_Library::parse_descriptor(text.str(), file.parent_path(), error);
		ASSERT_TRUE(descriptor.has_value()) << file << ": " << error;

		if (file.filename() == "lit.shader.json")
			EXPECT_EQ(descriptor->opacity_channels, (std::map<std::string, int>{ { "albedo_map", 3 }, { "opacity_map", 0 } }));
		else
			EXPECT_TRUE(descriptor->opacity_channels.empty()) << file;
	}
}

TEST(ShaderLibraryTest, TheEngineShaderStagesLoadWithTheirIncludes)
{
	const fs::path shaders_dir = fs::path{ ENGINE_UNIT_TESTS_RESOURCES_DIR } / "shaders";
	const auto     files       = Shader_Library::find_descriptor_files(shaders_dir);
	ASSERT_FALSE(files.empty());

	for (const auto& file : files)
	{
		std::ifstream     stream{ file };
		std::stringstream text;
		text << stream.rdbuf();

		std::string error;
		const auto  descriptor = Shader_Library::parse_descriptor(text.str(), file.parent_path(), error);
		ASSERT_TRUE(descriptor.has_value()) << file << ": " << error;

		// every stage, with the files that it includes, loads as the shader library compiles it (a missing or
		// malformed include would only fail when the program is compiled, which needs an OpenGL context)
		std::vector<fs::path> stage_paths{ descriptor->vertex_path, descriptor->fragment_path };
		if (!descriptor->geometry_path.empty())
			stage_paths.push_back(descriptor->geometry_path);
		if (!descriptor->gbuffer_fragment_path.empty())
			stage_paths.push_back(descriptor->gbuffer_fragment_path);
		for (const auto& stage_path : stage_paths)
		{
			const Shader_Source source = Shader_Preprocessor::load(stage_path);
			EXPECT_TRUE(source.is_valid()) << stage_path << ": " << source.error;
		}
	}
}
