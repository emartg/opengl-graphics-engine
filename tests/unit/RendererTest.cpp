/*
 * RendererTest.cpp
 * This file contains the unit tests of the Renderer class that need no OpenGL context: the size of the faces of the cube map
 * that an equirectangular (HDR) skybox is converted to, which follows the width of the image, the names of the screen debug
 * modes and of the tiles of the G-Buffer Overview, the descriptions of the render paths, the difference of two images that the
 * Forward and Deferred Difference view measures, the texture units that the renderer reserves, the size of the shadow maps, the
 * order in which the transparent nodes are blended, and the nodes that the passes of the scene draw. The conversion itself needs a
 * context, so it is covered by the smoke tests of the App, whose scenes use HDR skyboxes.
 */

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "core/Node.h"
#include "core/renderer/Renderer.h"
#include "core/shader/Shader_Library.h"

namespace
{
	// A node without geometry, enough to be sorted by its position or collected by its type (drawing it does nothing)
	class Test_Node : public Node
	{
	public:
		Test_Node(const std::string& name, const glm::vec3& position) : Node(name, Node_Type::SHAPE_MODEL) { set_position(position); }
		Test_Node(const std::string& name, Node_Type type) : Node(name, type) {}

		void draw() const override {}
		void draw(const Shader& shader) const override {}
	};

	// A renderer without a window, enough to change its settings (it draws nothing, so it creates no OpenGL object)
	class Test_Renderer : public Renderer
	{
	public:
		bool         init() const override { return false; }
		bool         create_window(int, int, const char*) override { return false; }
		void         configure_window() const override {}
		void         poll_io_events() const override {}
		void         swap_buffers() const override {}
		bool         should_close() const override { return true; }
		void         wait_for_events() const override {}
		GLADloadproc get_proc_address() const override { return nullptr; }
		float        get_time() const override { return 0.0f; }
		void         set_callback_functions() const override {}
		void         set_window_should_close() const override {}
	};

	// Returns the names of the nodes, in their order
	std::vector<std::string> names_of(const std::vector<std::shared_ptr<Node>>& nodes)
	{
		std::vector<std::string> names;
		for (const auto& node : nodes) names.push_back(node->get_name());
		return names;
	}
} // namespace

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
	EXPECT_EQ(
		std::string{ Renderer::get_screen_debug_mode_name(static_cast<GLuint>(Screen_Debug_Mode::PATH_DIFFERENCE)) },
		"Forward and Deferred Difference");

	EXPECT_EQ(std::string{ Renderer::get_screen_debug_mode_name(static_cast<GLuint>(Screen_Debug_Mode::SHADOW_MAP)) }, "Shadow Map");

	// the last mode is the last value of the enumeration
	EXPECT_EQ(static_cast<GLuint>(Screen_Debug_Mode::SHADOW_MAP), Renderer::SCREEN_DEBUG_MODE_COUNT - 1);
}

TEST(RendererTest, OnlyTheGBufferViewsNeedTheGBuffer)
{
	// without deferred shading, the G-buffer pass runs only while one of these modes is shown: the views of the G-buffer, the
	// Render Path view, which compares the depth of the G-buffer with the depth of the frame, and the Forward and Deferred
	// Difference view, which draws the frame with deferred shading (the Shadow Map view, after them, reads only the shadow maps)
	for (GLuint mode = 0; mode < Renderer::SCREEN_DEBUG_MODE_COUNT + 2; ++mode)
	{
		const bool is_gbuffer_view = mode >= static_cast<GLuint>(Screen_Debug_Mode::GBUFFER_POSITION) &&
			mode <= static_cast<GLuint>(Screen_Debug_Mode::PATH_DIFFERENCE);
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

TEST(RendererTest, MeasuresTheLargestDifferenceOfEachChannel)
{
	// three pixels of 8-bit RGBA: the first equal, the second 1 apart in red and 3 in blue, the third 2 apart in green
	const std::vector<std::uint8_t>  first{ 10, 20, 30, 255, 100, 100, 100, 255, 0, 200, 50, 255 };
	const std::vector<std::uint8_t>  second{ 10, 20, 30, 255, 101, 100, 97, 255, 0, 198, 50, 255 };
	const Renderer::Image_Difference difference = Renderer::get_image_difference(first, second);
	EXPECT_EQ(difference.pixel_count, 3u);
	EXPECT_EQ(difference.largest.r, 1u);
	EXPECT_EQ(difference.largest.g, 2u);
	EXPECT_EQ(difference.largest.b, 3u);
	EXPECT_EQ(difference.different_pixel_count, 2u);

	// only the second pixel has a channel that differs by more than LARGE_IMAGE_DIFFERENCE (2 of 255): a difference of 2 is not
	// large
	EXPECT_EQ(Renderer::LARGE_IMAGE_DIFFERENCE, 2u);
	EXPECT_EQ(difference.large_difference_pixel_count, 1u);

	// the order of the images does not matter
	const Renderer::Image_Difference reversed = Renderer::get_image_difference(second, first);
	EXPECT_EQ(reversed.largest, difference.largest);
	EXPECT_EQ(reversed.different_pixel_count, difference.different_pixel_count);
	EXPECT_EQ(reversed.large_difference_pixel_count, difference.large_difference_pixel_count);
}

TEST(RendererTest, LeavesTheAlphaOutOfTheImageDifference)
{
	// the alpha of the frame is not what is seen, so two pixels that differ only in it are equal
	const std::vector<std::uint8_t>  first{ 0, 0, 0, 255, 255, 255, 255, 0 };
	const std::vector<std::uint8_t>  second{ 0, 0, 0, 0, 255, 255, 255, 255 };
	const Renderer::Image_Difference difference = Renderer::get_image_difference(first, second);
	EXPECT_EQ(difference.pixel_count, 2u);
	EXPECT_EQ(difference.largest, glm::uvec3{ 0 });
	EXPECT_EQ(difference.different_pixel_count, 0u);
	EXPECT_EQ(difference.large_difference_pixel_count, 0u);
}

TEST(RendererTest, ComparesNoPixelOfImagesThatDoNotMatch)
{
	// images of different sizes, or that are not made of whole pixels of four bytes, are not compared
	const std::vector<std::uint8_t> one_pixel{ 1, 2, 3, 4 };
	const std::vector<std::uint8_t> two_pixels{ 1, 2, 3, 4, 5, 6, 7, 8 };
	const std::vector<std::uint8_t> partial{ 1, 2, 3, 4, 5 };
	EXPECT_EQ(Renderer::get_image_difference(one_pixel, two_pixels).pixel_count, 0u);
	EXPECT_EQ(Renderer::get_image_difference(partial, partial).pixel_count, 0u);
	EXPECT_EQ(Renderer::get_image_difference({}, {}).pixel_count, 0u);
}

TEST(RendererTest, SortsTheTransparentNodesFromTheFarthestToTheNearest)
{
	const auto                         near_node   = std::make_shared<Test_Node>("near", glm::vec3{ 1.0f, 0.0f, 0.0f });
	const auto                         middle_node = std::make_shared<Test_Node>("middle", glm::vec3{ 0.0f, -3.0f, 0.0f });
	const auto                         far_node    = std::make_shared<Test_Node>("far", glm::vec3{ 0.0f, 0.0f, 5.0f });
	std::vector<std::shared_ptr<Node>> nodes{ middle_node, near_node, far_node };

	Renderer::sort_back_to_front(nodes, glm::vec3{ 0.0f });
	EXPECT_EQ(names_of(nodes), (std::vector<std::string>{ "far", "middle", "near" }));

	// seen from beyond the far node, the order changes
	Renderer::sort_back_to_front(nodes, glm::vec3{ 0.0f, 0.0f, 6.0f });
	EXPECT_EQ(names_of(nodes), (std::vector<std::string>{ "middle", "near", "far" }));
}

TEST(RendererTest, SortsTheTransparentNodesByTheirPositionInTheWorld)
{
	// the child is near its parent, which is far away: its distance is the one of its place in the world
	const auto parent = std::make_shared<Test_Node>("parent", glm::vec3{ 10.0f, 0.0f, 0.0f });
	const auto child  = std::make_shared<Test_Node>("child", glm::vec3{ 1.0f, 0.0f, 0.0f });
	const auto other  = std::make_shared<Test_Node>("other", glm::vec3{ 4.0f, 0.0f, 0.0f });
	parent->add_child(child);
	std::vector<std::shared_ptr<Node>> nodes{ other, child };

	Renderer::sort_back_to_front(nodes, glm::vec3{ 0.0f });
	EXPECT_EQ(names_of(nodes), (std::vector<std::string>{ "child", "other" }));
}

TEST(RendererTest, CollectsTheNodesToDrawInTheOrderOfTheSceneGraph)
{
	// each node is followed by what is inside it, whatever the order of the list; a group is not drawn itself, but its children are
	const auto group      = std::make_shared<Test_Node>("group", Node_Type::COMPOSITE_MODEL);
	const auto first      = std::make_shared<Test_Node>("first", Node_Type::SHAPE_MODEL);
	const auto grandchild = std::make_shared<Test_Node>("grandchild", Node_Type::SHAPE_MODEL);
	const auto second     = std::make_shared<Test_Node>("second", Node_Type::SHAPE_MODEL);
	const auto alone      = std::make_shared<Test_Node>("alone", Node_Type::SHAPE_MODEL);
	group->add_child(first);
	group->add_child(second);
	first->add_child(grandchild);

	// the list of the scene holds the nodes with a parent too, which are found once, through it
	const std::vector<std::shared_ptr<Node>> nodes{ grandchild, group, second, nullptr, alone, first };
	EXPECT_EQ(names_of(Renderer::collect_drawable_nodes(nodes)), (std::vector<std::string>{ "first", "grandchild", "second", "alone" }));
	EXPECT_TRUE(Renderer::collect_drawable_nodes({}).empty());
}

TEST(RendererTest, LeavesOutTheHiddenNodesTheLightsAndTheExcludedNodeWithWhatIsInsideThem)
{
	const auto root  = std::make_shared<Test_Node>("root", Node_Type::SHAPE_MODEL);
	const auto inner = std::make_shared<Test_Node>("inner", Node_Type::SHAPE_MODEL);
	const auto child = std::make_shared<Test_Node>("child", Node_Type::SHAPE_MODEL);
	const auto light = std::make_shared<Test_Node>("light", Node_Type::LIGHT);
	const auto gizmo = std::make_shared<Test_Node>("gizmo", Node_Type::SHAPE_MODEL);
	root->add_child(inner);
	inner->add_child(child);
	root->add_child(light);
	light->add_child(gizmo);
	const std::vector<std::shared_ptr<Node>> nodes{ root, inner, child, gizmo };
	EXPECT_EQ(names_of(Renderer::collect_drawable_nodes(nodes)), (std::vector<std::string>{ "root", "inner", "child" }));

	// the capture of an environment map leaves out the node whose map it is
	EXPECT_EQ(names_of(Renderer::collect_drawable_nodes(nodes, inner.get())), (std::vector<std::string>{ "root" }));

	// the children of a hidden node are hidden with it, even if they are visible themselves
	inner->set_is_visible(false);
	EXPECT_EQ(names_of(Renderer::collect_drawable_nodes(nodes)), (std::vector<std::string>{ "root" }));
	root->set_is_visible(false);
	EXPECT_TRUE(Renderer::collect_drawable_nodes(nodes).empty());
}

TEST(RendererTest, ReservesTheTextureUnitsAfterTheTextureSlots)
{
	// the texture slots of a material take the units 0 to 13, the shadow maps 14, and the environment map 15: each its own unit,
	// within the 16 that OpenGL 4.5 guarantees for a fragment shader
	EXPECT_EQ(Shader_Library::MAX_TEXTURE_SLOTS, 14u);
	EXPECT_EQ(Renderer::SHADOW_MAP_UNIT, 14u);
	EXPECT_EQ(Renderer::ENVIRONMENT_MAP_UNIT, 15u);
	EXPECT_GE(Renderer::SHADOW_MAP_UNIT, Shader_Library::MAX_TEXTURE_SLOTS);
	EXPECT_GT(Renderer::ENVIRONMENT_MAP_UNIT, Renderer::SHADOW_MAP_UNIT);
	EXPECT_LT(Renderer::ENVIRONMENT_MAP_UNIT, 16u);
}

TEST(RendererTest, TheShadowsAreOnByDefaultAndCanBeSwitchedOff)
{
	Test_Renderer renderer;
	EXPECT_TRUE(renderer.get_is_shadow_mapping_enabled());
	renderer.set_is_shadow_mapping_enabled(false);
	EXPECT_FALSE(renderer.get_is_shadow_mapping_enabled());
}

TEST(RendererTest, TheSizeOfTheShadowMapsCanBeSetWithinItsLimits)
{
	Test_Renderer renderer;
	EXPECT_EQ(renderer.get_shadow_map_size(), 2048u);

	// the limits themselves are valid, and so is the size that is already set
	for (const GLuint size : { Renderer::MIN_SHADOW_MAP_SIZE, Renderer::MAX_SHADOW_MAP_SIZE, 4096u, 4096u })
	{
		EXPECT_TRUE(renderer.set_shadow_map_size(size)) << size;
		EXPECT_EQ(renderer.get_shadow_map_size(), size);
	}

	// a size that is refused keeps the last one
	for (const GLuint size : { 0u, Renderer::MIN_SHADOW_MAP_SIZE - 1, Renderer::MAX_SHADOW_MAP_SIZE + 1 })
		EXPECT_FALSE(renderer.set_shadow_map_size(size)) << size;
	EXPECT_EQ(renderer.get_shadow_map_size(), 4096u);
}

TEST(RendererTest, TheCutOutShadowMapShaderHasRoomForTheTexturesOfEveryShader)
{
	// every texture slot of a shader can be one that it reads as opacity
	std::ifstream     stream{ std::filesystem::path{ ENGINE_UNIT_TESTS_RESOURCES_DIR } / "shaders" / "shadow_map_cut_out.frag.glsl" };
	std::stringstream text;
	text << stream.rdbuf();
	EXPECT_NE(text.str().find("MAX_OPACITY_MAPS	= " + std::to_string(Shader_Library::MAX_TEXTURE_SLOTS) + ";"), std::string::npos);
}

TEST(RendererTest, TheLightingIncludeUsesTheUnitAndTheBindingPointsOfTheRenderer)
{
	// the shaders fix the numbers themselves, so that every program that includes the file has them; they must be the renderer's
	std::ifstream     stream{ std::filesystem::path{ ENGINE_UNIT_TESTS_RESOURCES_DIR } / "shaders" / "include" / "lighting.glsl" };
	std::stringstream text;
	text << stream.rdbuf();
	const std::string source = text.str();
	ASSERT_FALSE(source.empty());

	const std::string shadow_unit   = std::to_string(Renderer::SHADOW_MAP_UNIT);
	const std::string light_binding = std::to_string(Renderer::LIGHT_BUFFER_BINDING);
	const std::string map_binding   = std::to_string(Renderer::SHADOW_MAP_BUFFER_BINDING);
	EXPECT_NE(source.find("layout(binding = " + shadow_unit + ") uniform sampler2DArrayShadow u_shadow_maps;"), std::string::npos);
	EXPECT_NE(source.find("layout(std430, binding = " + light_binding + ") readonly buffer Light_Buffer"), std::string::npos);
	EXPECT_NE(source.find("layout(std430, binding = " + map_binding + ") readonly buffer Shadow_Map_Buffer"), std::string::npos);
	EXPECT_NE(light_binding, map_binding);
}
