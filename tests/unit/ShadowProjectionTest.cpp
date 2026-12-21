/*
 * ShadowProjectionTest.cpp
 * This file contains the unit tests of the Shadow_Projection class: the box of the shadow map of a directional light holds
 * every caster for any direction of the light, a point and its shadow fall on the same texel, and the map stays still when a
 * caster moves a little and is the same for the same scene in another unit.
 */

#include <cmath>
#include <limits>
#include <vector>

#include <glm/glm.hpp>

#include <gtest/gtest.h>

#include "core/utils/geometry/Bounding_Box.h"
#include "core/utils/geometry/Shadow_Projection.h"

namespace
{
	constexpr GLuint MAP_SIZE{ 2048 };

	// Directions of a light: slanted ones of any length, the six axes (straight up and down among them), and the diagonals
	const std::vector<glm::vec3> DIRECTIONS{ { -0.35f, -0.75f, -0.55f }, { -0.2f, -0.8f, 0.5f },  { 5.0f, -1.0f, 0.1f },
											 { 0.0f, -1.0f, 0.0f },      { 0.0f, 1.0f, 0.0f },    { 1.0f, 0.0f, 0.0f },
											 { -1.0f, 0.0f, 0.0f },      { 0.0f, 0.0f, 1.0f },    { 0.0f, 0.0f, -1.0f },
											 { 1.0f, 1.0f, 1.0f },       { 0.001f, -1.0f, 0.0f }, { -1.0f, -1.0f, 0.0f } };

	// A small scene in metres: a ground, two objects on it, and one that floats at a side
	std::vector<Bounding_Box> make_casters(float scale = 1.0f)
	{
		return { Bounding_Box{ glm::vec3{ -7.0f, 0.0f, -7.0f } * scale, glm::vec3{ 7.0f, 0.0f, 7.0f } * scale },
				 Bounding_Box{ glm::vec3{ -2.0f, 0.0f, -1.9f } * scale, glm::vec3{ -1.8f, 1.9f, -1.7f } * scale },
				 Bounding_Box{ glm::vec3{ 1.0f, 0.0f, 0.5f } * scale, glm::vec3{ 1.6f, 0.6f, 1.1f } * scale },
				 Bounding_Box{ glm::vec3{ 3.0f, 1.5f, 2.0f } * scale, glm::vec3{ 3.4f, 1.9f, 2.4f } * scale } };
	}

	// Returns the eight corners of a box
	std::vector<glm::vec3> corners_of(const Bounding_Box& box)
	{
		std::vector<glm::vec3> corners;
		for (int corner = 0; corner < 8; ++corner)
			corners.push_back(
				glm::vec3{ corner & 1 ? box.get_max().x : box.get_min().x,
						   corner & 2 ? box.get_max().y : box.get_min().y,
						   corner & 4 ? box.get_max().z : box.get_min().z });
		return corners;
	}

	// Returns the place of a point in the map, in texels, and its depth, from 0 (the side of the light) to 1
	glm::vec3 to_map(const Shadow_Projection& projection, const glm::vec3& point)
	{
		const glm::vec3 clip{ projection.get_matrix() * glm::vec4{ point, 1.0f } };
		const glm::vec3 unit = clip * 0.5f + 0.5f;
		return glm::vec3{ unit.x * MAP_SIZE, unit.y * MAP_SIZE, unit.z };
	}
}

TEST(ShadowProjectionTest, HoldsEveryCasterForAnyDirectionOfTheLight)
{
	const auto casters = make_casters();
	for (const auto& direction : DIRECTIONS)
	{
		const auto projection = Shadow_Projection::fit(direction, casters, MAP_SIZE);
		ASSERT_TRUE(projection.has_value()) << direction.x << ", " << direction.y << ", " << direction.z;
		for (const auto& caster : casters)
		{
			for (const auto& corner : corners_of(caster))
			{
				const glm::vec3 place = to_map(*projection, corner);
				EXPECT_GE(place.x, 0.0f);
				EXPECT_LE(place.x, static_cast<float>(MAP_SIZE));
				EXPECT_GE(place.y, 0.0f);
				EXPECT_LE(place.y, static_cast<float>(MAP_SIZE));
				EXPECT_GE(place.z, 0.0f);
				EXPECT_LE(place.z, 1.0f);
			}
		}
	}
}

TEST(ShadowProjectionTest, APointAndItsShadowFallOnTheSamePlaceOfTheMap)
{
	// the shadow of a point is farther along the direction of the light, so it has the same place and a larger depth, by its
	// distance in the units of the box
	const glm::vec3 point{ -1.9f, 1.9f, -1.8f };
	const float     distance{ 2.5f };
	for (const auto& direction : DIRECTIONS)
	{
		const auto projection = Shadow_Projection::fit(direction, make_casters(), MAP_SIZE);
		ASSERT_TRUE(projection.has_value());
		const glm::vec3 place  = to_map(*projection, point);
		const glm::vec3 shadow = to_map(*projection, point + glm::normalize(direction) * distance);
		EXPECT_NEAR(place.x, shadow.x, 0.01f);
		EXPECT_NEAR(place.y, shadow.y, 0.01f);
		EXPECT_NEAR((shadow.z - place.z) * projection->get_depth(), distance, 0.001f);
	}
}

TEST(ShadowProjectionTest, ATexelIsSquareAndHasTheSizeThatItTells)
{
	// two points a texel apart across the light are a texel apart in the map, whatever the way
	const auto projection = Shadow_Projection::fit(glm::vec3{ 0.0f, -1.0f, 0.0f }, make_casters(), MAP_SIZE);
	ASSERT_TRUE(projection.has_value());
	EXPECT_NEAR(projection->get_texel_size() * MAP_SIZE, projection->get_side(), 1e-4f);
	const float     step{ projection->get_texel_size() * 100.0f };
	const glm::vec3 origin  = to_map(*projection, glm::vec3{ 0.0f });
	const glm::vec3 along_x = to_map(*projection, glm::vec3{ step, 0.0f, 0.0f });
	const glm::vec3 along_z = to_map(*projection, glm::vec3{ 0.0f, 0.0f, step });
	EXPECT_NEAR(glm::length(glm::vec2{ along_x - origin }), 100.0f, 0.01f);
	EXPECT_NEAR(glm::length(glm::vec2{ along_z - origin }), 100.0f, 0.01f);
}

TEST(ShadowProjectionTest, TheBoxIsLittleLargerThanTheCasters)
{
	// casters of many sizes, seen from above, some of them exactly one of the sizes that the box can take: the side is what they need
	// (with two texels) and at most 12.3% more
	std::vector<float> sizes{ 0.1f, 1.0f, 10.0f, 100.0f };
	for (float size = 0.013f; size < 3000.0f; size *= 1.37f) sizes.push_back(size);
	for (const float size : sizes)
	{
		const std::vector<Bounding_Box> casters{ Bounding_Box{ glm::vec3{ 0.0f }, glm::vec3{ size, 1.0f, size * 0.5f } } };
		const auto                      projection = Shadow_Projection::fit(glm::vec3{ 0.0f, -1.0f, 0.0f }, casters, MAP_SIZE);
		ASSERT_TRUE(projection.has_value()) << size;
		const float needed = size * MAP_SIZE / (MAP_SIZE - 2.0f);
		EXPECT_GE(projection->get_side(), needed * 0.99999f) << size;
		EXPECT_LE(projection->get_side(), needed * 1.123f) << size;
	}
}

TEST(ShadowProjectionTest, AStillPointKeepsItsPlaceInItsTexelWhenACasterMoves)
{
	// the floating object, the farthest one to a side when there is no ground, moves a little towards the others: the size of the
	// box does not change, and the points of the others move by whole texels
	auto            casters = make_casters();
	const glm::vec3 point{ -1.8f, 1.9f, -1.7f };
	casters.erase(casters.begin());
	const auto before = Shadow_Projection::fit(DIRECTIONS.front(), casters, MAP_SIZE);
	ASSERT_TRUE(before.has_value());

	glm::vec2 largest_movement{ 0.0f };
	for (int step = 1; step <= 10; ++step)
	{
		const glm::vec3 offset = glm::vec3{ -0.0137f, 0.0f, -0.0091f } * static_cast<float>(step);
		auto            moved  = casters;
		moved.back()           = Bounding_Box{ casters.back().get_min() + offset, casters.back().get_max() + offset };
		const auto after       = Shadow_Projection::fit(DIRECTIONS.front(), moved, MAP_SIZE);
		ASSERT_TRUE(after.has_value());
		ASSERT_EQ(after->get_side(), before->get_side());

		const glm::vec2 movement{ to_map(*after, point) - to_map(*before, point) };
		EXPECT_NEAR(movement.x, std::round(movement.x), 0.01f) << step;
		EXPECT_NEAR(movement.y, std::round(movement.y), 0.01f) << step;
		largest_movement = glm::max(largest_movement, glm::abs(movement));
	}
	// the box did follow the caster, along both axes of the map
	EXPECT_GT(largest_movement.x, 0.5f);
	EXPECT_GT(largest_movement.y, 0.5f);
}

TEST(ShadowProjectionTest, TheSameSceneInAnotherUnitHasTheSameMap)
{
	// metres against decimetres, centimetres, and millimetres
	const auto in_metres = make_casters();
	for (const float units_per_metre : { 10.0f, 100.0f, 1000.0f })
	{
		for (const auto& direction : DIRECTIONS)
		{
			const auto metres = Shadow_Projection::fit(direction, in_metres, MAP_SIZE);
			const auto scaled = Shadow_Projection::fit(direction, make_casters(units_per_metre), MAP_SIZE);
			ASSERT_TRUE(metres.has_value() && scaled.has_value());
			EXPECT_NEAR(scaled->get_texel_size() / units_per_metre, metres->get_texel_size(), metres->get_texel_size() * 1e-4f);

			// the same place in the map, up to the texel that a rounding error can choose for the corner of the box
			const glm::vec3 point{ 1.3f, 0.6f, 0.8f };
			const glm::vec3 difference = to_map(*scaled, point * units_per_metre) - to_map(*metres, point);
			EXPECT_NEAR(difference.x, std::round(difference.x), 0.02f);
			EXPECT_NEAR(difference.y, std::round(difference.y), 0.02f);
			EXPECT_LE(std::abs(difference.x), 1.02f);
			EXPECT_LE(std::abs(difference.y), 1.02f);
			EXPECT_NEAR(difference.z, 0.0f, 1e-4f);
		}
	}
}

TEST(ShadowProjectionTest, AFlatCasterHasAMap)
{
	// a ground alone, which has no thickness: seen from above, all of it has the same depth
	const std::vector<Bounding_Box> ground{ Bounding_Box{ glm::vec3{ -7.0f, 0.0f, -7.0f }, glm::vec3{ 7.0f, 0.0f, 7.0f } } };
	const auto                      projection = Shadow_Projection::fit(glm::vec3{ 0.0f, -1.0f, 0.0f }, ground, MAP_SIZE);

	ASSERT_TRUE(projection.has_value());
	EXPECT_GT(projection->get_depth(), 0.0f);
	const float depth = to_map(*projection, glm::vec3{ 3.0f, 0.0f, 3.0f }).z;
	EXPECT_GT(depth, 0.0f);
	EXPECT_LT(depth, 1.0f);
}

TEST(ShadowProjectionTest, HasNoMapWithoutCastersOrADirection)
{
	const auto      casters = make_casters();
	const glm::vec3 down{ 0.0f, -1.0f, 0.0f };
	const float     infinity{ std::numeric_limits<float>::infinity() };
	const float     not_a_number{ std::numeric_limits<float>::quiet_NaN() };

	// no caster, or only boxes without a point, or a line along the light, which has no area seen from it
	EXPECT_FALSE(Shadow_Projection::fit(down, {}, MAP_SIZE).has_value());
	EXPECT_FALSE(Shadow_Projection::fit(down, std::vector<Bounding_Box>{ Bounding_Box{} }, MAP_SIZE).has_value());
	EXPECT_FALSE(
		Shadow_Projection::fit(
			down,
			std::vector<Bounding_Box>{ Bounding_Box{ glm::vec3{ 0.0f }, glm::vec3{ 0.0f, 5.0f, 0.0f } } },
			MAP_SIZE)
			.has_value());
	// a caster without a size that can be used
	EXPECT_FALSE(
		Shadow_Projection::fit(down, std::vector<Bounding_Box>{ Bounding_Box{ glm::vec3{ 0.0f }, glm::vec3{ infinity } } }, MAP_SIZE)
			.has_value());
	// a direction that is not one
	EXPECT_FALSE(Shadow_Projection::fit(glm::vec3{ 0.0f }, casters, MAP_SIZE).has_value());
	EXPECT_FALSE(Shadow_Projection::fit(glm::vec3{ not_a_number, -1.0f, 0.0f }, casters, MAP_SIZE).has_value());
	EXPECT_FALSE(Shadow_Projection::fit(glm::vec3{ 0.0f, infinity, 0.0f }, casters, MAP_SIZE).has_value());
	// a map that is too small
	EXPECT_FALSE(Shadow_Projection::fit(down, casters, 0).has_value());
	EXPECT_FALSE(Shadow_Projection::fit(down, casters, Shadow_Projection::MIN_MAP_SIZE - 1).has_value());
	EXPECT_TRUE(Shadow_Projection::fit(down, casters, Shadow_Projection::MIN_MAP_SIZE).has_value());
}

TEST(ShadowProjectionTest, IgnoresTheInvalidBoxesAndTheLengthOfTheDirection)
{
	const auto casters           = make_casters();
	auto       with_invalid_ones = casters;
	with_invalid_ones.insert(with_invalid_ones.begin(), Bounding_Box{});
	with_invalid_ones.push_back(Bounding_Box{});

	const glm::vec3 direction{ 0.0f, -2.0f, 0.0f };
	const auto      expected = Shadow_Projection::fit(direction, casters, MAP_SIZE);
	const auto      invalid  = Shadow_Projection::fit(direction, with_invalid_ones, MAP_SIZE);
	const auto      longer   = Shadow_Projection::fit(direction * 8.0f, casters, MAP_SIZE);
	ASSERT_TRUE(expected.has_value() && invalid.has_value() && longer.has_value());
	EXPECT_EQ(invalid->get_matrix(), expected->get_matrix());
	EXPECT_EQ(longer->get_matrix(), expected->get_matrix());
}
