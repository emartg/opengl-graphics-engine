/*
 * ShaderTest.cpp
 * This file contains the unit tests of the Shader class that do not require an OpenGL context: the G-buffer variant of a
 * shader with a G-buffer stage (its name, its stages, and the texture slots and parameter defaults that it shares with the
 * shader). Nothing is compiled, so no OpenGL function is called.
 */

#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "core/shader/Shader.h"

// G-Buffer Variant
// ----------------
TEST(ShaderTest, HasNoGBufferVariantWithoutAGBufferStage)
{
	const Shader shader{ "Test Shader", "test.vert.glsl", "test.frag.glsl" };

	EXPECT_EQ(shader.get_gbuffer_variant(), nullptr);
	EXPECT_TRUE(shader.get_gbuffer_fragment_shader_path().empty());
}

TEST(ShaderTest, GivesTheGBufferVariantTheStagesOfTheShaderAndItsGBufferStage)
{
	Shader shader{ "Test Shader", "test.vert.glsl", "test.geom.glsl", "test.frag.glsl" };
	shader.set_gbuffer_fragment_shader_path("test_gbuffer.frag.glsl");

	const Shader* variant = shader.get_gbuffer_variant();
	ASSERT_NE(variant, nullptr);
	EXPECT_EQ(variant->get_name(), "Test Shader (G-buffer stage)"); // the name that its console messages show
	EXPECT_EQ(variant->get_vertex_shader_path(), "test.vert.glsl");
	EXPECT_EQ(variant->get_geometry_shader_path(), "test.geom.glsl");
	EXPECT_EQ(variant->get_fragment_shader_path(), "test_gbuffer.frag.glsl");
	EXPECT_EQ(variant->get_gbuffer_variant(), nullptr); // a variant has no variant of its own
	EXPECT_EQ(shader.get_gbuffer_fragment_shader_path(), "test_gbuffer.frag.glsl");
	EXPECT_EQ(shader.get_fragment_shader_path(), "test.frag.glsl"); // the shader keeps its own fragment stage
	EXPECT_FALSE(variant->get_last_compile_succeeded());            // nothing is compiled before compile()
}

TEST(ShaderTest, SharesItsTextureSlotsAndParameterDefaultsWithTheGBufferVariant)
{
	const std::vector<std::string> slots{ "albedo_map", "metallic_map" };
	const Material_Parameters      defaults{ { "color", glm::vec3{ 1.0f } }, { "opacity", 1.0f } };

	// set before the G-buffer stage is given
	Shader shader{ "Test Shader", "test.vert.glsl", "test.frag.glsl" };
	shader.set_texture_slots(slots);
	shader.set_parameter_defaults(defaults);
	shader.set_gbuffer_fragment_shader_path("test_gbuffer.frag.glsl");
	ASSERT_NE(shader.get_gbuffer_variant(), nullptr);
	EXPECT_EQ(shader.get_gbuffer_variant()->get_texture_slots(), slots);
	EXPECT_EQ(shader.get_gbuffer_variant()->get_parameter_defaults(), defaults);

	// and changed after it
	const std::vector<std::string> new_slots{ "opacity_map" };
	const Material_Parameters      new_defaults{ { "shininess", 32.0f } };
	shader.set_texture_slots(new_slots);
	shader.set_parameter_defaults(new_defaults);
	EXPECT_EQ(shader.get_gbuffer_variant()->get_texture_slots(), new_slots);
	EXPECT_EQ(shader.get_gbuffer_variant()->get_parameter_defaults(), new_defaults);
}

TEST(ShaderTest, AnEmptyGBufferStageRemovesTheGBufferVariant)
{
	Shader shader{ "Test Shader", "test.vert.glsl", "test.frag.glsl" };
	shader.set_gbuffer_fragment_shader_path("test_gbuffer.frag.glsl");
	ASSERT_NE(shader.get_gbuffer_variant(), nullptr);

	shader.set_gbuffer_fragment_shader_path("");

	EXPECT_EQ(shader.get_gbuffer_variant(), nullptr);
	EXPECT_TRUE(shader.get_gbuffer_fragment_shader_path().empty());
}
