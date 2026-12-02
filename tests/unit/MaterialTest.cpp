/*
 * MaterialTest.cpp
 * This file contains the unit tests of the Material class that do not require an OpenGL context: the material
 * parameters of a shader, found from the active uniforms of its program, with their default values, the parameters and
 * textures of a material, and the overrides of its parameters that it allows.
 */

#include <map>
#include <set>
#include <string>
#include <variant>
#include <vector>

#include <gtest/gtest.h>

#include "core/material/Material.h"
#include "core/shader/Shader.h" // OpenGL types (e.g., GL_FLOAT)

// Shader Parameters
// -----------------
TEST(MaterialTest, FindsTheParametersOfAShaderWithTheirZeroValues)
{
	const std::map<std::string, unsigned int> uniforms{
		{ "u_material.shininess", GL_FLOAT }, { "u_material.enabled", GL_BOOL },     { "u_material.offset", GL_FLOAT_VEC2 },
		{ "u_material.tint", GL_FLOAT_VEC3 }, { "u_material.color", GL_FLOAT_VEC4 },
	};

	const Material_Parameters parameters = Material::get_shader_parameters(uniforms, {});

	ASSERT_EQ(parameters.size(), 5u);
	EXPECT_EQ(parameters.at("shininess"), Material_Value{ 0.0f });
	EXPECT_EQ(parameters.at("enabled"), Material_Value{ false });
	EXPECT_EQ(parameters.at("offset"), Material_Value{ glm::vec2{ 0.0f } });
	EXPECT_EQ(parameters.at("tint"), Material_Value{ glm::vec3{ 0.0f } });
	EXPECT_EQ(parameters.at("color"), Material_Value{ glm::vec4{ 0.0f } });
}

TEST(MaterialTest, IgnoresTheUniformsThatAreNotMaterialParameters)
{
	const std::map<std::string, unsigned int> uniforms{
		{ "u_model", GL_FLOAT_MAT4 },               // not a member of u_material
		{ "u_object_albedo", GL_FLOAT_VEC4 },       // not a member of u_material
		{ "u_material.albedo_map", GL_SAMPLER_2D }, // the sampler of a texture slot
		{ "u_material.has_albedo_map", GL_BOOL },   // the flag of a texture slot
		{ "u_material.count", GL_INT },             // a type that a parameter cannot have
		{ "u_material.weights[0]", GL_FLOAT },      // an element of an array member
		{ "u_material.layer.strength", GL_FLOAT },  // a member of a nested struct
		{ "u_material.shininess", GL_FLOAT },       // the only parameter
	};

	const Material_Parameters parameters = Material::get_shader_parameters(uniforms, { "albedo_map" });

	ASSERT_EQ(parameters.size(), 1u);
	EXPECT_TRUE(parameters.contains("shininess"));
}

TEST(MaterialTest, GivesTheParametersTheDefaultsOfTheirTypes)
{
	const std::map<std::string, unsigned int> uniforms{
		{ "u_material.tint", GL_FLOAT_VEC3 },
		{ "u_material.strength", GL_FLOAT },
		{ "u_material.enabled", GL_BOOL },
		{ "u_material.offset", GL_FLOAT_VEC2 },
	};
	const Material_Parameters defaults{
		{ "tint", glm::vec3{ 1.0f, 0.5f, 0.25f } },
		{ "strength", 1.0f },
		{ "enabled", true },
		{ "a_name_that_the_shader_does_not_have", 3.0f }, // it does not become a parameter
	};

	const Material_Parameters parameters = Material::get_shader_parameters(uniforms, {}, defaults);

	ASSERT_EQ(parameters.size(), 4u);
	EXPECT_EQ(parameters.at("tint"), (Material_Value{ glm::vec3{ 1.0f, 0.5f, 0.25f } }));
	EXPECT_EQ(parameters.at("strength"), Material_Value{ 1.0f });
	EXPECT_EQ(parameters.at("enabled"), Material_Value{ true });
	EXPECT_EQ(parameters.at("offset"), Material_Value{ glm::vec2{ 0.0f } }); // without a default, zero
}

TEST(MaterialTest, IgnoresADefaultOfAnotherType)
{
	const std::map<std::string, unsigned int> uniforms{ { "u_material.tint", GL_FLOAT_VEC3 }, { "u_material.strength", GL_FLOAT } };

	const Material_Parameters parameters =
		Material::get_shader_parameters(uniforms, {}, { { "tint", glm::vec4{ 1.0f } }, { "strength", true } });

	EXPECT_EQ(parameters.at("tint"), Material_Value{ glm::vec3{ 0.0f } });
	EXPECT_EQ(parameters.at("strength"), Material_Value{ 0.0f });
}

TEST(MaterialTest, AShaderThatIsNotCompiledHasNoParameters)
{
	const Shader shader{ "Test Shader", "test.vert.glsl", "test.frag.glsl" };

	EXPECT_TRUE(Material::get_shader_parameters(shader).empty());
}

// Parameters and Textures
// -----------------------
TEST(MaterialTest, SetsAndRemovesParametersAndTextures)
{
	Material material{ "Test", nullptr, { { "shininess", 32.0f } } };

	material.set_parameter("shininess", 64.0f);
	material.set_parameter("enabled", true);
	EXPECT_EQ(material.get_parameters().at("shininess"), Material_Value{ 64.0f });
	material.remove_parameter("shininess");
	material.remove_parameter("missing"); // removing a parameter that the material does not have does nothing
	EXPECT_EQ(material.get_parameters().size(), 1u);
	EXPECT_TRUE(material.get_parameters().contains("enabled"));

	material.set_texture("albedo_map", nullptr);
	EXPECT_TRUE(material.get_textures().contains("albedo_map"));
	material.remove_texture("albedo_map");
	EXPECT_TRUE(material.get_textures().empty());
}

// Overrides
// ---------
TEST(MaterialTest, AllowsEveryOverrideUntilItIsBlocked)
{
	Material material{ "Test", nullptr, { { "shininess", 32.0f } } };
	EXPECT_TRUE(material.get_blocked_overrides().empty());
	EXPECT_TRUE(material.is_override_allowed("shininess"));
	EXPECT_TRUE(material.is_override_allowed("a_parameter_that_it_does_not_have"));

	material.set_is_override_allowed("shininess", false);
	material.set_is_override_allowed("shininess", false); // blocking it again changes nothing
	material.set_is_override_allowed("tint", true);       // allowing a parameter that is not blocked changes nothing
	EXPECT_FALSE(material.is_override_allowed("shininess"));
	EXPECT_TRUE(material.is_override_allowed("tint"));
	EXPECT_EQ(material.get_blocked_overrides(), std::set<std::string>{ "shininess" });

	// the block is about the objects: the material's own value can still be changed, and the block does not depend on it
	material.set_parameter("shininess", 64.0f);
	material.remove_parameter("shininess");
	EXPECT_FALSE(material.is_override_allowed("shininess"));

	material.set_is_override_allowed("shininess", true);
	EXPECT_TRUE(material.is_override_allowed("shininess"));
	EXPECT_TRUE(material.get_blocked_overrides().empty());

	material.set_blocked_overrides({ "a", "b" });
	material.set_blocked_overrides({ "c" }); // replaces the previous names
	EXPECT_EQ(material.get_blocked_overrides(), std::set<std::string>{ "c" });
}

TEST(MaterialTest, LeavesOutTheOverridesThatItBlocks)
{
	const Material_Parameters overrides{ { "shininess", 8.0f }, { "tint", glm::vec3{ 1.0f, 0.0f, 0.0f } }, { "enabled", true } };
	Material                  material{ "Test", nullptr };
	EXPECT_EQ(material.get_allowed_overrides(overrides), overrides);

	material.set_blocked_overrides({ "tint", "a_parameter_that_is_not_overridden" });
	const Material_Parameters allowed_overrides = material.get_allowed_overrides(overrides);

	EXPECT_EQ(allowed_overrides, (Material_Parameters{ { "shininess", 8.0f }, { "enabled", true } }));
	EXPECT_EQ(overrides.size(), 3u); // the overrides that were given do not change
	EXPECT_TRUE(material.get_allowed_overrides({}).empty());

	material.set_blocked_overrides({ "shininess", "tint", "enabled" });
	EXPECT_TRUE(material.get_allowed_overrides(overrides).empty());
}
