/*
 * ObjectParametersTest.cpp
 * This file contains the unit tests of the Object_Parameters class, which lists what an object can change of the
 * materials that draw it: the order of the parameters, the value that the object is drawn with and the one of its
 * material, the overrides, the materials that block a parameter, and the parameters of several materials. They need no
 * OpenGL context: the parameters of the shaders are given.
 */

#include <memory>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "core/material/Material.h"
#include "core/material/Object_Parameters.h"

namespace
{
	// The parameters of a shader: the color, the opacity, the shininess, and a flag
	Material_Parameters shader_parameters()
	{
		return { { "color", glm::vec3{ 1.0f } }, { "opacity", 1.0f }, { "shininess", 32.0f }, { "double_sided", false } };
	}

	// The parameters of materials whose shaders have the given parameters (a brace list would be ambiguous with the overload
	// for materials)
	std::vector<Object_Parameter> from_sources(const std::vector<Object_Parameters::Source>& sources, const Material_Parameters& overrides)
	{
		return Object_Parameters::get_parameters(sources, overrides);
	}

	const Object_Parameter* find(const std::vector<Object_Parameter>& parameters, const std::string& name)
	{
		for (const auto& parameter : parameters)
			if (parameter.name == name)
				return &parameter;
		return nullptr;
	}
}

TEST(ObjectParametersTest, ListsTheColorAndTheOpacityFirstAndTheOthersByName)
{
	const Material material{ "Test", nullptr };

	const auto parameters = from_sources({ { &material, shader_parameters() } }, {});

	ASSERT_EQ(parameters.size(), 4u);
	EXPECT_EQ(parameters[0].name, "color");
	EXPECT_EQ(parameters[1].name, "opacity");
	EXPECT_EQ(parameters[2].name, "double_sided");
	EXPECT_EQ(parameters[3].name, "shininess");
}

TEST(ObjectParametersTest, ListsNothingWithoutMaterialsOrParameters)
{
	const Material material{ "Test", nullptr };

	EXPECT_TRUE(from_sources(std::vector<Object_Parameters::Source>{}, {}).empty());
	EXPECT_TRUE(from_sources(std::vector<Object_Parameters::Source>{ { &material, {} } }, {}).empty());
	EXPECT_TRUE(from_sources(std::vector<Object_Parameters::Source>{ { nullptr, shader_parameters() } }, {}).empty());
	// a material without a shader has no parameters
	EXPECT_TRUE(
		Object_Parameters::get_parameters(std::vector<std::shared_ptr<Material>>{ std::make_shared<Material>("Test", nullptr) }, {})
			.empty());
}

TEST(ObjectParametersTest, ShowsTheValueOfTheMaterialWhenTheObjectHasNoOverride)
{
	Material material{ "Test", nullptr };
	material.set_parameter("shininess", 8.0f);

	const auto parameters = from_sources({ { &material, shader_parameters() } }, {});

	const Object_Parameter* shininess = find(parameters, "shininess");
	ASSERT_NE(shininess, nullptr);
	EXPECT_EQ(shininess->value, Material_Value{ 8.0f });
	EXPECT_EQ(shininess->material_value, Material_Value{ 8.0f });
	EXPECT_FALSE(shininess->is_overridden);
	EXPECT_TRUE(shininess->disabled_reason.empty());
	EXPECT_EQ(shininess->material, &material);
	// a parameter that the material does not set has the value that its shader gives it
	EXPECT_EQ(find(parameters, "opacity")->value, Material_Value{ 1.0f });
}

TEST(ObjectParametersTest, ShowsTheOverrideOfTheObjectAndTheValueOfTheMaterialApart)
{
	Material material{ "Test", nullptr };
	material.set_parameter("shininess", 8.0f);

	const auto parameters = from_sources({ { &material, shader_parameters() } }, { { "shininess", 64.0f } });

	const Object_Parameter* shininess = find(parameters, "shininess");
	ASSERT_NE(shininess, nullptr);
	EXPECT_EQ(shininess->value, Material_Value{ 64.0f });
	EXPECT_EQ(shininess->material_value, Material_Value{ 8.0f });
	EXPECT_TRUE(shininess->is_overridden);
	EXPECT_FALSE(find(parameters, "opacity")->is_overridden);
}

TEST(ObjectParametersTest, PassesOverAnOverrideOfAnotherType)
{
	const Material material{ "Test", nullptr };

	const auto parameters = from_sources({ { &material, shader_parameters() } }, { { "shininess", true } });

	const Object_Parameter* shininess = find(parameters, "shininess");
	ASSERT_NE(shininess, nullptr);
	EXPECT_EQ(shininess->value, Material_Value{ 32.0f });
	EXPECT_FALSE(shininess->is_overridden);
}

TEST(ObjectParametersTest, ShowsABlockedParameterWithTheMaterialValueAndTheReason)
{
	Material material{ "Glass", nullptr };
	material.set_parameter("shininess", 8.0f);
	material.set_is_override_allowed("shininess", false);

	const auto parameters = from_sources({ { &material, shader_parameters() } }, { { "shininess", 64.0f } });

	const Object_Parameter* shininess = find(parameters, "shininess");
	ASSERT_NE(shininess, nullptr);
	EXPECT_EQ(shininess->value, Material_Value{ 8.0f });
	EXPECT_FALSE(shininess->is_overridden);
	EXPECT_EQ(shininess->disabled_reason, "Blocked by the material \"Glass\"");
	EXPECT_TRUE(find(parameters, "color")->disabled_reason.empty());
}

TEST(ObjectParametersTest, TakesAParameterFromTheFirstMaterialThatLetsTheObjectChangeIt)
{
	Material first{ "First", nullptr };
	Material second{ "Second", nullptr };
	first.set_parameter("shininess", 1.0f);
	second.set_parameter("shininess", 2.0f);
	first.set_is_override_allowed("shininess", false);

	const auto parameters = from_sources({ { &first, shader_parameters() }, { &second, shader_parameters() } }, {});

	const Object_Parameter* shininess = find(parameters, "shininess");
	ASSERT_NE(shininess, nullptr);
	EXPECT_EQ(shininess->material, &second);
	EXPECT_EQ(shininess->value, Material_Value{ 2.0f });
	EXPECT_TRUE(shininess->disabled_reason.empty());

	// when every material blocks it, the first one is shown
	second.set_is_override_allowed("shininess", false);
	const auto blocked = from_sources({ { &first, shader_parameters() }, { &second, shader_parameters() } }, {});
	EXPECT_EQ(find(blocked, "shininess")->material, &first);
	EXPECT_EQ(find(blocked, "shininess")->disabled_reason, "Blocked by the material \"First\"");
}

TEST(ObjectParametersTest, JoinsTheParametersOfSeveralShaders)
{
	const Material first{ "First", nullptr };
	const Material second{ "Second", nullptr };

	const auto parameters = from_sources(
		{ { &first, { { "color", glm::vec3{ 1.0f } } } }, { &second, { { "color", glm::vec3{ 1.0f } }, { "roughness", 0.5f } } } },
		{});

	ASSERT_EQ(parameters.size(), 2u);
	EXPECT_EQ(parameters[0].name, "color");
	EXPECT_EQ(parameters[0].material, &first);
	EXPECT_EQ(parameters[1].name, "roughness");
	EXPECT_EQ(parameters[1].material, &second);
}

TEST(ObjectParametersTest, CountsTheParametersThatTheObjectOverrides)
{
	Material material{ "Test", nullptr };
	material.set_is_override_allowed("opacity", false);
	const Material_Parameters overrides{ { "shininess", 64.0f }, { "opacity", 0.5f }, { "double_sided", 1.0f } };

	const auto parameters = from_sources({ { &material, shader_parameters() } }, overrides);

	// the opacity is blocked, and the flag has a value of another type: only the shininess counts
	EXPECT_EQ(Object_Parameters::count_overridden(parameters), 1u);
	EXPECT_EQ(Object_Parameters::count_overridden(from_sources({ { &material, shader_parameters() } }, {})), 0u);
	EXPECT_EQ(Object_Parameters::count_overridden({}), 0u);
}

TEST(ObjectParametersTest, RecognizesTheColorsByTheirNameAndType)
{
	EXPECT_TRUE(Object_Parameters::is_color("color", glm::vec3{ 1.0f }));
	EXPECT_TRUE(Object_Parameters::is_color("specular_color", glm::vec4{ 1.0f }));
	EXPECT_FALSE(Object_Parameters::is_color("color", 1.0f));
	EXPECT_FALSE(Object_Parameters::is_color("color", glm::vec2{ 1.0f }));
	EXPECT_FALSE(Object_Parameters::is_color("offset", glm::vec3{ 1.0f }));
}

TEST(ObjectParametersTest, DescribesTheValuesForALabel)
{
	EXPECT_EQ(Object_Parameters::describe_value("shininess", 32.0f), "32.000");
	EXPECT_EQ(Object_Parameters::describe_value("opacity", 0.5f), "0.500");
	EXPECT_EQ(Object_Parameters::describe_value("double_sided", true), "On");
	EXPECT_EQ(Object_Parameters::describe_value("double_sided", false), "Off");
	EXPECT_EQ(Object_Parameters::describe_value("offset", glm::vec2{ 1.0f, 2.5f }), "1.000, 2.500");
	EXPECT_EQ(Object_Parameters::describe_value("offset", glm::vec3{ 1.0f, 2.0f, 3.0f }), "1.000, 2.000, 3.000");
	EXPECT_EQ(Object_Parameters::describe_value("offset", glm::vec4{ 1.0f, 2.0f, 3.0f, 4.0f }), "1.000, 2.000, 3.000, 4.000");
	EXPECT_EQ(Object_Parameters::describe_value("color", glm::vec3{ 0.8f, 0.0f, 1.0f }), "R 204, G 0, B 255");
	EXPECT_EQ(Object_Parameters::describe_value("color", glm::vec4{ 1.0f, 0.5f, 0.0f, 1.0f }), "R 255, G 128, B 0, A 255");
	// a channel outside of 0 to 1 is kept within the range
	EXPECT_EQ(Object_Parameters::describe_value("color", glm::vec3{ 2.0f, -1.0f, 0.0f }), "R 255, G 0, B 0");
}
