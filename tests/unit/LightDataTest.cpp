/*
 * LightDataTest.cpp
 * This file tests the layout of the light buffer that the lit shaders read (see Light_Data and make_light_buffer_data).
 */

#include <gtest/gtest.h>

#include "core/renderer/Light_Data.h"

#include <cstdint>
#include <cstring>
#include <vector>

namespace
{
	// Returns the number of lights that a buffer starts with
	std::int32_t read_light_count(const std::vector<std::byte>& buffer_data)
	{
		std::int32_t light_count{ -1 };
		std::memcpy(&light_count, buffer_data.data(), sizeof(light_count));
		return light_count;
	}
} // namespace

TEST(LightDataTest, WritesTheCountAndThenTheLightsAtTheirOffset)
{
	std::vector<Light_Data> lights(2);
	lights[0].position = glm::vec4{ 1.0f, 2.0f, 3.0f, Light_Data::POINT_LIGHT };
	lights[1].cutoffs  = glm::vec4{ 0.9f, 0.8f, 0.0f, 0.0f };

	const std::vector<std::byte> buffer_data = make_light_buffer_data(lights);
	ASSERT_EQ(buffer_data.size(), 16u + 2u * 112u); // 7 vectors of 16 bytes for each light, after 16 bytes for the count
	EXPECT_EQ(read_light_count(buffer_data), 2);

	Light_Data first{}, second{};
	std::memcpy(&first, buffer_data.data() + 16, sizeof(Light_Data));
	std::memcpy(&second, buffer_data.data() + 16 + sizeof(Light_Data), sizeof(Light_Data));
	EXPECT_EQ(first.position, lights[0].position);
	EXPECT_EQ(second.cutoffs, lights[1].cutoffs);
}

TEST(LightDataTest, ASceneWithoutLightsHasOnlyTheCount)
{
	const std::vector<std::byte> buffer_data = make_light_buffer_data({});
	EXPECT_EQ(buffer_data.size(), 16u);
	EXPECT_EQ(read_light_count(buffer_data), 0);
}
