/*
 * MaterialTest.cpp
 * This file contains the unit tests of the Material class that do not require an OpenGL context: the material
 * parameters of a shader, found from the active uniforms of its program, with their default values, the parameters and
 * textures of a material, the overrides of its parameters that it allows, the color and the opacity that it draws an
 * object with, and the overrides that instanced rendering can carry.
 */

#include <map>
#include <memory>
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
		{ "u_object_tint", GL_FLOAT_VEC4 },         // not a member of u_material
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
	EXPECT_FALSE(Material::is_material_shader(shader));
}

TEST(MaterialTest, TellsAMaterialShaderByTheMembersOfItsMaterialStruct)
{
	// the active uniforms of a program, by name, with their OpenGL types (typed, since the function has an overload)
	using Uniforms = std::map<std::string, unsigned int>;

	// a parameter, a texture slot alone (its sampler and its flag), and a parameter of a type that is not a parameter's
	// are all members of u_material, which a material sets
	EXPECT_TRUE(Material::is_material_shader(Uniforms{ { "u_model", GL_FLOAT_MAT4 }, { "u_material.color", GL_FLOAT_VEC3 } }));
	EXPECT_TRUE(
		Material::is_material_shader(Uniforms{ { "u_material.albedo_map", GL_SAMPLER_2D }, { "u_material.has_albedo_map", GL_BOOL } }));
	EXPECT_TRUE(Material::is_material_shader(Uniforms{ { "u_material.count", GL_INT } }));

	// the uniforms of the renderer's internal shaders (here, those of the picking and the skybox shaders) are not
	EXPECT_FALSE(Material::is_material_shader(Uniforms{ { "u_model", GL_FLOAT_MAT4 }, { "u_encoded_id", GL_INT } }));
	EXPECT_FALSE(Material::is_material_shader(Uniforms{ { "u_skybox", GL_SAMPLER_CUBE }, { "u_view", GL_FLOAT_MAT4 } }));
	EXPECT_FALSE(Material::is_material_shader(Uniforms{ { "u_materials", GL_FLOAT } })); // the prefix includes the dot
	EXPECT_FALSE(Material::is_material_shader(Uniforms{}));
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

// Color and Opacity
// -----------------
namespace
{
	// A shader that is not compiled (it needs no context), with the parameter defaults that are given
	std::shared_ptr<Shader> make_shader(const Material_Parameters& parameter_defaults)
	{
		auto shader = std::make_shared<Shader>("Test Shader", "test.vert.glsl", "test.frag.glsl");
		shader->set_parameter_defaults(parameter_defaults);
		return shader;
	}
}

TEST(MaterialTest, DrawsAnObjectWhiteAndOpaqueWhenNothingGivesItsColorOrOpacity)
{
	for (const auto& shader : { std::shared_ptr<Shader>{}, make_shader({}) })
	{
		const Material material{ "Test", shader };

		EXPECT_EQ(material.get_color(), glm::vec3{ 1.0f });
		EXPECT_EQ(material.get_opacity(), 1.0f);
	}
}

TEST(MaterialTest, TakesTheColorAndTheOpacityFromTheObjectTheMaterialOrTheShader)
{
	const glm::vec3 shader_color{ 0.1f, 0.2f, 0.3f };
	const glm::vec3 material_color{ 0.4f, 0.5f, 0.6f };
	const glm::vec3 object_color{ 0.7f, 0.8f, 0.9f };
	Material        material{ "Test", make_shader({ { "color", shader_color }, { "opacity", 0.25f } }) };

	// the shader's defaults, and then the material's own values
	EXPECT_EQ(material.get_color(), shader_color);
	EXPECT_EQ(material.get_opacity(), 0.25f);
	material.set_parameter(Material::COLOR_PARAMETER, material_color);
	material.set_parameter(Material::OPACITY_PARAMETER, 0.5f);
	EXPECT_EQ(material.get_color(), material_color);
	EXPECT_EQ(material.get_opacity(), 0.5f);

	// the object's own values, each one alone
	const Material_Parameters overrides{ { "color", object_color }, { "opacity", 0.75f } };
	EXPECT_EQ(material.get_color(overrides), object_color);
	EXPECT_EQ(material.get_opacity(overrides), 0.75f);
	EXPECT_EQ(material.get_color({ { "opacity", 0.75f } }), material_color);
	EXPECT_EQ(material.get_opacity({ { "color", object_color } }), 0.5f);

	// a blocked override is passed over, and the other one still applies
	material.set_is_override_allowed(Material::COLOR_PARAMETER, false);
	EXPECT_EQ(material.get_color(overrides), material_color);
	EXPECT_EQ(material.get_opacity(overrides), 0.75f);
}

TEST(MaterialTest, PassesOverAColorOrAnOpacityOfAnotherType)
{
	const glm::vec3 shader_color{ 0.1f, 0.2f, 0.3f };
	Material        material{ "Test", make_shader({ { "color", shader_color }, { "opacity", 0.25f } }) };
	material.set_parameter(Material::COLOR_PARAMETER, glm::vec4{ 0.5f });
	material.set_parameter(Material::OPACITY_PARAMETER, true);

	const Material_Parameters overrides{ { "color", 0.5f }, { "opacity", glm::vec3{ 0.5f } } };

	EXPECT_EQ(material.get_color(overrides), shader_color);
	EXPECT_EQ(material.get_opacity(overrides), 0.25f);

	const Material other{ "Test", make_shader({ { "color", 1.0f }, { "opacity", glm::vec2{ 0.5f } } }) };
	EXPECT_EQ(other.get_color(), glm::vec3{ 1.0f });
	EXPECT_EQ(other.get_opacity(), 1.0f);
}

TEST(MaterialTest, GivesTheValueOfAnyParameterFromTheObjectTheMaterialOrTheShader)
{
	Material             material{ "Test", make_shader({ { "shininess", 4.0f } }) };
	const Material_Value fallback{ 1.0f };

	// the shader's default, then the material's own value, then the object's
	EXPECT_EQ(material.get_parameter_value("shininess", fallback), Material_Value{ 4.0f });
	material.set_parameter("shininess", 8.0f);
	EXPECT_EQ(material.get_parameter_value("shininess", fallback), Material_Value{ 8.0f });
	EXPECT_EQ(material.get_parameter_value("shininess", fallback, { { "shininess", 16.0f } }), Material_Value{ 16.0f });

	// a blocked override, or one of another type, is passed over
	EXPECT_EQ(material.get_parameter_value("shininess", fallback, { { "shininess", true } }), Material_Value{ 8.0f });
	material.set_is_override_allowed("shininess", false);
	EXPECT_EQ(material.get_parameter_value("shininess", fallback, { { "shininess", 16.0f } }), Material_Value{ 8.0f });

	// nothing gives it: the fallback
	EXPECT_EQ(material.get_parameter_value("roughness", fallback), fallback);
	EXPECT_EQ(material.get_parameter_value("shininess", Material_Value{ glm::vec2{ 0.0f } }), Material_Value{ glm::vec2{ 0.0f } });
}

// Instancing
// ----------
TEST(MaterialTest, CanDrawWithInstancingAnObjectThatOverridesOnlyItsColorAndOpacity)
{
	Material                  material{ "Test", nullptr };
	const Material_Parameters appearance{ { "color", glm::vec3{ 1.0f, 0.0f, 0.0f } }, { "opacity", 0.5f } };
	Material_Parameters       more = appearance;
	more["shininess"]              = 8.0f;

	EXPECT_TRUE(material.can_instance_overrides({}));
	EXPECT_TRUE(material.can_instance_overrides(appearance));
	EXPECT_FALSE(material.can_instance_overrides(more));
	EXPECT_FALSE(material.can_instance_overrides({ { "shininess", 8.0f } }));

	// an override that the material blocks changes nothing, so it does not keep the object from being instanced
	material.set_is_override_allowed("shininess", false);
	EXPECT_TRUE(material.can_instance_overrides(more));
	material.set_is_override_allowed(Material::COLOR_PARAMETER, false);
	EXPECT_TRUE(material.can_instance_overrides(more));
}
