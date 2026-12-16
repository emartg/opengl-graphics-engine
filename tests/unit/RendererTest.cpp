/*
 * RendererTest.cpp
 * This file contains the unit tests of the Renderer class that need no OpenGL context: the size of the faces of the cube map
 * that an equirectangular (HDR) skybox is converted to, which follows the width of the image, the names of the screen debug
 * modes and of the tiles of the G-Buffer Overview, and the descriptions of the render paths. The conversion itself needs a
 * context, so it is covered by the smoke tests of the App, whose scenes use HDR skyboxes.
 */

#include <set>
#include <string>

#include <gtest/gtest.h>

#include "core/renderer/Renderer.h"

TEST(RendererTest, TheFacesOfASkyboxAreHalfTheWidthOfItsImage)
{
	// the HDR skyboxes of the engine are 4096 x 2048: faces of 2048, where they used to be 4096
	EXPECT_EQ(Renderer::get_skybox_face_size(4096, 16384), 2048u);
	EXPECT_EQ(Renderer::get_skybox_face_size(2048, 16384), 1024u);
	EXPECT_EQ(Renderer::get_skybox_face_size(8192, 16384), 4096u);
}

TEST(RendererTest, TheFacesOfASkyboxAreAPowerOfTwo)
{
	// half of 3000 is 1500, rounded up
	EXPECT_EQ(Renderer::get_skybox_face_size(3000, 16384), 2048u);
	EXPECT_EQ(Renderer::get_skybox_face_size(1000, 16384), 512u);
}

TEST(RendererTest, TheFacesOfASkyboxStayWithinTheirLimits)
{
	// a very large image is kept at the largest size, and a very small or invalid width at the smallest
	EXPECT_EQ(Renderer::get_skybox_face_size(32768, 65536), Renderer::MAX_SKYBOX_FACE_SIZE);
	EXPECT_EQ(Renderer::get_skybox_face_size(16, 16384), Renderer::MIN_SKYBOX_FACE_SIZE);
	EXPECT_EQ(Renderer::get_skybox_face_size(0, 16384), Renderer::MIN_SKYBOX_FACE_SIZE);
	EXPECT_EQ(Renderer::get_skybox_face_size(-1, 16384), Renderer::MIN_SKYBOX_FACE_SIZE);

	// the largest cube map of the driver wins, and a maximum of 0 means no such limit
	EXPECT_EQ(Renderer::get_skybox_face_size(8192, 1024), 1024u);
	EXPECT_EQ(Renderer::get_skybox_face_size(4096, 0), 2048u);
}

TEST(RendererTest, EveryScreenDebugModeHasItsOwnName)
{
	std::set<std::string> names;
	for (GLuint mode = 0; mode < Renderer::SCREEN_DEBUG_MODE_COUNT; ++mode)
	{
		const std::string name = Renderer::get_screen_debug_mode_name(mode);
		EXPECT_NE(name, "Unknown") << mode;
		EXPECT_TRUE(names.insert(name).second) << name;
	}
	EXPECT_EQ(
		std::string{ Renderer::get_screen_debug_mode_name(static_cast<GLuint>(Screen_Debug_Mode::GBUFFER_NORMAL)) },
		"G-Buffer Normal");
	EXPECT_EQ(std::string{ Renderer::get_screen_debug_mode_name(Renderer::SCREEN_DEBUG_MODE_COUNT) }, "Unknown");

	EXPECT_EQ(std::string{ Renderer::get_screen_debug_mode_name(static_cast<GLuint>(Screen_Debug_Mode::RENDER_PATH)) }, "Render Path");

	// the last mode is the last value of the enumeration
	EXPECT_EQ(static_cast<GLuint>(Screen_Debug_Mode::RENDER_PATH), Renderer::SCREEN_DEBUG_MODE_COUNT - 1);
}

TEST(RendererTest, OnlyTheGBufferViewsNeedTheGBuffer)
{
	// without deferred shading, the G-buffer pass runs only while one of these modes is shown: the views of the G-buffer, and
	// the Render Path view, which compares the depth of the G-buffer with the depth of the frame
	for (GLuint mode = 0; mode < Renderer::SCREEN_DEBUG_MODE_COUNT + 2; ++mode)
	{
		const bool is_gbuffer_view =
			mode >= static_cast<GLuint>(Screen_Debug_Mode::GBUFFER_POSITION) && mode <= static_cast<GLuint>(Screen_Debug_Mode::RENDER_PATH);
		EXPECT_EQ(Renderer::is_gbuffer_debug_mode(mode), is_gbuffer_view) << mode;
	}
}

TEST(RendererTest, TheGBufferOverviewShowsTheFinalImageAndEveryViewInItsGrid)
{
	// the tiles with a name are the final image and the six views (from G-Buffer Position to G-Buffer Depth), in that order
	const GLuint tile_count = Renderer::GBUFFER_OVERVIEW_COLUMNS * Renderer::GBUFFER_OVERVIEW_ROWS;
	EXPECT_EQ(std::string{ Renderer::get_gbuffer_overview_tile_name(0) }, "Final Image");
	const GLuint first_view = static_cast<GLuint>(Screen_Debug_Mode::GBUFFER_POSITION);
	const GLuint view_count = static_cast<GLuint>(Screen_Debug_Mode::GBUFFER_OVERVIEW) - first_view;
	ASSERT_LT(view_count, tile_count);
	for (GLuint view = 0; view < view_count; ++view)
	{ // each tile is named as its view, without the "G-Buffer " prefix
		const std::string mode_name = Renderer::get_screen_debug_mode_name(first_view + view);
		EXPECT_EQ("G-Buffer " + std::string{ Renderer::get_gbuffer_overview_tile_name(1 + view) }, mode_name);
	}
	for (GLuint tile = 1 + view_count; tile < tile_count + 2; ++tile)
		EXPECT_EQ(std::string{ Renderer::get_gbuffer_overview_tile_name(tile) }, "") << tile;
}

TEST(RendererTest, EveryRenderPathHasItsOwnDescription)
{
	// the console and the Debug window of the App describe each path by these texts
	std::set<std::string> descriptions;
	for (std::size_t path = 0; path < Renderer::RENDER_PATH_COUNT; ++path)
	{
		const std::string description = Renderer::get_render_path_name(static_cast<Render_Path>(path));
		EXPECT_NE(description, "unknown") << path;
		EXPECT_TRUE(descriptions.insert(description).second) << description;
	}
	EXPECT_EQ(std::string{ Renderer::get_render_path_name(Render_Path::DEFERRED) }, "through the G-buffer");
	EXPECT_EQ(std::string{ Renderer::get_render_path_name(static_cast<Render_Path>(Renderer::RENDER_PATH_COUNT)) }, "unknown");

	// the last path is the last value of the enumeration
	EXPECT_EQ(static_cast<std::size_t>(Render_Path::FORWARD_TRANSLUCENT_TEXTURE), Renderer::RENDER_PATH_COUNT - 1);
}
