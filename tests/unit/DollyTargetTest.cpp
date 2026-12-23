/*
 * DollyTargetTest.cpp
 * This file contains the unit tests of the Dolly_Target class: the notches of a series of the wheel keep the same point, and a
 * movement of the mouse or a pause ends the series.
 */

#include <glm/glm.hpp>

#include <gtest/gtest.h>

#include "core/camera/Dolly_Target.h"

namespace
{
	const glm::vec3 POINT{ 1.0f, 2.0f, 3.0f };
}

TEST(DollyTargetTest, HasNoPointUntilASeriesStarts)
{
	Dolly_Target target;
	EXPECT_FALSE(target.find(0.0, 0.0, 0.0f).has_value());
}

TEST(DollyTargetTest, TheNotchesOfASeriesKeepThePointForAsLongAsItLasts)
{
	Dolly_Target target;
	target.start(POINT, 100.0, 100.0, 10.0f);

	// each notch is close to the one before, while the whole series lasts longer than the pause that ends it
	for (int notch{ 1 }; notch <= 10; ++notch)
	{
		const auto point = target.find(100.0, 100.0, 10.0f + 0.3f * static_cast<float>(notch));
		ASSERT_TRUE(point.has_value());
		EXPECT_EQ(*point, POINT);
	}
}

TEST(DollyTargetTest, ASmallMovementOfTheMouseKeepsTheSeriesAndALargerOneEndsIt)
{
	Dolly_Target target;
	target.start(POINT, 100.0, 100.0, 10.0f);
	EXPECT_TRUE(target.find(102.0, 98.0, 10.1f).has_value());
	EXPECT_FALSE(target.find(105.0, 100.0, 10.2f).has_value());
	EXPECT_FALSE(target.find(100.0, 100.0, 10.3f).has_value()); // it does not come back with the mouse
}

TEST(DollyTargetTest, ASlowMovementOfTheMouseEndsTheSeriesToo)
{
	Dolly_Target target;
	target.start(POINT, 100.0, 100.0, 10.0f);
	EXPECT_TRUE(target.find(102.0, 100.0, 10.1f).has_value());
	EXPECT_TRUE(target.find(104.0, 100.0, 10.2f).has_value());
	EXPECT_FALSE(target.find(106.0, 100.0, 10.3f).has_value()); // 2 pixels from the last notch, and 6 from the start
}

TEST(DollyTargetTest, APauseEndsTheSeries)
{
	Dolly_Target target;
	target.start(POINT, 100.0, 100.0, 10.0f);
	EXPECT_FALSE(target.find(100.0, 100.0, 10.6f).has_value());
}

TEST(DollyTargetTest, ClearEndsTheSeries)
{
	Dolly_Target target;
	target.start(POINT, 100.0, 100.0, 10.0f);
	target.clear();
	EXPECT_FALSE(target.find(100.0, 100.0, 10.1f).has_value());
}
