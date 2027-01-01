/*
 * FrameTimerTest.cpp
 * This file contains the unit tests of the Frame_Timer class that need no OpenGL context: the names of the passes, the time
 * between two timestamps, the median and the percentiles, the table of the frames, and a timer that is off. The measurement itself
 * needs a context, so it is covered by a smoke test of the App, which fails if a frame is missing.
 */

#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "core/renderer/Frame_Timer.h"

namespace
{
	using Details = std::vector<std::pair<std::string, std::string>>;

	// Returns the lines of a text
	std::vector<std::string> lines_of(const std::string& text)
	{
		std::vector<std::string> lines;
		std::istringstream       stream{ text };
		for (std::string line; std::getline(stream, line);) lines.push_back(line);
		return lines;
	}
}

TEST(FrameTimerTest, NamesEveryPassDifferently)
{
	std::set<std::string> names;
	for (std::size_t pass{ 0 }; pass < Frame_Timer::PASS_COUNT; ++pass)
		names.insert(Frame_Timer::get_pass_name(static_cast<Frame_Pass>(pass)));
	EXPECT_EQ(names.size(), Frame_Timer::PASS_COUNT);
	EXPECT_FALSE(names.contains("unknown"));
	EXPECT_STREQ(Frame_Timer::get_pass_name(static_cast<Frame_Pass>(Frame_Timer::PASS_COUNT)), "unknown");
	EXPECT_EQ(static_cast<std::size_t>(Frame_Pass::GUI), Frame_Timer::PASS_COUNT - 1);
}

TEST(FrameTimerTest, ConvertsTimestampsToMilliseconds)
{
	EXPECT_DOUBLE_EQ(Frame_Timer::get_elapsed_ms(1'000'000, 3'500'000, 64), 2.5);
	EXPECT_DOUBLE_EQ(Frame_Timer::get_elapsed_ms(7, 7, 64), 0.0);
	// timestamps too large for the exact integers of a double keep their difference
	constexpr std::uint64_t large{ std::uint64_t{ 1 } << 62 };
	EXPECT_DOUBLE_EQ(Frame_Timer::get_elapsed_ms(large, large + 1, 64), 1.0e-6);
}

TEST(FrameTimerTest, FollowsACounterThatStartsAgain)
{
	constexpr std::uint64_t largest_of_36_bits{ (std::uint64_t{ 1 } << 36) - 1 };
	EXPECT_DOUBLE_EQ(Frame_Timer::get_elapsed_ms(largest_of_36_bits - 499'999, 500'000, 36), 1.0);
	EXPECT_DOUBLE_EQ(Frame_Timer::get_elapsed_ms(std::numeric_limits<std::uint64_t>::max(), 999'999, 64), 1.0);
}

TEST(FrameTimerTest, FindsTheMedianAndThePercentiles)
{
	EXPECT_DOUBLE_EQ(Frame_Timer::get_percentile({ 3.0, 1.0, 2.0 }, 0.5), 2.0);
	EXPECT_DOUBLE_EQ(Frame_Timer::get_percentile({ 4.0, 1.0, 3.0, 2.0 }, 0.5), 2.5); // between the two in the middle
	EXPECT_DOUBLE_EQ(Frame_Timer::get_percentile({ 10.0, 0.0 }, 0.95), 9.5);
	EXPECT_DOUBLE_EQ(Frame_Timer::get_percentile({ 5.0 }, 0.95), 5.0);
}

TEST(FrameTimerTest, KeepsThePercentilesWithinTheValues)
{
	EXPECT_DOUBLE_EQ(Frame_Timer::get_percentile({}, 0.5), 0.0);
	EXPECT_DOUBLE_EQ(Frame_Timer::get_percentile({ 1.0, 2.0 }, -1.0), 1.0);
	EXPECT_DOUBLE_EQ(Frame_Timer::get_percentile({ 1.0, 2.0 }, 1.0), 2.0);
	EXPECT_DOUBLE_EQ(Frame_Timer::get_percentile({ 1.0, 2.0 }, 7.0), 2.0);
}

TEST(FrameTimerTest, WritesTheDetailsTheColumnsAndTheFrames)
{
	Frame_Timer::Frame_Times first;
	first.total_ms                                                          = 2.5;
	first.cpu_ms                                                            = 1.25;
	first.gpu_ms                                                            = 2.0;
	first.gpu_pass_ms[static_cast<std::size_t>(Frame_Pass::FORWARD_OPAQUE)] = 1.5;
	first.gpu_pass_ms[static_cast<std::size_t>(Frame_Pass::GUI)]            = 0.00004; // rounded to 0, but the frame has the pass
	const std::vector<Frame_Timer::Frame_Times> frames{ first, Frame_Timer::Frame_Times{ .total_ms = 1000.0, .cpu_ms = 0.1 } };
	const Details                               details{ { "scene", "stress" }, { "window", "1920x1080" } };

	const auto lines = lines_of(Frame_Timer::make_csv(frames, details));
	ASSERT_EQ(lines.size(), 5u);
	EXPECT_EQ(lines[0], "# scene: stress");
	EXPECT_EQ(lines[1], "# window: 1920x1080");
	EXPECT_EQ(
		lines[2],
		"frame,total_ms,cpu_ms,gpu_ms,gpu_shadow_maps_ms,gpu_environment_maps_ms,gpu_gbuffer_ms,gpu_deferred_lighting_ms,"
		"gpu_forward_opaque_ms,gpu_skybox_ms,gpu_transparent_ms,gpu_gizmos_ms,gpu_composite_ms,gpu_gui_ms");
	EXPECT_EQ(lines[3], "1,2.5000,1.2500,2.0000,,,,,1.5000,,,,,0.0000");
	EXPECT_EQ(lines[4], "2,1000.0000,0.1000,,,,,,,,,,,");
}

TEST(FrameTimerTest, WritesOnlyTheColumnsWithoutFrames)
{
	const auto lines = lines_of(Frame_Timer::make_csv({}));
	ASSERT_EQ(lines.size(), 1u);
	EXPECT_TRUE(lines[0].starts_with("frame,total_ms,"));
}

TEST(FrameTimerTest, DoesNothingWhileItIsOff)
{
	// without an OpenGL context, any call of OpenGL would crash
	Frame_Timer timer;
	timer.begin_frame();
	timer.begin_pass(Frame_Pass::SKYBOX);
	timer.end_pass(Frame_Pass::SKYBOX);
	timer.end_frame_work();
	timer.end_frame();
	timer.stop();
	timer.deallocate_resources();
	EXPECT_FALSE(timer.get_is_running());
	EXPECT_FALSE(timer.get_is_warming_up());
	EXPECT_TRUE(timer.get_frames().empty());
}
