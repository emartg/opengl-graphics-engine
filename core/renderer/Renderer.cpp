/*
 * Renderer.cpp
 * Implements the Renderer interface, which is responsible for:
 * - Initializing OpenGL
 * - Creating and managing windows
 * - Rendering graphics
 * - Managing GUI elements
 * - Event polling and buffer swapping
 * - Handling input
 * - Etc.
 * This interface allows for different implementations of renderers based on different windowing libraries,
 * such as GLFW, SDL, etc.
 */

#include "Renderer.h"

#include <bit>
#include <cstddef>
#include <iomanip>
#include <iterator>
#include <map>
#include <sstream>
#include <utility>

#include "SKYBOX.h"      // skybox vertex data
#include "SCREEN_QUAD.h" // screen-quad vertex data
#include "Render_Pass.h"
#include "Light_Data.h"
#include "Material_Preview_Pass.h"
#include "Shadow_Map_Pass.h"
#include "../Core.h"
#include "../Node.h"
#include "../gizmos/Line.h"
#include "../camera/Camera.h"
#include "../light/Light.h"
#include "../light/Directional_Light.h"
#include "../light/Point_Light.h"
#include "../light/Spotlight.h"
#include "../model/Model.h"
#include "../model/mesh/Mesh.h"
#include "../model/mesh/Mesh_Geometry.h"
#include "../shader/Shader.h"
#include "../shader/Shader_Library.h"
#include "../material/Material.h"
#include "../material/Material_Library.h"
#include "../texture/Texture.h"
#include "../utils/geometry/Bounding_Box.h"
#include "../utils/geometry/Frustum.h"
#include "../managers/Node_Manager.h"
#include "../managers/Scene_Manager.h"
#include "../managers/Selection_Manager.h"

// Constructor
// -----------
Renderer::Renderer() : main_render_pass{ new Render_Pass() }, delta_time{ 0.0f }, last_frame_time{ 0.0f } {}

// Destructor
// ----------
Renderer::~Renderer()
{
	// release the OpenGL objects if they were not released yet (see release_resources)
	release_resources();

	// delete the main render pass and nullify the pointer to avoid dangling pointer issues
	if (main_render_pass)
	{
		delete main_render_pass;
		main_render_pass = nullptr;
	}

	std::cout << "[INFO::RENDERER::~Renderer] Renderer destructor called" << std::endl;
}

// Public Static Methods
// ---------------------
GLuint Renderer::get_skybox_face_size(GLint equirect_width, GLint max_size)
{
	// half the width (twice the texels of the quarter of the image that a face spans), as a power of two within the limits
	const GLuint half_width{ equirect_width > 0 ? static_cast<GLuint>(equirect_width) / 2 : 0 };
	GLuint       size{ std::bit_ceil(std::clamp(half_width, MIN_SKYBOX_FACE_SIZE, MAX_SKYBOX_FACE_SIZE)) };
	if (max_size > 0)
		size = std::min(size, static_cast<GLuint>(max_size));
	return size;
}

const char* Renderer::get_screen_debug_mode_name(GLuint mode)
{
	// the names in the order of Screen_Debug_Mode
	static constexpr const char* NAMES[SCREEN_DEBUG_MODE_COUNT]{ "Normal",
																 "Inverted Colors",
																 "Picking Colors",
																 "Solid Color",
																 "Grid Overlay",
																 "G-Buffer Position",
																 "G-Buffer Normal",
																 "G-Buffer Albedo",
																 "G-Buffer Specular",
																 "G-Buffer Shininess",
																 "G-Buffer Depth",
																 "G-Buffer Overview",
																 "Render Path",
																 "Forward and Deferred Difference",
																 "Shadow Map" };
	return mode < SCREEN_DEBUG_MODE_COUNT ? NAMES[mode] : "Unknown";
}

bool Renderer::is_gbuffer_debug_mode(GLuint mode)
{
	// the views of the G-buffer, the Render Path view, which compares the depth of the G-buffer with the depth of the frame, and the
	// Forward and Deferred Difference view, which draws the frame with deferred shading
	return mode >= static_cast<GLuint>(Screen_Debug_Mode::GBUFFER_POSITION) &&
		mode <= static_cast<GLuint>(Screen_Debug_Mode::PATH_DIFFERENCE);
}

const char* Renderer::get_gbuffer_overview_tile_name(GLuint tile)
{
	// the tiles row by row, as screen_quad.frag.glsl draws them (the last two are empty)
	static constexpr const char* NAMES[]{ "Final Image", "Position", "Normal", "Albedo", "Specular", "Shininess", "Depth" };
	return tile < std::size(NAMES) ? NAMES[tile] : "";
}

const char* Renderer::get_render_path_name(Render_Path path)
{
	// the descriptions in the order of Render_Path
	static constexpr const char* NAMES[RENDER_PATH_COUNT]{ "through the G-buffer",
														   "forward, a light gizmo",
														   "forward, transparent",
														   "forward, its shader has no G-buffer stage",
														   "forward, a texture of its material has an opacity below 1" };
	const auto                   index = static_cast<std::size_t>(path);
	return index < RENDER_PATH_COUNT ? NAMES[index] : "unknown";
}

const char* Renderer::get_gbuffer_formats()
{
	// as ensure_gbuffer_render_pass creates the attachments, in the order that resources/shaders/include/gbuffer.glsl writes them
	return "RGBA32F (position), RGBA16F (normal), RGBA8 (albedo), RGBA16F (specular and shininess), 24-bit depth";
}

Renderer::Image_Difference
Renderer::get_image_difference(std::span<const std::uint8_t> first_image, std::span<const std::uint8_t> second_image)
{
	Image_Difference difference{};
	if (first_image.size() != second_image.size() || first_image.size() % 4 != 0)
		return difference; // not two images of the same size (no pixel compared)

	difference.pixel_count = first_image.size() / 4;
	for (std::size_t offset = 0; offset < first_image.size(); offset += 4)
	{
		// the difference of each color channel (the alpha is left out), and the largest of them, which tells whether the pixel differs
		GLuint largest_of_pixel{ 0 };
		for (glm::length_t channel = 0; channel < 3; ++channel)
		{
			const std::uint8_t first    = first_image[offset + static_cast<std::size_t>(channel)];
			const std::uint8_t second   = second_image[offset + static_cast<std::size_t>(channel)];
			const GLuint       value    = static_cast<GLuint>(first > second ? first - second : second - first);
			difference.largest[channel] = std::max(difference.largest[channel], value);
			largest_of_pixel            = std::max(largest_of_pixel, value);
		}
		if (largest_of_pixel > 0)
			++difference.different_pixel_count;
		if (largest_of_pixel > LARGE_IMAGE_DIFFERENCE)
			++difference.large_difference_pixel_count;
	}
	return difference;
}

void Renderer::sort_back_to_front(std::vector<std::shared_ptr<Node>>& nodes, const glm::vec3& viewpoint)
{
	std::sort(nodes.begin(), nodes.end(), [&viewpoint](const std::shared_ptr<Node>& a, const std::shared_ptr<Node>& b) {
		// compute the distance from the viewpoint to each node using their world positions
		const float dist_a = glm::length(viewpoint - a->get_world_position());
		const float dist_b = glm::length(viewpoint - b->get_world_position());
		return dist_a > dist_b; // sort in descending order (back-to-front)
	});
}

std::vector<std::shared_ptr<Node>>
Renderer::collect_drawable_nodes(const std::vector<std::shared_ptr<Node>>& nodes, const Node* excluded_node)
{
	// the nodes to visit, the next one at the end: each list is added from its last node to its first, so that the nodes are
	// visited in the order of the lists, and the children of a node just after it
	std::vector<std::shared_ptr<Node>> drawable_nodes, pending_nodes;
	for (auto node = nodes.rbegin(); node != nodes.rend(); ++node)
		if (*node && !(*node)->get_parent())
			pending_nodes.push_back(*node);
	while (!pending_nodes.empty())
	{
		const auto node = pending_nodes.back();
		pending_nodes.pop_back();

		// what is inside a hidden node is hidden too, and a light in a hierarchy is drawn with the gizmos of the lights (see
		// render_scene_passes), together with its gizmo, which is its child
		if (!node || node.get() == excluded_node || !node->get_is_visible() || node->get_type() == Node_Type::LIGHT)
			continue;

		// a pure container has no geometry to draw
		if (node->get_type() != Node_Type::COMPOSITE_MODEL)
			drawable_nodes.push_back(node);

		const auto children = node->get_children();
		pending_nodes.insert(pending_nodes.end(), children.rbegin(), children.rend());
	}
	return drawable_nodes;
}

// Public Methods
// --------------
void Renderer::release_resources()
{
	// deallocate the OpenGL objects of the main render pass (the object itself is deleted by the destructor)
	if (main_render_pass)
		main_render_pass->deallocate_resources();
	release_gbuffer_render_pass();
	comparison_render_pass.reset(); // its destructor releases its OpenGL objects
	is_comparison_complete = false;
	coverage_render_pass.reset();
	is_coverage_complete = false;
	shadow_map_pass.reset();
	shadow_maps.clear();
	material_preview_pass.reset();
	material_preview_cache.clear();
	has_material_preview_error = false;

	// delete screen-quad GL objects if created, and reset their ids (so that they are not deleted twice)
	if (screen_quad_ebo)
		glDeleteBuffers(1, &screen_quad_ebo);
	if (screen_quad_vbo)
		glDeleteBuffers(1, &screen_quad_vbo);
	if (screen_quad_vao)
		glDeleteVertexArrays(1, &screen_quad_vao);
	screen_quad_ebo = screen_quad_vbo = screen_quad_vao = 0;

	// delete skybox GL objects if created, and reset their ids
	if (skybox_ebo)
		glDeleteBuffers(1, &skybox_ebo);
	if (skybox_vbo)
		glDeleteBuffers(1, &skybox_vbo);
	if (skybox_vao)
		glDeleteVertexArrays(1, &skybox_vao);
	skybox_ebo = skybox_vbo = skybox_vao = 0;

	// clean up dynamic environment map FBOs, RBOs, and cubemap textures
	for (auto& [id, entry] : dynamic_env_maps) release_dynamic_env_map(entry);
	dynamic_env_maps.clear();

	// delete the instance buffer if created, and reset its id
	if (instance_vbo)
		glDeleteBuffers(1, &instance_vbo);
	instance_vbo = 0;

	// delete the light buffer if created, and reset its id
	if (light_ssbo)
		glDeleteBuffers(1, &light_ssbo);
	light_ssbo = 0;

	// delete the buffer of the shadow maps if created, and reset its id
	if (shadow_map_ssbo)
		glDeleteBuffers(1, &shadow_map_ssbo);
	shadow_map_ssbo = 0;
}

void Renderer::config_opengl() const
{
	// depth buffer configuration:
	// 1. Enable the depth test
	// 2. Set the depth function to GL_LESS, which is the default depth function,
	//    i.e., discard fragments whose depth value is greater than or equal to
	//    the current fragment's depth value
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LESS); // default depth function (discard fragments behind the current fragment)

	// stencil buffer configuration:
	// 1. Enable the stencil test
	// 2. Set the stencil operation to the default operation, which means that
	//    the stencil value will not be modified by the stencil test whatever the outcome
	//    of the depth and stencil tests is
	// 3. Set the stencil function to pass only if the stencil value is not equal
	//    to the reference value, which is set to 1 in this case
	glEnable(GL_STENCIL_TEST);
	glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
	glStencilFunc(GL_NOTEQUAL, 1, 0xFF);

	// texture configuration:
	glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS); // enable seamless cubemap sampling

	// face culling configuration:
	glEnable(GL_CULL_FACE); // enable face culling
	glCullFace(GL_BACK);    // cull back faces (default)
	glFrontFace(GL_CCW);    // counter-clockwise wound faces are front faces (default)

	// blending configuration:
	glEnable(GL_BLEND);                                // enable blending
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); // standard alpha blending function (default)
	glBlendEquation(GL_FUNC_ADD);                      // standard blend equation (default)
}

bool Renderer::check_opengl_limits() const
{
	GLint max_draw_buffers{ 0 }, max_color_attachments{ 0 }, max_texture_units{ 0 };
	glGetIntegerv(GL_MAX_DRAW_BUFFERS, &max_draw_buffers);
	glGetIntegerv(GL_MAX_COLOR_ATTACHMENTS, &max_color_attachments);
	glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS, &max_texture_units); // the units of a fragment shader
	std::cout << "[INFO::RENDERER::check_opengl_limits] Draw buffers: " << max_draw_buffers
			  << ", color attachments: " << max_color_attachments << ", texture image units of a fragment shader: " << max_texture_units
			  << std::endl;

	// the G-buffer writes its attachments at once, and a material shader samples its texture slots and the environment map
	bool is_enough{ true };
	if (max_draw_buffers < static_cast<GLint>(GBUFFER_ATTACHMENT_COUNT) ||
		max_color_attachments < static_cast<GLint>(GBUFFER_ATTACHMENT_COUNT))
	{
		std::cerr << "[WARNING::RENDERER::check_opengl_limits] The G-buffer needs " << GBUFFER_ATTACHMENT_COUNT
				  << " draw buffers and color attachments, so the G-buffer views may show nothing" << std::endl;
		is_enough = false;
	}
	if (max_texture_units < static_cast<GLint>(ENVIRONMENT_MAP_UNIT + 1))
	{
		std::cerr << "[WARNING::RENDERER::check_opengl_limits] The materials use " << ENVIRONMENT_MAP_UNIT + 1
				  << " texture units in a fragment shader, so the textures of some materials may not be sampled" << std::endl;
		is_enough = false;
	}
	return is_enough;
}

void Renderer::clear_buffers(Buffer_Type buffer_type) const
{
	GLbitfield mask = 0;
	switch (buffer_type)
	{
		case Buffer_Type::COLOR: mask |= GL_COLOR_BUFFER_BIT; break;
		case Buffer_Type::DEPTH: mask |= GL_DEPTH_BUFFER_BIT; break;
		case Buffer_Type::STENCIL: mask |= GL_STENCIL_BUFFER_BIT; break;
		case Buffer_Type::COLOR_DEPTH: mask |= GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT; break;
		case Buffer_Type::COLOR_STENCIL: mask |= GL_COLOR_BUFFER_BIT | GL_STENCIL_BUFFER_BIT; break;
		case Buffer_Type::DEPTH_STENCIL: mask |= GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT; break;
		case Buffer_Type::ALL:
		default: mask |= GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT; break;
	}
	glClear(mask); // clear the specified buffers
}

std::optional<GLfloat> Renderer::read_scene_depth(GLint x, GLint y) const
{
	if (!main_render_pass || main_render_pass->get_fbo_id() == 0 || x < 0 || y < 0 || x >= static_cast<GLint>(offscreen_width) ||
		y >= static_cast<GLint>(offscreen_height))
		return std::nullopt;

	// read the depth from the offscreen pass (OpenGL counts its rows from the bottom), and put the read framebuffer back
	GLint previous_read_framebuffer{ 0 };
	glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &previous_read_framebuffer);
	glBindFramebuffer(GL_READ_FRAMEBUFFER, main_render_pass->get_fbo_id());
	GLfloat depth{ 1.0f };
	glReadPixels(x, static_cast<GLint>(offscreen_height) - 1 - y, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &depth);
	glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(previous_read_framebuffer));
	return depth;
}

std::optional<glm::vec3> Renderer::read_scene_point(GLint x, GLint y) const
{
	const std::optional<GLfloat> depth{ read_scene_depth(x, y) };
	if (!depth || *depth >= 1.0f)
		return std::nullopt; // nothing was drawn there, or only the sky
	return Camera::unproject(x + 0.5f, y + 0.5f, *depth, offscreen_width, offscreen_height, scene_view_projection);
}

void Renderer::set_viewport(int width, int height) const
{
	glViewport(0, 0, width, height);
}

void Renderer::set_clear_color(float r, float g, float b, float a) const
{
	glClearColor(r, g, b, a); // alpha is optional, default is 1.0f
}

bool Renderer::set_shaders(const Shader_Library& shader_library)
{
	// names of the shaders used by the render passes, and the member variables that hold them
	const std::pair<const char*, std::shared_ptr<Shader>*> required_shaders[]{
		{ "Single Albedo Shader", &single_albedo_shader },
		{ "Screen Quad Shader", &screen_quad_shader },
		{ "Picking Shader", &picking_shader },
		{ "Skybox Shader", &skybox_shader },
		{ "Equirectangular to Cubemap Shader", &equirect_to_cubemap_shader },
		{ "Deferred Lighting Shader", &deferred_lighting_shader },
		{ "Shadow Map Shader", &shadow_map_shader },
		{ "Cut-Out Shadow Map Shader", &cut_out_shadow_map_shader },
	};

	bool has_all_shaders = true;
	for (const auto& [name, member] : required_shaders)
	{
		*member = shader_library.get(name);
		if (!*member)
		{ // if the library does not have the shader, print an error message (and keep checking the rest)
			std::cerr << "[ERROR::RENDERER::set_shaders] The shader library has no shader named '" << name << "'" << std::endl;
			has_all_shaders = false;
		}
	}
	return has_all_shaders;
}

std::size_t Renderer::get_render_path_node_count(Render_Path path) const
{
	const auto index = static_cast<std::size_t>(path);
	return index < RENDER_PATH_COUNT ? render_path_node_counts[index] : 0;
}

std::size_t Renderer::get_shadow_map_memory_size() const
{
	return shadow_map_pass ? shadow_map_pass->get_memory_size() : 0;
}

const Renderer::Shadow_Map* Renderer::get_shown_shadow_map() const
{
	if (shadow_maps.empty())
		return nullptr;
	const auto chosen_map = std::find_if(shadow_maps.begin(), shadow_maps.end(), [this](const Shadow_Map& map) {
		return map.light_id == shown_shadow_map_light_id;
	});
	return chosen_map != shadow_maps.end() ? &*chosen_map : &shadow_maps.front();
}

void Renderer::set_is_shadow_mapping_enabled(bool is_enabled)
{
	if (is_enabled == is_shadow_mapping_enabled)
		return; // reported only when it changes
	is_shadow_mapping_enabled = is_enabled;
	if (is_enabled)
		std::cout << "[INFO::RENDERER::set_is_shadow_mapping_enabled] Shadows on: the opaque objects are drawn into a shadow map of "
				  << shadow_map_size << " x " << shadow_map_size << " for each directional light with shadows (at most " << MAX_SHADOW_MAPS
				  << ") before each frame" << std::endl;
	else
		std::cout << "[INFO::RENDERER::set_is_shadow_mapping_enabled] Shadows off" << std::endl;
}

bool Renderer::set_shadow_map_size(GLuint size)
{
	static_assert(MIN_SHADOW_MAP_SIZE >= Shadow_Projection::MIN_MAP_SIZE, "Every size must be one that a shadow projection can fit");
	if (size < MIN_SHADOW_MAP_SIZE || size > MAX_SHADOW_MAP_SIZE)
		return false;
	if (size == shadow_map_size)
		return true;        // reported only when it changes
	shadow_map_size = size; // update_shadow_maps creates the maps again, if they are drawn
	std::cout << "[INFO::RENDERER::set_shadow_map_size] Shadow maps of " << size << " x " << size << " from the next frame on" << std::endl;
	return true;
}

void Renderer::set_shown_shadow_map_light_id(std::uint32_t light_id)
{
	if (light_id == shown_shadow_map_light_id)
		return; // reported only when it changes
	shown_shadow_map_light_id   = light_id;
	const Shadow_Map* const map = get_shown_shadow_map();
	std::cout << "[INFO::RENDERER::set_shown_shadow_map_light_id] The Shadow Map view shows "
			  << (map ? "the map of the light '" + map->light_name + "'" : std::string{ "the first shadow map, once there is one" })
			  << std::endl;
}

void Renderer::set_is_deferred_shading_enabled(bool is_enabled)
{
	if (is_enabled == is_deferred_shading_enabled)
		return; // reported only when it changes
	is_deferred_shading_enabled = is_enabled;
	if (is_enabled)
		std::cout << "[INFO::RENDERER::set_is_deferred_shading_enabled] Deferred shading on: the opaque objects whose shaders have a "
					 "G-buffer stage are drawn into the G-buffer and lit once per pixel, the other objects forward"
				  << std::endl;
	else
		std::cout << "[INFO::RENDERER::set_is_deferred_shading_enabled] Deferred shading off: every object is drawn forward" << std::endl;
}

void Renderer::set_isolated_light_id(std::uint32_t light_id)
{
	if (light_id == isolated_light_id)
		return; // reported only when it changes
	if (light_id == 0)
	{
		isolated_light_id = 0;
		std::cout << "[INFO::RENDERER::set_isolated_light_id] Light isolation off: every light lights the frame" << std::endl;
		return;
	}

	// the light must be one of the scene (its name is given in the message)
	auto core = Core::get_instance();
	for (const auto& node : core->get_node_manager()->get_nodes(Node_Type::LIGHT))
	{
		if (node && node->get_id() == light_id)
		{
			isolated_light_id = light_id;
			std::cout << "[INFO::RENDERER::set_isolated_light_id] Light isolation: only the light '" << node->get_name()
					  << "' lights the frame" << std::endl;
			return;
		}
	}
	isolated_light_id = 0;
	std::cerr << "[WARNING::RENDERER::set_isolated_light_id] No light of the scene has the identifier " << light_id
			  << ", so every light lights the frame" << std::endl;
}

void Renderer::frame_start_config()
{
	poll_io_events(); // poll IO events (keyboard, mouse, etc.)

	build_gui(); // set up the GUI for the frame

	// update time attributes
	GLfloat current_frame = static_cast<GLfloat>(get_time());
	delta_time            = current_frame - last_frame_time;
	last_frame_time       = current_frame;

	ensure_offscren_render_pass();   // ensure the offscreen target matches the scene viewport (which the GUI may have just changed)
	ensure_gbuffer_render_pass();    // the G-buffer exists, with the same size, only while a G-buffer view is shown
	ensure_comparison_render_pass(); // the pass of the forward image exists only while the Forward and Deferred Difference view is
									 // shown
	ensure_coverage_render_pass();   // the pass that marks the transparent nodes exists only while the Render Path view is shown

	auto  core          = Core::get_instance();
	auto& scene_manager = core->get_scene_manager();
	auto& camera        = scene_manager->get_camera();

	// perform all pre-render passes (cubemap generation, dynamic reflections, etc.)
	// before binding the main render pass and setting up the main camera

	// draw the shadow maps of the directional lights first, since they do not depend on the camera and serve every pass that
	// lights the scene, the captures of the environment maps included
	check_isolated_light();
	update_shadow_maps();
	upload_shadow_maps();

	// upload the lights of the scene to the light buffer, used by the lit shaders in every pass of the frame
	upload_lights();

	// ensure the skybox is a valid cubemap texture early (needed for environment mapping)
	// and update per-object dynamic environment maps (if any)
	if (scene_manager->get_skybox())
		convert_hdr_to_cubemap_if_needed();
	update_dynamic_env_maps();

	// draw the previews of the materials that the GUI has just asked for, before the scene, which sets the matrices of every shader
	// again
	render_material_previews();

	// process pending picking request before main scene rendering
	core->get_selection_manager()->process_pending_pick(camera.get(), core->get_node_manager().get());

	// bind offscreen FBO and clear it
	main_render_pass->bind();
	set_clear_color(0.1f, 0.1f, 0.1f);
	clear_buffers(Buffer_Type::ALL);
}

void Renderer::render_scene()
{
	//// start measuring time for performance profiling
	// auto start_time{ std::chrono::high_resolution_clock::now() };

	auto core = Core::get_instance(); // get the core instance
	if (!core)                        // ensure the core instance is valid before proceeding
	{                                 // if the core instance is null, print an error message and return
		std::cerr << "[ERROR::RENDERER::render_scene] Core instance is null" << std::endl;
		return;
	}

	// get the node manager, scene manager, and camera from the core instance
	auto& node_manager  = core->get_node_manager();
	auto& scene_manager = core->get_scene_manager();
	auto& camera        = scene_manager->get_camera();

	// ensure camera and shaders are valid before proceeding
	if (!camera || !single_albedo_shader || !screen_quad_shader || !picking_shader || !skybox_shader || !equirect_to_cubemap_shader ||
		!deferred_lighting_shader || !shadow_map_shader || !cut_out_shadow_map_shader)
	{ // if any of them are null, print an error message and return
		std::cerr << "[ERROR::RENDERER::render_scene] Camera or shaders aren't set up correctly" << std::endl;
		return;
	}

	// compute view and projection transformations (the aspect ratio is the one of the scene viewport, where the scene is shown)
	const Scene_Viewport scene_viewport{ core->get_scene_viewport() };
	glm::mat4            projection = camera->get_projection_matrix(scene_viewport.width, scene_viewport.height);
	glm::mat4            view       = camera->get_view_matrix();
	scene_view_projection           = projection * view; // the depth of this frame is read with it (see read_scene_point)

	// transpose of the upper-left 3x3 submatrix of the view matrix, used for environment mapping
	// (i.e., the inverse matrix of the rotation part of the view matrix)
	glm::mat3 inv_view_rot = glm::transpose(glm::mat3(view));

	// set the view and projection matrices, and the inverse view rotation (used by the shaders that sample
	// environment maps), for each shader program of the shader library
	for (const auto& shader : core->get_shader_library()->get_shaders())
	{
		shader->use();
		shader->set_mat4("u_view", view);
		shader->set_mat4("u_projection", projection);
		shader->set_mat3("u_inv_view_rot", inv_view_rot);
		// the G-buffer variant of the shader is not in the library, and has the same vertex stage
		if (const Shader* gbuffer_variant = shader->get_gbuffer_variant())
		{
			gbuffer_variant->use();
			gbuffer_variant->set_mat4("u_view", view);
			gbuffer_variant->set_mat4("u_projection", projection);
		}
	}

	// flatten the scene graph into a single list of drawable nodes: those that are visible and have geometry to render
	std::vector<std::shared_ptr<Node>> drawable_nodes = collect_drawable_nodes(node_manager->get_nodes(Node_Type::MODEL));

	// frustum culling: skip the nodes whose bounding box is completely outside the camera's view
	// (nodes without a valid bounding box, i.e., without meshes, are kept, since they cannot be tested)
	drawable_node_count = drawable_nodes.size();
	culled_node_count   = 0;
	if (is_frustum_culling_enabled)
	{
		const Frustum frustum{ projection * view };
		std::erase_if(drawable_nodes, [&frustum](const std::shared_ptr<Node>& node) {
			const Bounding_Box bounding_box = node->get_world_bounding_box();
			return bounding_box.is_valid() && !frustum.intersects(bounding_box);
		});
		culled_node_count = drawable_node_count - drawable_nodes.size();
	}

	// separate all drawable nodes into opaque and transparent lists for correct rendering order, by their render path (see
	// get_render_path), which is counted for each node; while there is a G-buffer, the opaque nodes are also separated into
	// those that the G-buffer can draw and the others (the order of the nodes is kept in every list)
	const bool               has_gbuffer = gbuffer_render_pass && is_gbuffer_complete;
	std::vector<Render_Path> paths;
	Frame_Nodes              frame_nodes;
	paths.reserve(drawable_nodes.size());
	frame_nodes.opaque.reserve(drawable_nodes.size());
	frame_nodes.transparent.reserve(drawable_nodes.size());
	render_path_node_counts.fill(0);
	for (const auto& node : drawable_nodes)
	{
		const Render_Path path = get_render_path(*node);
		paths.push_back(path);
		++render_path_node_counts[static_cast<std::size_t>(path)];
		if (path == Render_Path::FORWARD_TRANSPARENT) // a node drawn with an opacity below 1
			frame_nodes.transparent.push_back(node);
		else // otherwise, consider it opaque
		{
			frame_nodes.opaque.push_back(node);
			if (has_gbuffer)
				(path == Render_Path::DEFERRED ? frame_nodes.deferred : frame_nodes.forward_opaque).push_back(node);
		}
	}

	// sort transparent nodes back-to-front based on their distance to the camera for correct blending
	sort_back_to_front(frame_nodes.transparent, camera->get_position());

	// the Forward and Deferred Difference view draws the frame twice: forward into the comparison pass (cleared as frame_start_config
	// clears the main pass), then with deferred shading into the main pass, so that the composite shows their difference
	const bool has_comparison = has_gbuffer && comparison_render_pass && is_comparison_complete &&
		screen_debug_params.debug_mode == static_cast<GLuint>(Screen_Debug_Mode::PATH_DIFFERENCE);
	if (has_comparison)
	{
		comparison_render_pass->bind();
		set_clear_color(0.1f, 0.1f, 0.1f);
		clear_buffers(Buffer_Type::ALL);
		render_scene_passes(frame_nodes, false, view, projection);
		main_render_pass->bind();
	}

	// the frame, into the main pass: with deferred shading (also for the Forward and Deferred Difference view) when there is a
	// G-buffer, forward otherwise; the counts of the last frame are the ones of this drawing
	const bool              is_deferred = (is_deferred_shading_enabled || has_comparison) && has_gbuffer;
	const Scene_Pass_Counts counts      = render_scene_passes(frame_nodes, is_deferred, view, projection);
	instanced_node_count                = counts.gbuffer_counts.node_count + counts.forward_counts.node_count;
	instanced_draw_call_count           = counts.gbuffer_counts.draw_call_count + counts.forward_counts.draw_call_count;
	render_path_node_counts[static_cast<std::size_t>(Render_Path::FORWARD_GIZMO)] += counts.gizmo_count;
	if (!is_deferred)
		gbuffer_node_count = 0; // set by render_gbuffer_pass, below for a G-buffer view

	// G-buffer pass of the G-buffer views while deferred shading is off (the G-buffer exists then only for a view, see
	// ensure_gbuffer_render_pass): the nodes that deferred shading would draw into the G-buffer are drawn into it after the frame,
	// which they do not change
	if (!is_deferred && has_gbuffer)
		render_gbuffer_pass(frame_nodes.deferred, view);

	// the difference of the two images of the Forward and Deferred Difference view, which the composite shows (none otherwise)
	if (has_comparison)
		measure_path_difference();
	else
		path_difference = Image_Difference{};

	// coverage pass of the Render Path view: the transparent nodes of the frame that was just drawn write no depth, so the view
	// cannot find them by it, and their pixels are marked apart (the pass exists only while the view is shown)
	if (coverage_render_pass && is_coverage_complete)
		render_coverage_pass(frame_nodes.transparent);

	// after the scene is rendered offscreen, composite to the default framebuffer
	composite_to_screen();

	// the frame breakdown asked for (once)
	if (is_frame_breakdown_requested)
	{
		is_frame_breakdown_requested = false;
		print_frame_breakdown(drawable_nodes, paths, is_deferred, has_comparison, counts);
	}

	//// stop measuring time for performance profiling
	// auto end_time{ std::chrono::high_resolution_clock::now() };

	//// calculate the elapsed time in milliseconds and store it in the elapsed_time variable
	// auto elapsed_time = std::chrono::duration_cast<std::chrono::milliseconds>(end_time - start_time).count();

	//// print the elapsed time for rendering the scene with a counter to avoid spamming the console
	// static uint32_t render_counter = 0;
	// if ((render_counter++ % 60) == 0) // print every 60 frames
	//	std::cout << "[INFO::RENDERER::render_scene] Scene rendered in "
	//	<< elapsed_time << " ms" << std::endl;
}

void Renderer::frame_end_config() const
{
	swap_buffers();
}

Renderer::Scene_Pass_Counts
Renderer::render_scene_passes(const Frame_Nodes& nodes, bool is_deferred, glm::mat4& view, glm::mat4& projection)
{
	auto  core          = Core::get_instance();
	auto& scene_manager = core->get_scene_manager();
	// lights of the scene, whose gizmos are drawn (their data is uploaded to the light buffer by upload_lights(), in
	// frame_start_config())
	auto& lights = core->get_node_manager()->get_nodes(Node_Type::LIGHT);

	// opaque pass: render all opaque geometry first to ensure correct depth testing and early z-culling. With deferred shading,
	// the nodes that the G-buffer can draw are drawn into it and lit once per pixel, the depth of the G-buffer is copied into the
	// bound pass, and the other opaque nodes are drawn forward against it; otherwise, every opaque node is drawn forward
	Scene_Pass_Counts counts{};
	if (is_deferred)
	{
		counts.gbuffer_counts = render_gbuffer_pass(nodes.deferred, view);
		render_deferred_lighting_pass(view);
		counts.forward_counts = render_opaque_nodes(nodes.forward_opaque);
	}
	else
		counts.forward_counts = render_opaque_nodes(nodes.opaque);

	// skybox pass: render the skybox after opaque geometry, but before transparent geometry rendering
	// (this ensures the skybox is rendered behind all opaque geometry, but does not interfere with
	// transparent geometry rendering, which may require depth sorting and blending with the skybox)
	auto& skybox_texture = scene_manager->get_skybox();
	if (skybox_texture)
	{ // if a skybox texture is set, proceed to render the skybox
		// perform (or retry) HDR to cubemap conversion if needed
		convert_hdr_to_cubemap_if_needed();

		skybox_texture = scene_manager->get_skybox(); // refresh pointer (conversion replaces the texture)

		// render the skybox only if the texture is a cubemap now
		if (skybox_texture && skybox_texture->get_texture_type() == Texture_Type::CUBEMAP)
		{ // if the skybox texture is now a cubemap, render the skybox
			if (!skybox_vao)
				init_skybox_cube(); // initialize the skybox cube if not done yet
			render_skybox_cube(skybox_texture, view, projection);
			counts.has_skybox = true;
		}
		else if (skybox_texture && skybox_texture->get_texture_type() == Texture_Type::HDR_EQUIRECTANGULAR)
		{ // if the skybox is still HDR, print a warning message but continue rendering
			// only warn occasionally (avoid spamming every frame)
			static uint32_t warn_counter = 0;
			if ((warn_counter++ % 240) == 0)
				std::cerr << "[WARNING::RENDERER::render_scene] "
							 "Skybox still HDR (conversion pending)"
						  << std::endl;
		}
	}

	// transparent pass: render all transparent nodes after opaque geometry and skybox
	// to ensure correct blending with the background and other geometry, and to allow depth testing
	// against the opaque geometry and skybox (but not against other transparent nodes,
	// which is why they are sorted back-to-front)
	glDepthMask(GL_FALSE); // disable depth writing for transparent pass to allow blending with background
	for (const auto& node : nodes.transparent) render_node(node);
	glDepthMask(GL_TRUE); // re-enable depth writing after transparent pass

	// disable face culling for light gizmos to ensure they are always visible
	glDisable(GL_CULL_FACE);

	// set rendering mode to wireframe for light gizmos
	glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);

	// iterate over the vector of lights and render their gizmo children (if any), counting them
	for (const auto& node : lights)
	{
		// dynamically cast the node to a Light object
		auto light = std::dynamic_pointer_cast<Light>(node);
		if (!light)
			continue; // if the cast fails, skip to the next node

		// set up the single albedo shader for rendering light gizmos
		single_albedo_shader->use();
		single_albedo_shader->set_mat4("u_projection", projection);
		single_albedo_shader->set_mat4("u_view", view);

		auto gizmo = light->get_gizmo();
		if (gizmo)
		{
			if (!gizmo->get_is_visible())
				continue; // skip invisible gizmos

			// set the model matrix and albedo color for the light gizmo
			// the world model matrix, so that the gizmo of a light follows the parent of the light
			single_albedo_shader->set_mat4("u_model", gizmo->get_world_model_matrix());
			// use light's diffuse color for the gizmo (to match light color)
			single_albedo_shader->set_vec3("u_albedo", light->get_diffuse());

			gizmo->draw(); // draw the light gizmo
			++counts.gizmo_count;

			// for directional lights, also render the direction line as part of the gizmo
			if (light->get_light_type() == Light_Type::DIRECTIONAL_LIGHT)
			{
				auto directional_light = std::dynamic_pointer_cast<Directional_Light>(light);
				if (directional_light)
				{
					auto& direction_line = directional_light->get_gizmo_direction_line();
					if (direction_line)
					{
						// set the model matrix and albedo color for the direction line: the vertices of the line are
						// relative to the parent of the light, like its position and direction
						single_albedo_shader->set_mat4("u_model", directional_light->get_world_model_matrix());
						// use light's diffuse color for the direction line (to match light color)
						single_albedo_shader->set_vec3("u_albedo", directional_light->get_diffuse());

						direction_line->draw(); // draw the directional light direction line
					}
				}
			}
		}
	}

	// reset rendering mode to fill after rendering the light gizmos
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

	// re-enable face culling after rendering the light gizmos
	glEnable(GL_CULL_FACE);
	return counts;
}

// Protected Methods
// -----------------
void Renderer::render_node(const std::shared_ptr<Node>& node, Draw_Stage stage)
{
	if (!node)
	{ // if the node is null, print an error message and return
		std::cerr << "[ERROR::RENDERER::render_node] Node is null" << std::endl;
		return;
	}

	if (!node->get_is_visible())
		return; // if the node is not visible, skip rendering

	// a gizmo is drawn forward only (it has no material, see get_render_path, and casts no shadow, see is_shadow_caster)
	if (stage != Draw_Stage::FORWARD && node->get_gizmo_type() != Gizmo_Type::NONE)
		return;

	// handle two-sided nodes by disabling face culling temporarily if needed
	const GLboolean cull_was_enabled     = glIsEnabled(GL_CULL_FACE);
	const bool      need_disable_culling = node->get_is_two_sided();
	if (need_disable_culling && cull_was_enabled)
		glDisable(GL_CULL_FACE);

	// render the node based on its gizmo type
	switch (node->get_gizmo_type())
	{
		case Gizmo_Type::NONE: // if the node is not a gizmo, render its meshes (if any) with their materials
		{
			glPolygonMode(GL_FRONT_AND_BACK, GL_FILL); // fill mode for regular nodes
			draw_model_meshes(*node, stage);
		}
		break;
		// gizmos for light sources (DIRECTIONAL_LIGHT, POINT_LIGHT, SPOTLIGHT)
		// are all rendered with the single albedo shader and in wireframe mode
		case Gizmo_Type::DIRECTIONAL_LIGHT:
		case Gizmo_Type::POINT_LIGHT:
		case Gizmo_Type::SPOTLIGHT:
		{
			single_albedo_shader->use();
			// a gizmo has the color of its light (white without one)
			const auto light = std::dynamic_pointer_cast<Light>(node->get_parent());
			single_albedo_shader->set_vec3("u_albedo", light ? light->get_diffuse() : glm::vec3{ 1.0f });
			single_albedo_shader->set_mat4("u_model", node->get_world_model_matrix());

			glPolygonMode(GL_FRONT_AND_BACK, GL_LINE); // line mode for light gizmos
			node->draw(*single_albedo_shader);
		}
		break;
		default: // if the gizmo type is unknown, print an error message
			std::cerr << "[ERROR::RENDERER::render_node] Unknown gizmo type for node: " << node->get_name() << std::endl;
			break;
	}

	// re-enable face culling if it was previously enabled
	if (need_disable_culling && cull_was_enabled)
		glEnable(GL_CULL_FACE);
}

std::shared_ptr<Material> Renderer::get_mesh_material(const Node& node, const Mesh& mesh) const
{
	// the node's material (which replaces the materials of all its meshes), the mesh's own material
	// (e.g., the material of an imported model), or the default material
	if (node.get_material())
		return node.get_material();
	if (mesh.get_material())
		return mesh.get_material();
	return Core::get_instance()->get_material_library()->get(Material_Library::DEFAULT_MATERIAL);
}

bool Renderer::is_transparent(const Node& node) const
{
	if (node.get_gizmo_type() != Gizmo_Type::NONE)
		return false; // gizmos are drawn opaque, in the color of their light
	for (const auto& mesh : node.get_meshes())
	{
		if (!mesh)
			continue;
		const auto material = get_mesh_material(node, *mesh);
		if (material && material->get_opacity(node.get_material_overrides()) < 1.0f)
			return true;
	}
	return false;
}

Render_Path Renderer::get_render_path(const Node& node) const
{
	if (node.get_gizmo_type() != Gizmo_Type::NONE)
		return Render_Path::FORWARD_GIZMO;
	if (is_transparent(node)) // blended with what is behind it, which the G-buffer cannot hold
		return Render_Path::FORWARD_TRANSPARENT;

	for (const auto& mesh : node.get_meshes())
	{
		if (!mesh)
			continue;
		const auto material = get_mesh_material(node, *mesh);
		const auto shader   = material ? material->get_shader() : nullptr;

		// the shader must have a G-buffer stage whose program works (a failed reload keeps the previous program)
		const Shader* gbuffer_variant = shader ? shader->get_gbuffer_variant() : nullptr;
		if (!gbuffer_variant || gbuffer_variant->get_shader_program_id() == 0)
			return Render_Path::FORWARD_WITHOUT_GBUFFER_STAGE;

		// a texture that the shader reads as opacity, with a texel below 1, may blend (the G-buffer stage discards only the
		// texels that are cut out)
		if (!material->get_opacity_maps().empty())
			return Render_Path::FORWARD_TRANSLUCENT_TEXTURE;
	}
	return Render_Path::DEFERRED;
}

bool Renderer::is_shadow_caster(const Node& node) const
{
	return node.get_gizmo_type() == Gizmo_Type::NONE && node.casts_shadows() && node.get_local_bounding_box().is_valid() &&
		!is_transparent(node);
}

const Shader& Renderer::bind_shadow_map_shader(const Material& material) const
{
	const auto opacity_maps = material.get_opacity_maps();
	if (opacity_maps.empty())
	{
		shadow_map_shader->use();
		return *shadow_map_shader;
	}

	// the textures that cut parts out, on the first units (there are never more than the texture slots of a shader)
	cut_out_shadow_map_shader->use();
	for (std::size_t i = 0; i < opacity_maps.size(); ++i)
	{
		const std::string index = "[" + std::to_string(i) + "]";
		opacity_maps[i].texture->bind(static_cast<GLuint>(i));
		cut_out_shadow_map_shader->set_int("u_opacity_maps" + index, static_cast<GLint>(i));
		cut_out_shadow_map_shader->set_int("u_opacity_channels" + index, opacity_maps[i].channel);
	}
	cut_out_shadow_map_shader->set_int("u_opacity_map_count", static_cast<GLint>(opacity_maps.size()));
	glActiveTexture(GL_TEXTURE0); // leave the first unit active, as the rest of the renderer expects
	return *cut_out_shadow_map_shader;
}

const Shader* Renderer::bind_material(const Material& material, const Node& node, Draw_Stage stage) const
{
	// a shadow map holds only depths, so all it needs is the place of the node, and the holes of the material's textures
	if (stage == Draw_Stage::SHADOW)
	{
		const Shader& shadow_shader = bind_shadow_map_shader(material);
		shadow_shader.set_mat4("u_model", node.get_world_model_matrix());
		return &shadow_shader;
	}

	if (!material.get_shader())
	{ // if the material has no shader, print an error message and return
		std::cerr << "[ERROR::RENDERER::bind_material] The material " << material.get_name() << " has no shader" << std::endl;
		return nullptr;
	}

	// the program of the stage: the material's shader, or its G-buffer variant (which get_render_path checked)
	const Shader* program = stage == Draw_Stage::GBUFFER ? material.get_shader()->get_gbuffer_variant() : material.get_shader().get();
	if (!program)
	{
		std::cerr << "[ERROR::RENDERER::bind_material] The shader of the material " << material.get_name() << " has no G-buffer stage"
				  << std::endl;
		return nullptr;
	}

	// use the program, and set the material parameters and textures, the parameters that the node overrides, and the node's
	// world model matrix
	program->use();
	material.apply_to(*program);
	// the overrides that the material blocks are left out; checked here, for each material that draws the node, since a
	// node can be drawn with several materials, and its material can change
	if (!node.get_material_overrides().empty())
		material.apply_to(*program, material.get_allowed_overrides(node.get_material_overrides()));
	program->set_mat4("u_model", node.get_world_model_matrix());
	// the G-buffer stage samples no environment map (the materials that do are drawn forward)
	if (stage == Draw_Stage::FORWARD && material.get_environment_mode() != Environment_Mode::NONE)
		bind_environment_map(material, node, *program);
	return program;
}

void Renderer::bind_environment_map(const Material& material, const Node& node, const Shader& shader) const
{
	// the environment maps use a texture unit after the units of the texture slots of the shaders (which are limited), and after
	// the unit of the shadow maps
	static_assert(SHADOW_MAP_UNIT >= Shader_Library::MAX_TEXTURE_SLOTS, "The shadow map unit must follow the texture slots");
	static_assert(ENVIRONMENT_MAP_UNIT > SHADOW_MAP_UNIT, "The environment map unit must follow the shadow map unit");

	// the skybox cubemap (if any), used by the skybox materials, and by the dynamic ones until their cubemap exists
	GLuint      cubemap_id     = 0;
	const auto& skybox_texture = Core::get_instance()->get_scene_manager()->get_skybox();
	if (skybox_texture && skybox_texture->get_texture_type() == Texture_Type::CUBEMAP)
		cubemap_id = skybox_texture->get_texture_id();

	// the dynamic cubemap of the node: while the cubemaps are being captured, the one of the previous frame (complete),
	// and afterwards, the one captured in this frame
	if (material.get_environment_mode() == Environment_Mode::DYNAMIC)
	{
		const auto it = dynamic_env_maps.find(node.get_id());
		if (it != dynamic_env_maps.end() && it->second.initialized)
		{
			const auto& entry = it->second;
			if (!is_capturing_dynamic_env_map)
				cubemap_id = entry.cubemap_tex_id;
			else if (entry.has_prev_cubemap)
				cubemap_id = entry.prev_cubemap_tex_id;
		}
	}

	// bind the cubemap to its texture unit, after the units of the material's texture slots
	glActiveTexture(GL_TEXTURE0 + ENVIRONMENT_MAP_UNIT);
	glBindTexture(GL_TEXTURE_CUBE_MAP, cubemap_id);
	shader.set_int("u_environment_map", ENVIRONMENT_MAP_UNIT);
	glActiveTexture(GL_TEXTURE0);
}

void Renderer::draw_model_meshes(const Node& node, Draw_Stage stage) const
{
	// draw each mesh of the node with its material, binding a material only when it changes between meshes
	const Material* bound_material = nullptr;
	for (const auto& mesh : node.get_meshes())
	{
		if (!mesh)
			continue;

		const auto material = get_mesh_material(node, *mesh);
		if (!material)
		{ // if there is no material (not even the default one), print an error message and skip the mesh
			std::cerr << "[ERROR::RENDERER::draw_model_meshes] No material to render a mesh of " << node.get_name() << std::endl;
			continue;
		}
		if (material.get() != bound_material)
		{
			if (!bind_material(*material, node, stage))
				continue;
			bound_material = material.get();
		}
		mesh->draw();
	}
}

void Renderer::check_isolated_light()
{
	if (isolated_light_id == 0)
		return;
	const auto& light_nodes = Core::get_instance()->get_node_manager()->get_nodes(Node_Type::LIGHT);
	if (std::any_of(light_nodes.begin(), light_nodes.end(), [this](const std::shared_ptr<Node>& node) {
			return node && node->get_id() == isolated_light_id;
		}))
		return;
	isolated_light_id = 0;
	std::cout << "[INFO::RENDERER::check_isolated_light] The isolated light is no longer in the scene, so every light lights the frame"
			  << std::endl;
}

void Renderer::update_shadow_maps()
{
	shadow_maps.clear();
	shadow_caster_count          = 0;
	shadow_instancing_counts     = Instancing_Counts{};
	shadowless_transparent_count = 0;
	switched_off_caster_count    = 0;
	switched_off_light_count     = 0;

	// releases the maps (if any) because of the given reason
	const auto release_maps = [this](const char* reason) {
		if (!shadow_map_pass)
			return;
		shadow_map_pass.reset(); // its destructor releases its OpenGL objects
		std::cout << "[INFO::RENDERER::update_shadow_maps] Shadow maps released (" << reason << ")" << std::endl;
	};

	// nothing reads the maps, so their memory is given back
	if (!is_shadow_mapping_enabled && screen_debug_params.debug_mode != static_cast<GLuint>(Screen_Debug_Mode::SHADOW_MAP))
	{
		shadowless_light_count = 0;
		release_maps("the shadows are off and the Shadow Map view is not shown");
		return;
	}

	// the nodes that cast a shadow, with their bounding boxes; they are not culled with the view of the camera, since the shadow of
	// a node that the camera does not see can still fall on what it sees
	const auto&                        node_manager = Core::get_instance()->get_node_manager();
	std::vector<std::shared_ptr<Node>> casters;
	std::vector<Bounding_Box>          caster_boxes;
	for (const auto& node : collect_drawable_nodes(node_manager->get_nodes(Node_Type::MODEL)))
	{
		if (is_shadow_caster(*node))
		{
			casters.push_back(node);
			caster_boxes.push_back(node->get_world_bounding_box());
		}
		else if (is_transparent(*node))
			++shadowless_transparent_count;
		else if (!node->casts_shadows() && node->get_local_bounding_box().is_valid())
			++switched_off_caster_count; // an opaque object that would cast a shadow
	}

	// a map for each directional light that lights the frame (see upload_lights) and has shadows, up to the limit, fitted to all the
	// casters
	std::size_t excess_light_count{ 0 };
	for (const auto& node : node_manager->get_nodes(Node_Type::LIGHT))
	{
		const auto light = dynamic_cast<const Directional_Light*>(node.get());
		if (!light || (isolated_light_id != 0 && light->get_id() != isolated_light_id))
			continue;
		if (!light->get_has_shadows())
		{ // it takes no map from the lights that need one, and is not reported as left without it
			++switched_off_light_count;
			continue;
		}
		const auto projection = Shadow_Projection::fit(light->get_direction_in_world(), caster_boxes, shadow_map_size);
		if (!projection)
			continue; // nothing casts a shadow, or the direction is not one
		if (shadow_maps.size() < MAX_SHADOW_MAPS)
			shadow_maps.push_back(
				Shadow_Map{ light->get_id(), light->get_name(), *projection, light->get_shadow_bias(), light->get_shadow_filter_radius() });
		else
			++excess_light_count;
	}
	if (excess_light_count != shadowless_light_count)
	{ // reported only when it changes
		shadowless_light_count = excess_light_count;
		if (excess_light_count > 0)
			std::cerr << "[WARNING::RENDERER::update_shadow_maps] Only " << MAX_SHADOW_MAPS
					  << " directional lights can have a shadow map; directional lights without one: " << excess_light_count << std::endl;
	}
	if (shadow_maps.empty())
	{
		release_maps("no directional light with shadows lights the frame, or nothing casts a shadow");
		return;
	}

	// a layer of the texture for each map
	const GLuint layer_count = static_cast<GLuint>(shadow_maps.size());
	if (!shadow_map_pass)
		shadow_map_pass = std::make_unique<Shadow_Map_Pass>();
	if (shadow_map_pass->get_layer_count() != layer_count || shadow_map_pass->get_size() != shadow_map_size)
	{
		if (shadow_map_pass->create(shadow_map_size, layer_count))
			std::cout << "[INFO::RENDERER::update_shadow_maps] Shadow maps created: " << layer_count << " of " << shadow_map_size << " x "
					  << shadow_map_size << ", 24-bit depth, " << std::fixed << std::setprecision(1)
					  << shadow_map_pass->get_memory_size() / (1024.0 * 1024.0) << " MB" << std::defaultfloat << std::setprecision(6)
					  << std::endl;
		else // reported once: the maps are created again only when their number or their size changes
			std::cerr << "[ERROR::RENDERER::update_shadow_maps] The shadow maps cannot be drawn into, so the frame has no shadows"
					  << std::endl;
	}
	if (!shadow_map_pass->get_is_complete())
	{
		shadow_maps.clear();
		return;
	}

	// save the framebuffer, the viewport, and the face culling, so that they can be restored later
	GLint previous_framebuffer{ 0 }, previous_viewport[4]{};
	glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previous_framebuffer);
	glGetIntegerv(GL_VIEWPORT, previous_viewport);
	const GLboolean was_culling = glIsEnabled(GL_CULL_FACE);

	// the maps of the last frame may still be bound for sampling
	glBindTextureUnit(SHADOW_MAP_UNIT, 0);

	// draw the casters into the map of each light, both faces of every triangle: a plane or an open model casts a shadow whichever
	// of its faces looks at the light
	glDisable(GL_CULL_FACE);
	for (GLuint layer = 0; layer < layer_count; ++layer)
	{
		shadow_map_pass->bind_layer(layer);
		for (const auto& shader : { shadow_map_shader, cut_out_shadow_map_shader })
		{
			shader->use();
			shader->set_mat4("u_shadow_matrix", shadow_maps[layer].projection.get_matrix());
		}
		shadow_instancing_counts = render_opaque_nodes(casters, Draw_Stage::SHADOW); // the same ones for every light
	}
	shadow_caster_count = casters.size();

	if (was_culling)
		glEnable(GL_CULL_FACE);
	glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(previous_framebuffer));
	glViewport(previous_viewport[0], previous_viewport[1], previous_viewport[2], previous_viewport[3]);
}

void Renderer::upload_shadow_maps()
{
	// data of a shadow map, laid out as the Shadow_Map_Data struct of the lit shaders (std430)
	struct Shadow_Map_Data
	{
		glm::mat4 matrix;     // from world space to the clip space of the map
		glm::vec4 parameters; // x: side of a texel in world units, y: multiplier of the bias, z: radius of the filter in texels
	};
	static_assert(sizeof(Shadow_Map_Data) == 5 * sizeof(glm::vec4), "Shadow_Map_Data must match the std430 layout of the shaders");

	std::vector<Shadow_Map_Data> data;
	for (const Shadow_Map& map : shadow_maps)
		data.push_back(
			Shadow_Map_Data{ map.projection.get_matrix(),
							 glm::vec4{ map.projection.get_texel_size(), map.bias, static_cast<GLfloat>(map.filter_radius), 0.0f } });
	if (data.empty())
		data.emplace_back(); // the buffer that the shaders declare always exists, although no light refers to a map

	// upload the data and bind the buffer, as upload_lights does, and bind the maps to the unit that the shaders read them from (no
	// texture without maps)
	if (!shadow_map_ssbo)
		glGenBuffers(1, &shadow_map_ssbo);
	glBindBuffer(GL_SHADER_STORAGE_BUFFER, shadow_map_ssbo);
	glBufferData(GL_SHADER_STORAGE_BUFFER, data.size() * sizeof(Shadow_Map_Data), data.data(), GL_STREAM_DRAW);
	glBindBufferBase(GL_SHADER_STORAGE_BUFFER, SHADOW_MAP_BUFFER_BINDING, shadow_map_ssbo);
	glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
	glBindTextureUnit(SHADOW_MAP_UNIT, shadow_maps.empty() ? 0 : shadow_map_pass->get_texture_id());
}

void Renderer::upload_lights()
{
	// with a light isolated, only that light is uploaded (see set_isolated_light_id and check_isolated_light)
	const auto& light_nodes = Core::get_instance()->get_node_manager()->get_nodes(Node_Type::LIGHT);

	// gather the lights sorted by type (directional lights, point lights, and spotlights, in their order within the
	// scene), so that the shaders accumulate their contributions in the same order as before
	std::vector<Light_Data> directional_lights, point_lights, spotlights;
	for (const auto& node : light_nodes)
	{
		auto light = dynamic_cast<Light*>(node.get());
		if (!light || (isolated_light_id != 0 && light->get_id() != isolated_light_id))
			continue;

		switch (light->get_light_type())
		{
			case Light_Type::DIRECTIONAL_LIGHT:
			{
				auto directional_light = dynamic_cast<Directional_Light*>(light);
				// the shadow map of the light, if it has one (the maps are also drawn for the Shadow Map view, which does not change
				// the lighting)
				const auto  shadow_map        = std::find_if(shadow_maps.begin(), shadow_maps.end(), [light](const Shadow_Map& map) {
					return map.light_id == light->get_id();
				});
				const float shadow_map_number = is_shadow_mapping_enabled && shadow_map != shadow_maps.end()
					? static_cast<float>(shadow_map - shadow_maps.begin() + 1)
					: 0.0f;
				directional_lights.push_back(
					Light_Data{ glm::vec4{ 0.0f, 0.0f, 0.0f, Light_Data::DIRECTIONAL_LIGHT },
								glm::vec4{ directional_light->get_direction_in_world(), shadow_map_number },
								glm::vec4{ directional_light->get_ambient(), 0.0f },
								glm::vec4{ directional_light->get_diffuse(), 0.0f },
								glm::vec4{ directional_light->get_specular(), 0.0f },
								glm::vec4{ 0.0f },
								glm::vec4{ 0.0f } });
			}
			break;
			case Light_Type::POINT_LIGHT:
			{
				auto point_light = dynamic_cast<Point_Light*>(light);
				point_lights.push_back(
					Light_Data{ glm::vec4{ point_light->get_position_in_world(), Light_Data::POINT_LIGHT },
								glm::vec4{ 0.0f },
								glm::vec4{ point_light->get_ambient(), 0.0f },
								glm::vec4{ point_light->get_diffuse(), 0.0f },
								glm::vec4{ point_light->get_specular(), 0.0f },
								glm::vec4{ point_light->get_constant(), point_light->get_linear(), point_light->get_quadratic(), 0.0f },
								glm::vec4{ 0.0f } });
			}
			break;
			case Light_Type::SPOTLIGHT:
			{
				auto spotlight = dynamic_cast<Spotlight*>(light);
				spotlights.push_back(
					Light_Data{ glm::vec4{ spotlight->get_position_in_world(), Light_Data::SPOTLIGHT },
								glm::vec4{ spotlight->get_direction_in_world(), 0.0f },
								glm::vec4{ spotlight->get_ambient(), 0.0f },
								glm::vec4{ spotlight->get_diffuse(), 0.0f },
								glm::vec4{ spotlight->get_specular(), 0.0f },
								glm::vec4{ spotlight->get_constant(), spotlight->get_linear(), spotlight->get_quadratic(), 0.0f },
								glm::vec4{ spotlight->get_inner_cutoff(), spotlight->get_outer_cutoff(), 0.0f, 0.0f } });
			}
			break;
			default:
				// lights of an undefined or unknown type are skipped
				std::cerr << "[ERROR::RENDERER::upload_lights] Unknown light type for light: " << light->get_name() << std::endl;
				break;
		}
	}

	// buffer contents: the number of lights, followed by the lights
	std::vector<Light_Data> scene_lights = std::move(directional_lights);
	scene_lights.insert(scene_lights.end(), point_lights.begin(), point_lights.end());
	scene_lights.insert(scene_lights.end(), spotlights.begin(), spotlights.end());
	const std::vector<std::byte> buffer_data = make_light_buffer_data(scene_lights);

	// upload the data (reallocating the storage every frame, so that the driver does not wait for the previous
	// frame's draw calls) and bind the buffer to the binding point read by the shaders
	if (!light_ssbo)
		glGenBuffers(1, &light_ssbo);
	glBindBuffer(GL_SHADER_STORAGE_BUFFER, light_ssbo);
	glBufferData(GL_SHADER_STORAGE_BUFFER, buffer_data.size(), buffer_data.data(), GL_STREAM_DRAW);
	glBindBufferBase(GL_SHADER_STORAGE_BUFFER, LIGHT_BUFFER_BINDING, light_ssbo);
	glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);

	light_count_last_frame = scene_lights.size();
}

GLuint Renderer::get_material_preview(const std::shared_ptr<Material>& material, const Material_Parameters& overrides)
{
	if (has_material_preview_error || !material || !material->get_shader() || material->get_shader()->get_shader_program_id() == 0)
		return 0;

	if (!material_preview_pass)
	{
		// the six images of the studio, in the order of the faces of a cubemap (right, left, top, bottom, front, back)
		std::vector<std::string> studio_faces;
		for (const char* face : { "posx", "negx", "posy", "negy", "posz", "negz" })
			studio_faces.push_back(Core::get_instance()->get_resource_path(std::string{ "studio/" } + face + ".png"));

		material_preview_pass = std::make_unique<Material_Preview_Pass>();
		if (!material_preview_pass->create(studio_faces))
		{
			std::cerr << "[ERROR::RENDERER::get_material_preview] The framebuffer of the material previews is incomplete" << std::endl;
			material_preview_pass.reset();
			has_material_preview_error = true;
			return 0;
		}
		std::cout << "[INFO::RENDERER::get_material_preview] Material previews created: images of " << Material_Preview_Pass::IMAGE_SIZE
				  << " x " << Material_Preview_Pass::IMAGE_SIZE << ", at most " << Material_Preview_Cache::MAX_PREVIEWS << std::endl;
	}

	const auto index = material_preview_cache.request(material, overrides);
	return index ? material_preview_pass->get_or_create_image(*index) : 0;
}

void Renderer::render_material_previews()
{
	const auto previews          = material_preview_cache.finish_frame();
	drawn_material_preview_count = previews.size();
	if (previews.empty() || !material_preview_pass)
		return;

	// what the previews change and is put back at the end: the framebuffer, the viewport, and the cubemaps of the two units that they
	// use (a material whose shader samples an environment map, but that asks for none, is drawn with what is bound there)
	GLint previous_fbo{ 0 }, previous_viewport[4]{};
	GLint previous_first_cubemap{ 0 }, previous_environment_cubemap{ 0 };
	glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previous_fbo);
	glGetIntegerv(GL_VIEWPORT, previous_viewport);
	glActiveTexture(GL_TEXTURE0 + ENVIRONMENT_MAP_UNIT);
	glGetIntegerv(GL_TEXTURE_BINDING_CUBE_MAP, &previous_environment_cubemap);
	glActiveTexture(GL_TEXTURE0);
	glGetIntegerv(GL_TEXTURE_BINDING_CUBE_MAP, &previous_first_cubemap);

	glm::mat4       view         = Material_Preview_Pass::get_view_matrix();
	glm::mat4       projection   = Material_Preview_Pass::get_projection_matrix();
	const glm::mat3 inv_view_rot = glm::transpose(glm::mat3(view));
	const auto&     studio       = material_preview_pass->get_studio();
	const GLuint    studio_id    = studio ? studio->get_texture_id() : 0;

	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glBindBufferBase(GL_SHADER_STORAGE_BUFFER, LIGHT_BUFFER_BINDING, material_preview_pass->get_light_buffer_id());
	if (!skybox_vao)
		init_skybox_cube();

	for (const auto& preview : previews)
	{
		material_preview_pass->start_image();
		if (studio && skybox_shader)
			render_skybox_cube(studio, view, projection);

		// the material, as bind_material sets it for a node, on a sphere at the origin
		const Shader& shader = *preview.material->get_shader();
		shader.use();
		shader.set_mat4("u_view", view);
		shader.set_mat4("u_projection", projection);
		shader.set_mat3("u_inv_view_rot", inv_view_rot);
		shader.set_mat4("u_model", glm::mat4{ 1.0f });
		shader.set_bool("u_instanced", GL_FALSE);
		preview.material->apply();
		preview.material->apply(preview.overrides);

		// the environment map is the studio, also for a material with a dynamic one, so a preview never captures the scene. The unit
		// of the sampler is put back too, for a material of the same shader that asks for no environment map
		if (preview.material->get_environment_mode() == Environment_Mode::NONE)
			material_preview_pass->draw_sphere();
		else
		{
			const GLint sampler_location = glGetUniformLocation(shader.get_shader_program_id(), "u_environment_map");
			GLint       previous_unit{ 0 };
			if (sampler_location >= 0)
				glGetUniformiv(shader.get_shader_program_id(), sampler_location, &previous_unit);
			glActiveTexture(GL_TEXTURE0 + ENVIRONMENT_MAP_UNIT);
			glBindTexture(GL_TEXTURE_CUBE_MAP, studio_id);
			glActiveTexture(GL_TEXTURE0);
			shader.set_int("u_environment_map", ENVIRONMENT_MAP_UNIT);
			material_preview_pass->draw_sphere();
			shader.set_int("u_environment_map", previous_unit);
		}
		material_preview_pass->finish_image(preview.index);
	}

	glActiveTexture(GL_TEXTURE0 + ENVIRONMENT_MAP_UNIT);
	glBindTexture(GL_TEXTURE_CUBE_MAP, static_cast<GLuint>(previous_environment_cubemap));
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_CUBE_MAP, static_cast<GLuint>(previous_first_cubemap));
	glBindBufferBase(GL_SHADER_STORAGE_BUFFER, LIGHT_BUFFER_BINDING, light_ssbo);
	glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
	glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(previous_fbo));
	glViewport(previous_viewport[0], previous_viewport[1], previous_viewport[2], previous_viewport[3]);
}

Renderer::Instancing_Counts Renderer::render_opaque_nodes(const std::vector<std::shared_ptr<Node>>& nodes, Draw_Stage stage)
{
	// the counts of this call (render_scene adds those of the passes that draw the frame, see get_instanced_node_count)
	std::size_t node_count{ 0 }, draw_call_count{ 0 };

	// per-instance data of a node drawn with instancing (read by the material's shader as vertex attributes)
	struct Instance_Data
	{
		glm::mat4 model; // world model matrix (attribute locations 3 to 6)
		glm::vec4 color; // color, and the opacity in the alpha component (attribute location 7)
	};

	// group of nodes sharing a geometry and a material
	struct Instance_Group
	{
		Mesh_Geometry*                     geometry{ nullptr };
		std::shared_ptr<Material>          material;
		std::vector<std::shared_ptr<Node>> nodes;
	};

	// group the nodes that can be drawn with instancing (those whose material supports it, with no overrides other than
	// those that each instance carries, single-sided, and with a single mesh) by geometry and material (in order of first
	// appearance), and render every other node (and every node, if instancing is disabled) one by one
	std::vector<Instance_Group>                                 groups;
	std::map<std::pair<Mesh_Geometry*, Material*>, std::size_t> group_indices; // index of each group
	for (const auto& node : nodes)
	{
		const auto& meshes          = node->get_meshes();
		const bool  has_single_mesh = meshes.size() == 1 && meshes[0] && meshes[0]->get_geometry();
		const auto  material        = has_single_mesh ? get_mesh_material(*node, *meshes[0]) : nullptr;
		const bool  is_instanceable = is_instancing_enabled && material && material->get_supports_instancing() &&
			material->can_instance_overrides(node->get_material_overrides()) && node->get_gizmo_type() == Gizmo_Type::NONE &&
			!node->get_is_two_sided();
		if (!is_instanceable)
		{
			render_node(node, stage);
			continue;
		}

		Mesh_Geometry* geometry = meshes[0]->get_geometry().get();
		auto [it, inserted]     = group_indices.try_emplace({ geometry, material.get() }, groups.size());
		if (inserted)
			groups.push_back(Instance_Group{ geometry, material, {} });
		groups[it->second].nodes.push_back(node);
	}

	for (const auto& group : groups)
	{
		// a geometry used by a single node is rendered as usual (instancing would not save any draw call)
		if (group.nodes.size() < 2)
		{
			render_node(group.nodes.front(), stage);
			continue;
		}

		// gather the per-instance data of the group
		std::vector<Instance_Data> instances;
		instances.reserve(group.nodes.size());
		for (const auto& node : group.nodes)
		{
			const auto& overrides = node->get_material_overrides();
			instances.push_back(
				Instance_Data{ node->get_world_model_matrix(),
							   glm::vec4{ group.material->get_color(overrides), group.material->get_opacity(overrides) } });
		}

		// upload the per-instance data (the buffer is created on first use, and its storage is reallocated every
		// time, so that the driver does not have to wait for the previous draw calls that read it)
		if (!instance_vbo)
			glGenBuffers(1, &instance_vbo);
		glBindBuffer(GL_ARRAY_BUFFER, instance_vbo);
		glBufferData(GL_ARRAY_BUFFER, instances.size() * sizeof(Instance_Data), instances.data(), GL_STREAM_DRAW);

		// bind the shared geometry and add the per-instance attributes to it (advancing once per instance):
		// a mat4 attribute takes four locations, one per column
		glBindVertexArray(group.geometry->get_vao());
		for (GLuint column = 0; column < 4; ++column)
		{
			const GLuint location = 3 + column;
			glEnableVertexAttribArray(location);
			glVertexAttribPointer(
				location,
				4,
				GL_FLOAT,
				GL_FALSE,
				sizeof(Instance_Data),
				(void*)(offsetof(Instance_Data, model) + column * sizeof(glm::vec4)));
			glVertexAttribDivisor(location, 1);
		}
		glEnableVertexAttribArray(7);
		glVertexAttribPointer(7, 4, GL_FLOAT, GL_FALSE, sizeof(Instance_Data), (void*)offsetof(Instance_Data, color));
		glVertexAttribDivisor(7, 1);

		// draw all the instances with a single draw call, with the program of the stage (the G-buffer variant has the same
		// vertex stage, so it reads the same per-instance attributes; the shadow map shaders read their matrices, and
		// only the textures of the material that cut parts out)
		const Shader* shader = stage == Draw_Stage::SHADOW ? &bind_shadow_map_shader(*group.material)
			: stage == Draw_Stage::GBUFFER                 ? group.material->get_shader()->get_gbuffer_variant()
														   : group.material->get_shader().get();
		shader->use();
		if (stage != Draw_Stage::SHADOW)
			group.material->apply_to(*shader);
		shader->set_bool("u_instanced", GL_TRUE);
		glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
		glDrawElementsInstanced(
			GL_TRIANGLES,
			group.geometry->get_index_count(),
			GL_UNSIGNED_INT,
			0,
			static_cast<GLsizei>(instances.size()));
		shader->set_bool("u_instanced", GL_FALSE);

		// remove the per-instance attributes from the geometry, which is also drawn without instancing
		for (GLuint location = 3; location <= 7; ++location) glDisableVertexAttribArray(location);
		glBindVertexArray(0);
		glBindBuffer(GL_ARRAY_BUFFER, 0);

		node_count += group.nodes.size();
		++draw_call_count;
	}

	return Instancing_Counts{ node_count, draw_call_count };
}

Render_Pass_Specification Renderer::get_scene_pass_specification(GLuint width, GLuint height)
{
	Render_Pass_Specification spec{};
	spec.width                  = width;
	spec.height                 = height;
	spec.color_attachment_count = 1;
	spec.has_depth_attachment   = true;
	spec.has_stencil_attachment = true;
	// enable depth texture as it is needed later for depth-aware outline composite
	// (to sample the selected object's depth in the main scene)
	spec.depth_as_texture = true;
	return spec;
}

Render_Pass_Specification Renderer::get_coverage_pass_specification(GLuint width, GLuint height)
{
	Render_Pass_Specification spec{};
	spec.width                  = width;
	spec.height                 = height;
	spec.color_attachment_count = 1;
	spec.color_formats          = { GL_R8 };
	spec.has_depth_attachment   = true;
	spec.has_stencil_attachment = false;
	spec.depth_as_texture       = true; // the format of the depth of the main pass, as the copy of it requires
	return spec;
}

void Renderer::ensure_offscren_render_pass()
{
	// get the core instance and the size of the scene viewport, which the offscreen target has
	auto                 core           = Core::get_instance();
	const Scene_Viewport scene_viewport = core->get_scene_viewport();
	const int            width          = static_cast<int>(scene_viewport.width);
	const int            height         = static_cast<int>(scene_viewport.height);

	if (width <= 0 || height <= 0)
		return; // ensure valid dimensions

	// the picking and outline passes have the same size, so that a pixel of the view is the same pixel in each of them (the
	// selection manager recreates them only when the size changes)
	core->get_selection_manager()->resize(scene_viewport.width, scene_viewport.height);

	// if the dimensions have changed or the FBO is not created yet,
	// recreate the offscreen render pass with the new dimensions
	if (width != offscreen_width || height != offscreen_height || main_render_pass->get_fbo_id() == 0)
	{
		// create the main render pass with the new dimensions, the comparison pass of the Forward and Deferred Difference view (if
		// it exists) with the same specification, and the coverage pass of the Render Path view (if it exists) with the same size
		const Render_Pass_Specification spec = get_scene_pass_specification(static_cast<GLuint>(width), static_cast<GLuint>(height));
		main_render_pass->create(spec);
		if (comparison_render_pass)
			is_comparison_complete = comparison_render_pass->create(spec);
		if (coverage_render_pass)
			is_coverage_complete = coverage_render_pass->create(get_coverage_pass_specification(spec.width, spec.height));
		offscreen_width  = width;
		offscreen_height = height;

		// print a message indicating the offscreen render pass has been recreated
		std::cout << "[INFO::RENDERER::ensure_offscren_render_pass] "
					 "\nOffscreen render pass recreated with updated dimensions:\n"
				  << main_render_pass->get_specification_str() << std::endl;
	}

	init_screen_quad(); // initialize the screen quad if it hasn't been initialized yet
}

void Renderer::ensure_gbuffer_render_pass()
{
	// report a change of the screen debug mode once (a GUI changes it between two frames)
	const GLuint mode = screen_debug_params.debug_mode;
	if (mode != last_debug_mode)
	{
		const bool is_difference = mode == static_cast<GLuint>(Screen_Debug_Mode::PATH_DIFFERENCE);
		std::cout << "[INFO::RENDERER::ensure_gbuffer_render_pass] Screen debug mode: " << get_screen_debug_mode_name(mode)
				  << (is_difference                     ? " (the frame is drawn forward and with deferred shading while it is shown)"
						  : is_gbuffer_debug_mode(mode) ? " (the G-buffer pass runs while it is shown)"
														: "")
				  << std::endl;
		last_debug_mode                   = mode;
		is_path_difference_report_pending = is_difference; // the difference is printed once it is measured
	}

	// without deferred shading or a G-buffer view, the G-buffer is not drawn, so its memory is given back
	if (!is_deferred_shading_enabled && !is_gbuffer_debug_mode(mode))
	{
		if (gbuffer_render_pass)
		{
			release_gbuffer_render_pass();
			std::cout << "[INFO::RENDERER::ensure_gbuffer_render_pass] G-buffer released (neither deferred shading nor a G-buffer view "
						 "uses it)"
					  << std::endl;
		}
		return;
	}

	// the G-buffer has the size of the offscreen pass (the scene viewport), so that a pixel is the same pixel in both
	if (offscreen_width == 0 || offscreen_height == 0)
		return;
	if (gbuffer_render_pass && gbuffer_width == offscreen_width && gbuffer_height == offscreen_height)
		return;

	// the attachments that resources/shaders/include/gbuffer.glsl writes: the position needs full floats (half floats store
	// it in steps of centimetres a few metres away), the normal and the specular color with the shininess half floats, and
	// the albedo 8 bits per channel, as the final image has; the depth is a texture of the format of the main pass, so that
	// it can be copied into it
	Render_Pass_Specification spec{};
	spec.width                  = offscreen_width;
	spec.height                 = offscreen_height;
	spec.color_attachment_count = GBUFFER_ATTACHMENT_COUNT;
	spec.color_formats          = { GL_RGBA32F, GL_RGBA16F, GL_RGBA8, GL_RGBA16F };
	spec.has_depth_attachment   = true;
	spec.has_stencil_attachment = false;
	spec.depth_as_texture       = true;

	if (!gbuffer_render_pass)
		gbuffer_render_pass = std::make_unique<Render_Pass>();
	is_gbuffer_complete = gbuffer_render_pass->create(spec);
	gbuffer_width       = offscreen_width;
	gbuffer_height      = offscreen_height;
	gbuffer_memory_size = gbuffer_render_pass->get_memory_size();

	if (!is_gbuffer_complete)
	{ // the pass reported the incomplete framebuffer; until the size changes, the frame is drawn forward and the views show nothing
		std::cerr << "[ERROR::RENDERER::ensure_gbuffer_render_pass] The G-buffer of " << gbuffer_width << " x " << gbuffer_height
				  << " cannot be drawn into, so every object is drawn forward and the G-buffer views show nothing" << std::endl;
		return;
	}
	// the memory as OpenGL reports the sizes of the components (a stream of its own, so that the format of std::cout is kept)
	std::ostringstream memory;
	memory << std::fixed << std::setprecision(1) << gbuffer_memory_size / (1024.0 * 1024.0) << " MB (" << std::setprecision(0)
		   << gbuffer_memory_size / (static_cast<double>(gbuffer_width) * gbuffer_height) << " bytes per pixel)";
	std::cout << "[INFO::RENDERER::ensure_gbuffer_render_pass] G-buffer created: " << gbuffer_width << " x " << gbuffer_height << ", "
			  << get_gbuffer_formats() << "; " << memory.str() << std::endl;
}

void Renderer::release_gbuffer_render_pass()
{
	if (gbuffer_render_pass)
	{
		gbuffer_render_pass->deallocate_resources();
		gbuffer_render_pass.reset();
	}
	gbuffer_width = gbuffer_height = 0;
	gbuffer_memory_size            = 0;
	is_gbuffer_complete            = false;
	gbuffer_node_count             = 0;
}

void Renderer::ensure_comparison_render_pass()
{
	// without the Forward and Deferred Difference view, the frame is not drawn forward a second time, so the memory is given back
	if (screen_debug_params.debug_mode != static_cast<GLuint>(Screen_Debug_Mode::PATH_DIFFERENCE))
	{
		if (comparison_render_pass)
		{
			comparison_render_pass.reset(); // its destructor releases its OpenGL objects
			is_comparison_complete = false;
			std::cout << "[INFO::RENDERER::ensure_comparison_render_pass] Comparison pass released (the Forward and Deferred Difference "
						 "view is no longer shown)"
					  << std::endl;
		}
		return;
	}

	// the comparison pass is created with the main pass, which recreates it when the scene viewport changes size (see
	// ensure_offscren_render_pass), so that a pixel is the same pixel in both
	if (comparison_render_pass || offscreen_width == 0 || offscreen_height == 0)
		return;
	comparison_render_pass = std::make_unique<Render_Pass>();
	is_comparison_complete = comparison_render_pass->create(get_scene_pass_specification(offscreen_width, offscreen_height));
	if (is_comparison_complete)
		std::cout << "[INFO::RENDERER::ensure_comparison_render_pass] Comparison pass created: " << offscreen_width << " x "
				  << offscreen_height << ", the frame is drawn forward into it and with deferred shading into the main pass" << std::endl;
}

void Renderer::measure_path_difference()
{
	// the two images, read from the color attachments of the two passes, which have the same size and the 8-bit RGBA format
	const std::size_t         size = static_cast<std::size_t>(offscreen_width) * offscreen_height * 4;
	std::vector<std::uint8_t> forward_image(size), deferred_image(size);
	glGetTextureImage(
		comparison_render_pass->get_texture_id(0),
		0,
		GL_RGBA,
		GL_UNSIGNED_BYTE,
		static_cast<GLsizei>(size),
		forward_image.data());
	glGetTextureImage(main_render_pass->get_texture_id(0), 0, GL_RGBA, GL_UNSIGNED_BYTE, static_cast<GLsizei>(size), deferred_image.data());
	path_difference = get_image_difference(forward_image, deferred_image);

	// printed once, when the view has just been chosen (a GUI shows the difference of every frame)
	if (!is_path_difference_report_pending)
		return;
	is_path_difference_report_pending = false;
	std::cout << "[INFO::RENDERER::measure_path_difference] Forward and deferred difference of " << offscreen_width << " x "
			  << offscreen_height << " pixels: the largest difference of red, green, and blue is " << path_difference.largest.r << ", "
			  << path_difference.largest.g << ", " << path_difference.largest.b << " of 255; " << path_difference.different_pixel_count
			  << " pixels differ, " << path_difference.large_difference_pixel_count << " by more than " << LARGE_IMAGE_DIFFERENCE
			  << " of 255" << std::endl;
}

void Renderer::ensure_coverage_render_pass()
{
	// without the Render Path view, nothing reads the coverage of the transparent nodes, so the memory is given back
	if (screen_debug_params.debug_mode != static_cast<GLuint>(Screen_Debug_Mode::RENDER_PATH))
	{
		if (coverage_render_pass)
		{
			coverage_render_pass.reset(); // its destructor releases its OpenGL objects
			is_coverage_complete = false;
			std::cout << "[INFO::RENDERER::ensure_coverage_render_pass] Coverage pass released (the Render Path view is no longer shown)"
					  << std::endl;
		}
		return;
	}

	// the main pass recreates the coverage pass when the scene viewport changes size (see ensure_offscren_render_pass)
	if (coverage_render_pass || offscreen_width == 0 || offscreen_height == 0)
		return;
	coverage_render_pass = std::make_unique<Render_Pass>();
	is_coverage_complete = coverage_render_pass->create(get_coverage_pass_specification(offscreen_width, offscreen_height));
	if (is_coverage_complete)
		std::cout << "[INFO::RENDERER::ensure_coverage_render_pass] Coverage pass created: " << offscreen_width << " x " << offscreen_height
				  << ", the pixels of the transparent objects are marked in it for the Render Path view" << std::endl;
}

void Renderer::render_coverage_pass(const std::vector<std::shared_ptr<Node>>& nodes)
{
	// the depth of the frame (both passes have the size of the scene viewport and the same depth format, as a copy requires), so
	// that only what is not hidden by an opaque object is marked
	glBindFramebuffer(GL_READ_FRAMEBUFFER, main_render_pass->get_fbo_id());
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, coverage_render_pass->get_fbo_id());
	const GLint width{ static_cast<GLint>(offscreen_width) }, height{ static_cast<GLint>(offscreen_height) };
	glBlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_DEPTH_BUFFER_BIT, GL_NEAREST);

	// 1 everywhere (without changing the clear color of the frame), and 0 where a fragment is drawn: the blending multiplies both
	// the color of the fragment and the value that was there by zero, so whatever the shader of the node writes marks the pixel
	coverage_render_pass->bind();
	const GLfloat not_covered[4]{ 1.0f, 1.0f, 1.0f, 1.0f };
	glClearBufferfv(GL_COLOR, 0, not_covered);
	glBlendFunc(GL_ZERO, GL_ZERO);
	glDepthMask(GL_FALSE); // a transparent node does not hide another one, as in the frame
	for (const auto& node : nodes) render_node(node);
	glDepthMask(GL_TRUE);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); // the blending of the frame (see config_opengl)

	// the frame goes on in the main pass
	main_render_pass->bind();
}

Renderer::Instancing_Counts Renderer::render_gbuffer_pass(const std::vector<std::shared_ptr<Node>>& nodes, const glm::mat4& view)
{
	// clear every attachment to zero (a position with a w of 0 tells that no surface was written there) and the depth to the far
	// plane, without changing the clear color of the frame
	gbuffer_render_pass->bind();
	const GLfloat zero[4]{ 0.0f, 0.0f, 0.0f, 0.0f };
	const GLfloat far_depth{ 1.0f };
	for (GLint attachment = 0; attachment < static_cast<GLint>(GBUFFER_ATTACHMENT_COUNT); ++attachment)
		glClearBufferfv(GL_COLOR, attachment, zero);
	glClearBufferfv(GL_DEPTH, 0, &far_depth);

	// the G-buffer holds the surfaces as they are: blending would mix its values with the cleared ones (the w of the normal,
	// e.g., is 0)
	const GLboolean was_blending = glIsEnabled(GL_BLEND);
	glDisable(GL_BLEND);
	const Instancing_Counts counts = render_opaque_nodes(nodes, Draw_Stage::GBUFFER);
	if (was_blending)
		glEnable(GL_BLEND);
	gbuffer_node_count = nodes.size();

	// the depths that the position and depth views are scaled to: the nearest and the farthest point of the bounding boxes of the
	// nodes from the camera, along its direction, within its clip planes (the clip planes when no node has a bounding box), so
	// that the views use their whole scale for what was drawn
	const auto&   camera     = Core::get_instance()->get_scene_manager()->get_camera();
	const GLfloat near_plane = camera ? camera->get_near_plane() : Camera::NEAR_PLANE;
	const GLfloat far_plane  = camera ? camera->get_far_plane() : Camera::FAR_PLANE;
	GLfloat       nearest{ far_plane }, farthest{ 0.0f };
	for (const auto& node : nodes)
	{
		const Bounding_Box box = node->get_world_bounding_box();
		if (!box.is_valid())
			continue;
		for (int corner = 0; corner < 8; ++corner)
		{
			const glm::vec3 point{ corner & 1 ? box.get_max().x : box.get_min().x,
								   corner & 2 ? box.get_max().y : box.get_min().y,
								   corner & 4 ? box.get_max().z : box.get_min().z };
			const GLfloat   depth = -(view * glm::vec4{ point, 1.0f }).z; // the camera looks down its -z axis
			nearest               = std::min(nearest, depth);
			farthest              = std::max(farthest, depth);
		}
	}
	if (farthest <= near_plane)
		gbuffer_visible_depths = glm::vec2{ near_plane, far_plane };
	else
	{ // within the clip planes, and apart (a flat object facing the camera has a single depth)
		const GLfloat far_depth  = std::min(farthest, far_plane);
		const GLfloat near_depth = std::clamp(nearest, near_plane, far_depth);
		gbuffer_visible_depths   = glm::vec2{ std::min(near_depth, far_depth - near_plane), far_depth };
	}

	// the frame goes on in the main pass
	main_render_pass->bind();
	return counts;
}

void Renderer::render_deferred_lighting_pass(const glm::mat4& view)
{
	// the screen quad covers the main pass (bound again by render_gbuffer_pass), without the depth test (the quad would write its
	// own depth, and the depth of the G-buffer is copied below) and without blending (the surfaces of the G-buffer are opaque); the
	// shader discards the pixels without a surface, which keep the clear color for the passes that follow
	const GLboolean was_blending = glIsEnabled(GL_BLEND);
	glDisable(GL_BLEND);
	glDisable(GL_DEPTH_TEST);
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

	// the attachments of the G-buffer on the first texture units, as include/gbuffer.glsl writes them, and the view matrix, which
	// takes the lights to view space
	const char* const samplers[GBUFFER_ATTACHMENT_COUNT]{ "u_gbuffer_position",
														  "u_gbuffer_normal",
														  "u_gbuffer_albedo",
														  "u_gbuffer_specular" };
	deferred_lighting_shader->use();
	deferred_lighting_shader->set_mat4("u_view", view);
	for (GLuint index = 0; index < GBUFFER_ATTACHMENT_COUNT; ++index)
	{
		glActiveTexture(GL_TEXTURE0 + index);
		glBindTexture(GL_TEXTURE_2D, gbuffer_render_pass->get_texture_id(index));
		deferred_lighting_shader->set_int(samplers[index], static_cast<GLint>(index));
	}
	glBindVertexArray(screen_quad_vao);
	glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, nullptr);
	glBindVertexArray(0);

	// unbind the attachments, so that the next G-buffer pass does not draw into textures that are still bound for sampling (the
	// last one unbound is unit 0, which stays active)
	for (GLuint index = GBUFFER_ATTACHMENT_COUNT; index-- > 0;)
	{
		glActiveTexture(GL_TEXTURE0 + index);
		glBindTexture(GL_TEXTURE_2D, 0);
	}
	glEnable(GL_DEPTH_TEST);
	if (was_blending)
		glEnable(GL_BLEND);

	// copy the depth of the G-buffer into the main pass (both have the size of the scene viewport and the same depth format, as
	// a copy requires), so that the forward nodes, the skybox, the transparent nodes, and the gizmos are hidden by the surfaces
	// of the G-buffer, and the outline and the picking of a GUI read the depth of the whole frame
	glBindFramebuffer(GL_READ_FRAMEBUFFER, gbuffer_render_pass->get_fbo_id());
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, main_render_pass->get_fbo_id());
	const GLint width{ static_cast<GLint>(gbuffer_width) }, height{ static_cast<GLint>(gbuffer_height) };
	glBlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_DEPTH_BUFFER_BIT, GL_NEAREST);

	// the frame goes on in the main pass
	main_render_pass->bind();
}

void Renderer::print_frame_breakdown(
	const std::vector<std::shared_ptr<Node>>& nodes,
	const std::vector<Render_Path>&           paths,
	bool                                      is_deferred,
	bool                                      has_comparison,
	const Scene_Pass_Counts&                  counts) const
{
	// a count followed by its noun, in the singular or the plural (e.g., "1 object", "3 objects")
	const auto count = [](std::size_t number, const char* noun) {
		return std::to_string(number) + " " + noun + (number == 1 ? "" : "s");
	};
	// the instancing counts of an opaque pass
	const auto instancing = [&count](const Instancing_Counts& counts) {
		return counts.node_count == 0
			? std::string{ "none with instancing" }
			: std::to_string(counts.node_count) + " with instancing, in " + count(counts.draw_call_count, "draw call");
	};
	const auto path_count = [this](Render_Path path) {
		return render_path_node_counts[static_cast<std::size_t>(path)];
	};
	const std::size_t deferred_count    = path_count(Render_Path::DEFERRED);
	const std::size_t transparent_count = path_count(Render_Path::FORWARD_TRANSPARENT);
	const std::size_t opaque_count      = nodes.size() - transparent_count;
	// the drawn nodes that cast shadows (the other casters are outside the view)
	const std::size_t drawn_caster_count = static_cast<std::size_t>(
		std::count_if(nodes.begin(), nodes.end(), [this](const std::shared_ptr<Node>& node) { return is_shadow_caster(*node); }));

	// the passes, in the order of the frame (the picking pass of a click and the outline mask of the selection, drawn by the
	// selection manager, are left out)
	std::ostringstream out;
	out << "[INFO::RENDERER::print_frame_breakdown] Frame breakdown: deferred shading "
		<< (is_deferred                       ? "on"
				: is_deferred_shading_enabled ? "on, but without a G-buffer that can be drawn into, so drawn forward"
											  : "off")
		<< ", scene viewport " << offscreen_width << " x " << offscreen_height << "\n";
	int pass{ 0 };
	if (!shadow_maps.empty())
	{
		out << "  " << ++pass << ". Shadow maps: " << shadow_maps.size() << " of " << shadow_map_size << " x " << shadow_map_size
			<< ", each with " << count(shadow_caster_count, "object") << " (" << instancing(shadow_instancing_counts) << "; "
			<< shadow_caster_count - drawn_caster_count << " outside the view); "
			<< count(shadowless_transparent_count, "transparent object") << " left out\n";
		for (const Shadow_Map& map : shadow_maps)
			out << "     " << map.light_name << ": a box of " << map.projection.get_side() << " x " << map.projection.get_side() << " x "
				<< map.projection.get_depth() << " units, texels of " << map.projection.get_texel_size() << " units, bias x " << map.bias
				<< ", filter radius " << map.filter_radius << "\n";
		if (shadowless_light_count > 0)
			out << "     " << count(shadowless_light_count, "more directional light") << " without a map\n";
	}
	else if (is_shadow_mapping_enabled)
		out << "  " << ++pass << ". Shadow maps: none (no directional light with shadows lights the frame, or nothing casts a shadow)\n";
	if (is_shadow_mapping_enabled || !shadow_maps.empty())
	{
		if (switched_off_light_count > 0)
			out << "     " << count(switched_off_light_count, "directional light") << " set to cast no shadows\n";
		if (switched_off_caster_count > 0)
			out << "     " << count(switched_off_caster_count, "opaque object") << " set to cast no shadows\n";
	}
	out << "  " << ++pass << ". Light buffer: " << count(light_count_last_frame, "light")
		<< (isolated_light_id != 0 ? " (an isolated light)" : "") << ", "
		<< (is_shadow_mapping_enabled ? shadow_maps.size() : std::size_t{ 0 }) << " with shadows\n";
	if (!dynamic_env_maps.empty())
		out << "  " << ++pass << ". Dynamic environment maps: " << dynamic_env_maps.size() << ", captured forward\n";
	if (drawn_material_preview_count > 0)
		out << "  " << ++pass << ". Material previews: " << drawn_material_preview_count << ", drawn forward, for the GUI\n";
	if (has_comparison)
		out << "  " << ++pass << ". Forward comparison: the passes below drawn forward into the comparison pass, for the "
			<< get_screen_debug_mode_name(static_cast<GLuint>(Screen_Debug_Mode::PATH_DIFFERENCE)) << " view\n";
	if (is_deferred)
	{
		out << "  " << ++pass << ". G-buffer pass: " << gbuffer_width << " x " << gbuffer_height << ", " << count(deferred_count, "object")
			<< " (" << instancing(counts.gbuffer_counts) << ")\n";
		out << "  " << ++pass << ". Lighting pass: each pixel of the G-buffer lit once by the Deferred Lighting Shader\n";
		out << "  " << ++pass << ". Depth copy: the depth of the G-buffer copied into the main pass\n";
	}
	out << "  " << ++pass << ". Forward opaque pass: " << count(is_deferred ? opaque_count - deferred_count : opaque_count, "object")
		<< " (" << instancing(counts.forward_counts) << ")\n";
	if (counts.has_skybox)
		out << "  " << ++pass << ". Skybox\n";
	out << "  " << ++pass << ". Transparent pass: " << count(transparent_count, "object") << ", from back to front\n";
	out << "  " << ++pass << ". Light gizmos: " << counts.gizmo_count << ", in wireframe\n";
	if (!is_deferred && gbuffer_node_count > 0)
		out << "  " << ++pass << ". G-buffer pass of the G-buffer views: " << count(gbuffer_node_count, "object")
			<< ", after the frame, which it does not change\n";
	if (coverage_render_pass && is_coverage_complete)
		out << "  " << ++pass << ". Coverage pass of the Render Path view: " << count(transparent_count, "transparent object")
			<< ", after the frame, which it does not change\n";
	out << "  " << ++pass << ". Composite into the scene viewport: " << get_screen_debug_mode_name(screen_debug_params.debug_mode) << "\n";

	// each drawn node with its path (a node that the G-buffer can draw is drawn forward while deferred shading is off)
	out << "  Objects drawn (after frustum culling):\n";
	for (std::size_t index = 0; index < nodes.size() && index < paths.size(); ++index)
	{
		out << "    " << nodes[index]->get_name() << ": " << get_render_path_name(paths[index]);
		if (paths[index] == Render_Path::DEFERRED && !is_deferred)
			out << " with deferred shading, forward now";
		out << "\n";
	}

	// the totals, by path
	out << "  Totals: " << count(drawable_node_count, "drawable object") << ", " << culled_node_count << " culled, " << nodes.size()
		<< " drawn (" << deferred_count << " " << get_render_path_name(Render_Path::DEFERRED);
	for (const Render_Path path :
		 { Render_Path::FORWARD_TRANSPARENT, Render_Path::FORWARD_WITHOUT_GBUFFER_STAGE, Render_Path::FORWARD_TRANSLUCENT_TEXTURE })
		out << "; " << path_count(path) << " " << get_render_path_name(path);
	out << "), and " << count(counts.gizmo_count, "light gizmo");
	std::cout << out.str() << std::endl;
}

void Renderer::init_screen_quad()
{
	if (screen_quad_vao)
		return; // if the screen quad VAO is already initialized, return

	// create the screen quad VAO, VBO, and EBO
	glGenVertexArrays(1, &screen_quad_vao);
	glGenBuffers(1, &screen_quad_vbo);
	glGenBuffers(1, &screen_quad_ebo);

	glBindVertexArray(screen_quad_vao); // bind the VAO to set up the vertex attributes

	// bind the VBO and EBO, and send the screen quad vertex and index data to the GPU
	glBindBuffer(GL_ARRAY_BUFFER, screen_quad_vbo);
	glBufferData(
		GL_ARRAY_BUFFER,
		static_cast<GLsizeiptr>(screen_quad_vertices_vector.size() * sizeof(GLfloat)),
		screen_quad_vertices_vector.data(),
		GL_STATIC_DRAW);
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, screen_quad_ebo);
	glBufferData(
		GL_ELEMENT_ARRAY_BUFFER,
		static_cast<GLsizeiptr>(screen_quad_indices_vector.size() * sizeof(GLuint)),
		screen_quad_indices_vector.data(),
		GL_STATIC_DRAW);

	// set the vertex attribute pointers for the screen quad
	// compute a local stride for the vertex attributes (5 floats per vertex: 3 pos, 2 tex coords)
	const GLsizei stride = static_cast<GLsizei>(5 * sizeof(GLfloat));
	// position attribute at index 0 (3 floats)
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(0));
	// texture coordinate attribute at index 1 (2 floats)
	glEnableVertexAttribArray(1);
	glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(3 * sizeof(GLfloat)));

	glBindVertexArray(0); // unbind the VAO to avoid accidental modifications
}

void Renderer::composite_to_screen()
{
	// get the core instance, the screen dimensions, and the scene viewport (the part of the screen where the scene is shown)
	auto                 core           = Core::get_instance();
	const Scene_Viewport scene_viewport = core->get_scene_viewport();
	const GLuint         width          = scene_viewport.width;
	const GLuint         height         = scene_viewport.height;

	// get the selection manager from the core instance
	auto selection_manager = core->get_selection_manager();

	// depending on the debug mode and whether there is a selection,
	// render the outline mask or the picking visualization
	if (screen_debug_params.debug_mode <= 1 && selection_manager->get_selected_node_id() != 0 &&
		selection_manager->get_outline_params().enabled)
	{
		// if debug mode is either normal mode (1) or Inverted Colors mode (3), there is a selection, and the outline is enabled,
		// render the outline mask
		auto camera = core->get_scene_manager()->get_camera();
		selection_manager->render_outline_mask(camera.get(), core->get_node_manager().get());
	}
	else if (screen_debug_params.debug_mode == 2)
	{
		// if debug mode is the Picking Colors mode (2), render picking visualization
		auto camera = core->get_scene_manager()->get_camera();
		selection_manager->render_picking_visualization(camera.get(), core->get_node_manager().get());
	}

	// unbind offscreen target, effectively switching back to the default framebuffer
	main_render_pass->unbind();

	// clear the color of the whole default framebuffer (a clear ignores the viewport), so that the parts of the screen outside the
	// scene viewport have the clear color, and keep the depth and stencil buffers intact
	clear_buffers(Buffer_Type::COLOR);

	// draw the offscreen color texture to the back buffer via a screen quad that fills the scene viewport (OpenGL counts the rows of
	// the framebuffer from the bottom)
	glViewport(scene_viewport.x, scene_viewport.get_opengl_y(core->get_screen_height()), width, height);
	glDisable(GL_DEPTH_TEST);                  // depth test is not needed for screen quad rendering
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL); // ensure we are in fill mode for the screen quad

	if (!screen_quad_shader)
	{ // if the screen shader is not set, print an error message and return
		std::cerr << "[ERROR::RENDERER::composite_to_screen] Screen Quad Shader not set" << std::endl;
		return;
	}

	// use the screen shader and set the texture to be rendered
	screen_quad_shader->use();
	// set the screen texture uniform to texture unit 0
	screen_quad_shader->set_int("u_screen_texture", 0);
	// set screen debug parameters as uniforms in the screen fragment shader
	std::string prefix = "u_screen_debug_params."; // prefix for the screen debug parameters
	screen_quad_shader->set_int(prefix + "debug_mode", screen_debug_params.debug_mode);
	screen_quad_shader->set_vec3(prefix + "solid_color", screen_debug_params.solid_color);
	screen_quad_shader->set_int(prefix + "grid_line_count", screen_debug_params.grid_line_count);
	screen_quad_shader->set_float(prefix + "grid_line_thickness", screen_debug_params.grid_line_thickness);
	screen_quad_shader->set_vec3(prefix + "grid_bg_color", screen_debug_params.grid_bg_color);
	screen_quad_shader->set_vec3(prefix + "grid_line_color", screen_debug_params.grid_line_color);
	// set the size of the scene viewport (the size of the offscreen texture) as a uniform in the screen fragment shader
	screen_quad_shader->set_vec2("u_screen_size", glm::vec2(width, height));

	// bind the offscreen render pass texture to texture unit 0 and set it as the active texture
	glActiveTexture(GL_TEXTURE0);

	// if debug mode is Picking Colors mode (2), depending on whether the picking texture is available,
	// bind the picking texture or the main color texture; otherwise, bind the main color texture
	if (screen_debug_params.debug_mode == 2)
	{
		if (selection_manager->get_picking_texture_id() != 0)
		{ // if the picking texture is available, bind it and set nearest filtering
			glBindTexture(GL_TEXTURE_2D, selection_manager->get_picking_texture_id());
			// use nearest filtering to avoid interpolating encoded ids
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		}
		else
		{ // if the picking texture is not available, print a warning and bind the main color texture instead
			std::cerr << "[WARNING::RENDERER::composite_to_screen] Picking texture not available, "
						 "binding main render pass color texture instead"
					  << std::endl;
			glBindTexture(GL_TEXTURE_2D, main_render_pass->get_texture_id(0));
		}
	}
	else
	{ // otherwise, bind the main render pass color texture
		glBindTexture(GL_TEXTURE_2D, main_render_pass->get_texture_id(0));
	}

	// local variables for outline parameters
	// there is only an outline if it is enabled, there is a selected node, and the outline mask texture is available
	const bool has_outline = selection_manager->get_outline_params().enabled && selection_manager->get_selected_node_id() != 0 &&
		selection_manager->get_outline_mask_texture_id() != 0;
	glm::vec3 outline_color{ 0.0f };
	GLuint    outline_thickness = 0;

	auto& params = selection_manager->get_outline_params(); // get the outline parameters
	if (screen_debug_params.debug_mode <= 1 && has_outline)
	{
		// if debug mode is either v_normal mode (1) or Inverted Colors mode (2)
		// and there is a selection, use the outline parameters from the selection manager
		outline_color     = params.color;
		outline_thickness = params.thickness;
	}

	// set outline parameters as uniforms in the screen fragment shader
	screen_quad_shader->set_int("u_has_outline", has_outline);
	screen_quad_shader->set_vec3("u_outline_color", outline_color);
	screen_quad_shader->set_int("u_outline_thickness", outline_thickness);

	// bind depth textures if available for depth-aware outline rendering and set related uniforms
	GLuint scene_depth_tex = main_render_pass->get_depth_texture_id(); // retrieve the scene depth texture
	// for the outline depth texture, reuse selection manager's outline pass depth (valid if mask rendered)
	GLuint outline_depth_tex = 0;
	if (has_outline)
	{ // if there is an outline to render, get the outline depth texture
		outline_depth_tex = selection_manager->get_outline_depth_texture_id();
	}

	// inform the shader if depth textures are available (need at least the scene depth texture for depth-aware outline rendering,
	// outline depth is tested within the shader if available), give it the clip planes of the camera, which turn the depths into
	// distances, and the fraction of the distance by which the selected object must be in front of the scene to be outlined
	// (a small bias, so that the outline does not flicker where the object touches another surface)
	const bool depth = scene_depth_tex != 0;
	screen_quad_shader->set_int("u_has_depth_textures", depth ? 1 : 0);
	const auto& camera = core->get_scene_manager()->get_camera();
	screen_quad_shader->set_float("u_near_plane", camera ? camera->get_near_plane() : Camera::NEAR_PLANE);
	screen_quad_shader->set_float("u_far_plane", camera ? camera->get_far_plane() : Camera::FAR_PLANE);
	screen_quad_shader->set_float("u_outline_relative_bias", OUTLINE_RELATIVE_DEPTH_BIAS);

	// bind depth textures to texture units 2 and 3 (only if available)
	glActiveTexture(GL_TEXTURE2);
	screen_quad_shader->set_int("u_scene_depth_texture", 2);
	glBindTexture(GL_TEXTURE_2D, scene_depth_tex);
	glActiveTexture(GL_TEXTURE3);
	screen_quad_shader->set_int("u_outline_depth_texture", 3);
	glBindTexture(GL_TEXTURE_2D, outline_depth_tex);

	// bind the attachments of the G-buffer and its depth to the units that follow (only in a G-buffer view, whose G-buffer was
	// drawn in this frame; no texture otherwise), and give the range that the position and depth views are scaled to
	const char* const gbuffer_samplers[]{ "u_gbuffer_position",
										  "u_gbuffer_normal",
										  "u_gbuffer_albedo",
										  "u_gbuffer_specular",
										  "u_gbuffer_depth" };
	const bool        shows_gbuffer = is_gbuffer_debug_mode(screen_debug_params.debug_mode) && gbuffer_render_pass && is_gbuffer_complete;
	for (GLuint index = 0; index < std::size(gbuffer_samplers); ++index)
	{
		const GLuint texture_id = !shows_gbuffer ? 0
			: index < GBUFFER_ATTACHMENT_COUNT   ? gbuffer_render_pass->get_texture_id(index)
												 : gbuffer_render_pass->get_depth_texture_id();
		glActiveTexture(GL_TEXTURE0 + GBUFFER_FIRST_COMPOSITE_UNIT + index);
		glBindTexture(GL_TEXTURE_2D, texture_id);
		screen_quad_shader->set_int(gbuffer_samplers[index], static_cast<GLint>(GBUFFER_FIRST_COMPOSITE_UNIT + index));
	}
	screen_quad_shader->set_vec2("u_gbuffer_visible_depths", gbuffer_visible_depths);

	// bind the forward image of the comparison pass to the unit after them (only in the Forward and Deferred Difference view, whose
	// frame was drawn both ways; no texture otherwise), and give the factor that the view multiplies the difference by
	const bool shows_difference =
		screen_debug_params.debug_mode == static_cast<GLuint>(Screen_Debug_Mode::PATH_DIFFERENCE) && path_difference.pixel_count > 0;
	glActiveTexture(GL_TEXTURE0 + COMPARISON_COMPOSITE_UNIT);
	glBindTexture(GL_TEXTURE_2D, shows_difference ? comparison_render_pass->get_texture_id(0) : 0);
	screen_quad_shader->set_int("u_comparison_texture", static_cast<GLint>(COMPARISON_COMPOSITE_UNIT));
	screen_quad_shader->set_float("u_difference_amplification", PATH_DIFFERENCE_AMPLIFICATION);

	// bind the image of the coverage pass to the next unit (only in the Render Path view; no texture otherwise), and tell whether
	// there is one, since sampling no texture gives 0, which would mark every pixel
	const bool shows_coverage = coverage_render_pass && is_coverage_complete;
	glActiveTexture(GL_TEXTURE0 + COVERAGE_COMPOSITE_UNIT);
	glBindTexture(GL_TEXTURE_2D, shows_coverage ? coverage_render_pass->get_texture_id(0) : 0);
	screen_quad_shader->set_int("u_transparent_coverage", static_cast<GLint>(COVERAGE_COMPOSITE_UNIT));
	screen_quad_shader->set_bool("u_has_transparent_coverage", shows_coverage);

	// bind the shadow maps to the unit after it, with the sampler that reads their depths without comparing them (only in the Shadow
	// Map view; no texture otherwise), and give the layer of the map to show (-1 for none). The unit is always set, since the maps
	// are another type of texture, which cannot share a unit with the others
	const Shadow_Map* const shown_shadow_map =
		screen_debug_params.debug_mode == static_cast<GLuint>(Screen_Debug_Mode::SHADOW_MAP) ? get_shown_shadow_map() : nullptr;
	glBindTextureUnit(SHADOW_MAP_COMPOSITE_UNIT, shown_shadow_map ? shadow_map_pass->get_texture_id() : 0);
	glBindSampler(SHADOW_MAP_COMPOSITE_UNIT, shown_shadow_map ? shadow_map_pass->get_depth_sampler_id() : 0);
	screen_quad_shader->set_int("u_shadow_maps", static_cast<GLint>(SHADOW_MAP_COMPOSITE_UNIT));
	screen_quad_shader->set_int("u_shadow_map_layer", shown_shadow_map ? static_cast<GLint>(shown_shadow_map - shadow_maps.data()) : -1);

	// bind the outline mask texture to texture unit 1 and set it as the active texture
	glActiveTexture(GL_TEXTURE1);
	screen_quad_shader->set_int("u_outline_mask_texture", 1);
	if (has_outline) // if there is an outline to render, bind the outline mask texture
		glBindTexture(GL_TEXTURE_2D, selection_manager->get_outline_mask_texture_id());
	else // otherwise, bind texture 0 to avoid undefined behavior in the shader
		glBindTexture(GL_TEXTURE_2D, 0);

	// bind the screen quad VAO and draw the screen quad
	glBindVertexArray(screen_quad_vao);
	glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, nullptr);
	glBindVertexArray(0);

	// unbind the texture to avoid accidental modifications
	glBindTexture(GL_TEXTURE_2D, 0);

	// unbind the G-buffer, the forward image, the coverage, and the shadow maps, so that the next frame does not draw into textures
	// that are still bound for sampling (and no texture of a material is read with the sampler of the shadow maps)
	if (shows_gbuffer)
	{
		for (GLuint index = 0; index < std::size(gbuffer_samplers); ++index)
		{
			glActiveTexture(GL_TEXTURE0 + GBUFFER_FIRST_COMPOSITE_UNIT + index);
			glBindTexture(GL_TEXTURE_2D, 0);
		}
		glActiveTexture(GL_TEXTURE0);
	}
	if (shows_difference)
	{
		glActiveTexture(GL_TEXTURE0 + COMPARISON_COMPOSITE_UNIT);
		glBindTexture(GL_TEXTURE_2D, 0);
		glActiveTexture(GL_TEXTURE0);
	}
	if (shows_coverage)
	{
		glActiveTexture(GL_TEXTURE0 + COVERAGE_COMPOSITE_UNIT);
		glBindTexture(GL_TEXTURE_2D, 0);
		glActiveTexture(GL_TEXTURE0);
	}
	if (shown_shadow_map)
	{
		glBindTextureUnit(SHADOW_MAP_COMPOSITE_UNIT, 0);
		glBindSampler(SHADOW_MAP_COMPOSITE_UNIT, 0);
	}

	glEnable(GL_DEPTH_TEST); // re-enable the depth test for subsequent rendering

	// the rest of the frame (the GUI) is drawn on the whole screen
	glViewport(0, 0, core->get_screen_width(), core->get_screen_height());
}

void Renderer::init_skybox_cube()
{
	// create skybox VAO, VBO, and EBO
	glGenVertexArrays(1, &skybox_vao);
	glGenBuffers(1, &skybox_vbo);
	glGenBuffers(1, &skybox_ebo);

	// bind and set skybox VAO, VBO, and EBO
	glBindVertexArray(skybox_vao);
	glBindBuffer(GL_ARRAY_BUFFER, skybox_vbo);
	glBufferData(GL_ARRAY_BUFFER, skybox_positions_vector.size() * sizeof(GLfloat), skybox_positions_vector.data(), GL_STATIC_DRAW);
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, skybox_ebo);
	glBufferData(GL_ELEMENT_ARRAY_BUFFER, skybox_indices_vector.size() * sizeof(GLuint), skybox_indices_vector.data(), GL_STATIC_DRAW);

	// set the vertex attribute pointers
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(GLfloat), (GLvoid*)0);

	glBindVertexArray(0); // unbind the VAO after setting it up
}

void Renderer::render_skybox_cube(std::shared_ptr<Texture> skybox_texture, glm::mat4& view, glm::mat4& projection)
{
	// disable depth writing for the skybox to prevent it from overwriting
	// the depth values of the scene's objects (skybox is rendered at the farthest depth),
	// and set the depth function to GL_LEQUAL to ensure the skybox is rendered
	// correctly when depth values are equal (skybox depth is 1.0) - avoids z-fighting
	glDepthMask(GL_FALSE);
	glDepthFunc(GL_LEQUAL);

	// disable face culling for skybox rendering since camera is inside the cube
	// looking at the interior (back) faces. This ensures the skybox is rendered correctly,
	// and avoids winding order ambiguity when rendering from the inside
	glDisable(GL_CULL_FACE);

	// set view and projection matrices for the skybox shader
	skybox_shader->use();
	// for the skybox, remove the translation from the view matrix, since the skybox
	// should always be centered and appear infinitely far away,
	// so we cast the mat4 to a mat3 and back to a mat4 to remove the translation component.
	// This way, the skybox will not move when the camera moves
	// and will only rotate based on the camera's orientation
	glm::mat4 view_no_translation = glm::mat4(glm::mat3(view)); // remove translation with a mat3 cast
	skybox_shader->set_mat4("u_view", view_no_translation);
	skybox_shader->set_mat4("u_projection", projection);
	// explicitly set the skybox texture unit to 0 to prevent reliance on defaults or previous bindings
	skybox_shader->set_int("u_skybox", 0);

	// bind the VAO for the skybox and bind the cubemap texture, then render the skybox
	glBindVertexArray(skybox_vao);
	glActiveTexture(GL_TEXTURE0); // ensure the correct texture unit is active before binding (0)
	glBindTexture(GL_TEXTURE_CUBE_MAP, skybox_texture->get_texture_id());
	glDrawElements(GL_TRIANGLES, skybox_index_count, GL_UNSIGNED_INT, 0);

	// reset depth function and re-enable depth writing after rendering the skybox
	glDepthFunc(GL_LESS);
	glDepthMask(GL_TRUE);

	// re-enable face culling after skybox rendering
	glEnable(GL_CULL_FACE);

	glBindVertexArray(0); // unbind the VAO after rendering
}

void Renderer::convert_hdr_to_cubemap_if_needed()
{
	// get the core instance, the scene manager, and the current skybox and check if it exists
	auto  core          = Core::get_instance();
	auto& scene_manager = core->get_scene_manager();
	auto& skybox        = scene_manager->get_skybox();
	if (!skybox)
		return; // if no skybox is set, return

	// in case the skybox is not HDR, there is nothing to convert, so return
	if (skybox->get_texture_type() != Texture_Type::HDR_EQUIRECTANGULAR)
		return;

	if (hdr_source_tex_id != skybox->get_texture_id())
	{ // if the HDR source texture has changed, reset the converted flag
		hdr_source_tex_id        = skybox->get_texture_id();
		hdr_to_cubemap_converted = false;
	}
	// only convert if not converted yet, otherwise return
	if (hdr_to_cubemap_converted)
		return;

	if (!equirect_to_cubemap_shader)
	{ // if the equirectangular to cubemap shader is not set, print an error message and return
		std::cerr << "[ERROR::RENDERER::convert_hdr_to_cubemap_if_needed] "
					 "Equirectangular to Cubemap Shader not set"
				  << std::endl;
		return;
	}

	// create HDR to cubemap FBO and RBO if not created yet
	// (they are capture FBO and RBOs because they are used to capture the six faces of the cubemap)
	if (!hdr_to_cubemap_fbo)
	{ // if the capture FBO and RBO are not created yet, create them
		glGenFramebuffers(1, &hdr_to_cubemap_fbo);
		glGenRenderbuffers(1, &hdr_to_cubemap_rbo);
	}

	// save currently bound FBO (main offscreen pass) so it can be restored later
	GLint prev_fbo{};
	glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prev_fbo); // get currently bound FBO

	// size the faces from the width of the image (see get_skybox_face_size), so that they keep its detail without using memory
	// for more: a 4096 x 2048 image gives faces of 2048 x 2048 (about 200 MB with their mipmaps, instead of the 800 MB that faces
	// of 4096 x 4096 took, for practically the same picture)
	GLint equirect_width{ 0 }, max_cube_map_size{ 0 };
	glGetTextureLevelParameteriv(skybox->get_texture_id(), 0, GL_TEXTURE_WIDTH, &equirect_width);
	glGetIntegerv(GL_MAX_CUBE_MAP_TEXTURE_SIZE, &max_cube_map_size);
	const GLuint capture_size{ get_skybox_face_size(equirect_width, max_cube_map_size) };

	// bind capture FBO and (re)configure depth RBO for the capture dimensions
	glBindFramebuffer(GL_FRAMEBUFFER, hdr_to_cubemap_fbo);
	glBindRenderbuffer(GL_RENDERBUFFER, hdr_to_cubemap_rbo);
	glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, capture_size, capture_size);
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, hdr_to_cubemap_rbo);

	// explicitely select color attachment 0 for rendering (avoids issues on some drivers and platforms)
	glDrawBuffer(GL_COLOR_ATTACHMENT0);

	// validate capture FBO completeness
	if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
	{ // if the capture FBO is not complete, print an error message, restore previous FBO, and return
		std::cerr << "[ERROR::RENDERER::convert_hdr_to_cubemap_if_needed] Capture FBO incomplete" << std::endl;
		glBindFramebuffer(GL_FRAMEBUFFER, prev_fbo);
		return;
	}

	// create empty cubemap texture to render to and attach to FBO (RGB16F for HDR)
	GLuint env_cubemap;
	glGenTextures(1, &env_cubemap);
	glBindTexture(GL_TEXTURE_CUBE_MAP, env_cubemap);
	for (unsigned int i{}; i < 6; ++i) // allocate space for the 6 faces of the cubemap
		glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, 0, GL_RGB16F, capture_size, capture_size, 0, GL_RGB, GL_FLOAT, nullptr);
	// set the cubemap texture parameters
	// set wrapping to clamp to edge to prevent seams
	glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
	// set filtering to linear and enable mipmaps for the cubemap
	// (i.e., use trilinear filtering when sampling the cubemap with mipmaps)
	glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
	glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

	// view/projection matrices for capturing data onto the 6 cubemap face directions
	glm::mat4 capture_proj    = glm::perspective(glm::radians(90.0f), 1.0f, 0.1f, 10.0f);
	glm::mat4 capture_views[] = {
		// 6 view matrices for the 6 faces of the cubemap (right, left, top, bottom, front, back)
		glm::lookAt(glm::vec3(0.0f), glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(0.0f, -1.0f, 0.0f)),  // +X
		glm::lookAt(glm::vec3(0.0f), glm::vec3(-1.0f, 0.0f, 0.0f), glm::vec3(0.0f, -1.0f, 0.0f)), // -X
		glm::lookAt(glm::vec3(0.0f), glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f)),   // +Y
		glm::lookAt(glm::vec3(0.0f), glm::vec3(0.0f, -1.0f, 0.0f), glm::vec3(0.0f, 0.0f, -1.0f)), // -Y
		glm::lookAt(glm::vec3(0.0f), glm::vec3(0.0f, 0.0f, 1.0f), glm::vec3(0.0f, -1.0f, 0.0f)),  // +Z
		glm::lookAt(glm::vec3(0.0f), glm::vec3(0.0f, 0.0f, -1.0f), glm::vec3(0.0f, -1.0f, 0.0f))  // -Z
	};

	if (!skybox_vao)
		init_skybox_cube(); // initialize the skybox cube if not done yet

	// activate the equirectangular to cubemap shader and set uniforms for conversion
	equirect_to_cubemap_shader->use();
	equirect_to_cubemap_shader->set_int("u_equirect_map", 0);
	equirect_to_cubemap_shader->set_mat4("u_projection", capture_proj);

	// bind the HDR equirectangular map to texture unit 0 for the shader to sample from
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, skybox->get_texture_id());

	// save current viewport so it can be restored later
	GLint prev_viewport[4];
	glGetIntegerv(GL_VIEWPORT, prev_viewport);
	glViewport(0, 0, capture_size, capture_size); // set viewport to the capture dimensions

	// render to each face of the cubemap by attaching it to the FBO and rendering the scene
	for (unsigned int i = 0; i < 6; ++i)
	{ // for each of the 6 faces of the cubemap, render the scene using the capture view
		equirect_to_cubemap_shader->set_mat4("u_view", capture_views[i]);
		// attach the face of the cubemap texture to the correponding FBO color attachment
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, env_cubemap, 0);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);                   // clear the necessary buffers
		glBindVertexArray(skybox_vao);                                        // bind the skybox VAO
		glDrawElements(GL_TRIANGLES, skybox_index_count, GL_UNSIGNED_INT, 0); // render the skybox cube
	}

	// generate mipmaps for the cubemap texture to enable trilinear filtering
	glBindTexture(GL_TEXTURE_CUBE_MAP, env_cubemap);
	glGenerateMipmap(GL_TEXTURE_CUBE_MAP);

	// restore previous FBO
	glBindFramebuffer(GL_FRAMEBUFFER, prev_fbo);
	// restore original viewport
	glViewport(prev_viewport[0], prev_viewport[1], prev_viewport[2], prev_viewport[3]);

	// replace the skybox with the new cubemap texture (the old HDR texture is released by its Texture object
	// once it is no longer used)
	scene_manager->set_skybox(std::make_shared<Texture>("Skybox Cubemap From HDR", env_cubemap, Texture_Type::CUBEMAP));
	hdr_to_cubemap_converted = true; // mark as converted to avoid redundant conversions

	std::cout << "[SUCCESS::RENDERER::convert_hdr_to_cubemap_if_needed] Converted HDR (src texId = " << hdr_source_tex_id
			  << ") to cubemap (texId = " << env_cubemap << ", faces of " << capture_size << " x " << capture_size << ")" << std::endl;

	// reset source id so a new HDR selection triggers fresh conversion logic properly
	hdr_source_tex_id = env_cubemap; // the active skybox is now the cubemap
}

void Renderer::release_dynamic_env_map(Dynamic_Env_Map_Entry& entry)
{
	// delete the FBO, RBO, and cubemap textures of the entry (if created), and reset their ids
	if (entry.fbo)
		glDeleteFramebuffers(1, &entry.fbo);
	if (entry.rbo)
		glDeleteRenderbuffers(1, &entry.rbo);
	if (entry.cubemap_tex_id)
		glDeleteTextures(1, &entry.cubemap_tex_id);
	if (entry.prev_cubemap_tex_id)
		glDeleteTextures(1, &entry.prev_cubemap_tex_id);
	entry = Dynamic_Env_Map_Entry{};
}

void Renderer::update_dynamic_env_maps()
{
	//// start measuring time for performance profiling
	// auto start_time{ std::chrono::high_resolution_clock::now() };

	// if already capturing, return
	if (is_capturing_dynamic_env_map)
		return;

	auto  core         = Core::get_instance();                      // get the core instance
	auto& node_manager = core->get_node_manager();                  // get the node manager
	auto& models       = node_manager->get_nodes(Node_Type::MODEL); // get the models from the node manager

	// find the models drawn with a material that needs a dynamic environment map (in any of their meshes),
	// with the highest resolution requested by their materials
	std::unordered_map<std::uint32_t, GLuint> required_resolutions;
	for (const auto& model : models)
	{
		if (!model || model->get_gizmo_type() != Gizmo_Type::NONE)
			continue;
		// skip the models that are not drawn: invisible ones, or those with an invisible ancestor (the main pass
		// does not traverse the children of invisible nodes)
		bool is_effectively_visible = model->get_is_visible();
		for (auto parent = model->get_parent(); is_effectively_visible && parent; parent = parent->get_parent())
			is_effectively_visible = parent->get_is_visible();
		if (!is_effectively_visible)
			continue;
		for (const auto& mesh : model->get_meshes())
		{
			const auto material = mesh ? get_mesh_material(*model, *mesh) : nullptr;
			if (material && material->get_environment_mode() == Environment_Mode::DYNAMIC)
			{
				auto& resolution = required_resolutions[model->get_id()];
				resolution       = std::max<GLuint>(resolution, material->get_environment_resolution());
			}
		}
	}

	// release the cubemaps that are no longer needed (or whose resolution changed), and add the new ones
	for (auto it = dynamic_env_maps.begin(); it != dynamic_env_maps.end();)
	{
		const auto required = required_resolutions.find(it->first);
		if (required == required_resolutions.end() || required->second != it->second.resolution)
		{
			release_dynamic_env_map(it->second);
			it = dynamic_env_maps.erase(it);
		}
		else
			++it;
	}
	for (const auto& [id, resolution] : required_resolutions)
		if (!dynamic_env_maps.contains(id))
			dynamic_env_maps[id].resolution = resolution;

	if (dynamic_env_maps.empty())
		return; // if no model needs a dynamic environment map, return

	// ensure a skybox cubemap exists for the dynamic env map captures
	auto& skybox_texture = core->get_scene_manager()->get_skybox();
	if (skybox_texture)
		convert_hdr_to_cubemap_if_needed();

	// flip buffers at the start of the update
	// (this makes last frame's "write" buffer -cubemap_tex_id-
	// this frame's "read" buffer -prev_cubemap_tex_id-)
	for (auto& [id, entry] : dynamic_env_maps)
	{
		if (!entry.initialized)
			continue; // a new cubemap has no previous capture yet
		std::swap(entry.cubemap_tex_id, entry.prev_cubemap_tex_id);
		entry.has_prev_cubemap = true; // mark that a valid "previous" cubemap now exists for reading
	}

	// set capturing flag to prevent re-entrance
	is_capturing_dynamic_env_map = true;

	// iterate over the models and capture the dynamic env maps of those that need one
	for (const auto& node : models)
	{
		// dynamically cast the node to a Model object
		auto model = dynamic_cast<Node*>(node.get());
		// if the cast fails or the model has a gizmo, skip to next model
		if (!model || model->get_gizmo_type() != Gizmo_Type::NONE)
			continue;

		// check if the model needs a dynamic env map
		auto it = dynamic_env_maps.find(model->get_id());
		if (it == dynamic_env_maps.end())
			continue; // if not found, skip to next model

		auto& entry = it->second; // get the dynamic env map entry
		// dynamically cast the model to a shared pointer for passing to the capture function
		auto model_ptr = std::dynamic_pointer_cast<Node>(node);
		// capture the dynamic environment map for the model into the "write" buffer (cubemap_tex_id)
		capture_dynamic_env_map_for_model(model_ptr, entry);
	}

	is_capturing_dynamic_env_map = false; // reset capturing flag after processing all models

	//// stop measuring time for performance profiling
	// auto end_time{ std::chrono::high_resolution_clock::now() };

	//// calculate the elapsed time in milliseconds and store it in the elapsed_time variable
	// auto elapsed_time = std::chrono::duration_cast<std::chrono::milliseconds>(end_time - start_time).count();

	//// print the elapsed time for the dynamic env map update with a counter to avoid spamming the console
	// static uint32_t render_counter = 0;
	// if ((render_counter++ % 60) == 0) // print every 60 frames
	//	std::cout << "[INFO::RENDERER::update_dynamic_env_maps] Dynamic env map update took "
	//	<< elapsed_time << " ms" << std::endl;
}

void Renderer::capture_dynamic_env_map_for_model(const std::shared_ptr<Node>& model, Dynamic_Env_Map_Entry& entry)
{
	// lazy initialization of cubemap texture, FBO, and RBO for the dynamic env map entry
	if (!entry.initialized)
	{
		// current cubemap texture initialization and configuration
		glGenTextures(1, &entry.cubemap_tex_id);
		glBindTexture(GL_TEXTURE_CUBE_MAP, entry.cubemap_tex_id);
		for (unsigned int i = 0; i < 6; ++i)
			glTexImage2D(
				GL_TEXTURE_CUBE_MAP_POSITIVE_X + i,
				0,
				GL_RGB16F,
				entry.resolution,
				entry.resolution,
				0,
				GL_RGB,
				GL_FLOAT,
				nullptr);
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

		// previous cubemap texture initialization and configuration (for temporal effects)
		glGenTextures(1, &entry.prev_cubemap_tex_id);
		glBindTexture(GL_TEXTURE_CUBE_MAP, entry.prev_cubemap_tex_id);
		for (unsigned int i = 0; i < 6; ++i)
			glTexImage2D(
				GL_TEXTURE_CUBE_MAP_POSITIVE_X + i,
				0,
				GL_RGB16F,
				entry.resolution,
				entry.resolution,
				0,
				GL_RGB,
				GL_FLOAT,
				nullptr);
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

		// FBO and RBO initialization
		glGenFramebuffers(1, &entry.fbo);
		glGenRenderbuffers(1, &entry.rbo);

		entry.initialized      = true;  // mark the entry as initialized
		entry.has_prev_cubemap = false; // no previous cubemap yet (no data captured)
	}

	GLint prev_fbo{}, prev_viewport[4];
	glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prev_fbo); // save currently bound FBO
	glGetIntegerv(GL_VIEWPORT, prev_viewport);        // save current viewport

	glBindFramebuffer(GL_FRAMEBUFFER, entry.fbo);                                                     // bind the dynamic env map FBO
	glBindRenderbuffer(GL_RENDERBUFFER, entry.rbo);                                                   // bind the RBO
	glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, entry.resolution, entry.resolution); // configure RBO storage
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, entry.rbo);       // attach RBO to FBO depth attachment
	glDrawBuffer(GL_COLOR_ATTACHMENT0); // select color attachment 0 for rendering
	// attach the first face of the cubemap before checking the completeness of the FBO (the loop below attaches
	// each face in turn), so that the FBO is checked with the color attachment it renders to
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_CUBE_MAP_POSITIVE_X, entry.cubemap_tex_id, 0);
	if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
	{ // validate FBO completeness, if incomplete, print error, restore FBO, and return
		std::cerr << "[ERROR::RENDERER::capture_dynamic_env_map_for_model] "
					 "Dynamic Env Map FBO incomplete for model id "
				  << model->get_id() << std::endl;
		glBindFramebuffer(GL_FRAMEBUFFER, prev_fbo); // restore previous FBO
		return;
	}

	// set up capture projection and views for the 6 cubemap faces: the planes are the ones of the scene's camera, so that a
	// reflection shows what the camera can see, at the scale of the scene (fixed planes cut it off at a fixed distance)
	const auto&     scene_camera    = Core::get_instance()->get_scene_manager()->get_camera();
	const GLfloat   capture_near    = scene_camera ? scene_camera->get_near_plane() : Camera::NEAR_PLANE;
	const GLfloat   capture_far     = scene_camera ? scene_camera->get_far_plane() : Camera::FAR_PLANE;
	glm::mat4       capture_proj    = glm::perspective(glm::radians(90.0f), 1.0f, capture_near, capture_far);
	const glm::vec3 pos             = model->get_world_position(); // capture from the model's position in world space
	glm::mat4       capture_views[] = {
		// 6 view matrices for the 6 faces of the cubemap (right, left, top, bottom, front, back)
		glm::lookAt(pos, pos + glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(0.0f, -1.0f, 0.0f)),  // +X
		glm::lookAt(pos, pos + glm::vec3(-1.0f, 0.0f, 0.0f), glm::vec3(0.0f, -1.0f, 0.0f)), // -X
		glm::lookAt(pos, pos + glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f)),   // +Y
		glm::lookAt(pos, pos + glm::vec3(0.0f, -1.0f, 0.0f), glm::vec3(0.0f, 0.0f, -1.0f)), // -Y
		glm::lookAt(pos, pos + glm::vec3(0.0f, 0.0f, 1.0f), glm::vec3(0.0f, -1.0f, 0.0f)),  // +Z
		glm::lookAt(pos, pos + glm::vec3(0.0f, 0.0f, -1.0f), glm::vec3(0.0f, -1.0f, 0.0f))  // -Z
	};

	glViewport(0, 0, entry.resolution, entry.resolution); // set viewport to capture resolution

	// render the scene from the model's position to each face of the cubemap
	for (GLuint i{}; i < 6; ++i)
	{
		// attach the face of the cubemap texture to the FBO color attachment
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, entry.cubemap_tex_id, 0);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); // clear necessary buffers

		// render the scene for the current capture view, excluding the model itself
		render_scene_for_env_map_capture(capture_views[i], capture_proj, model);
	}

	// generate mipmaps for the cubemap texture to enable trilinear filtering
	glBindTexture(GL_TEXTURE_CUBE_MAP, entry.cubemap_tex_id);
	glGenerateMipmap(GL_TEXTURE_CUBE_MAP);

	// restore previous FBO and viewport
	glBindFramebuffer(GL_FRAMEBUFFER, prev_fbo);
	glViewport(prev_viewport[0], prev_viewport[1], prev_viewport[2], prev_viewport[3]);
}

void Renderer::render_scene_for_env_map_capture(
	const glm::mat4&             capture_views,
	const glm::mat4&             capture_proj,
	const std::shared_ptr<Node>& exclude_model)
{
	auto  core          = Core::get_instance();      // get the core instance
	auto& node_manager  = core->get_node_manager();  // get the node manager
	auto& scene_manager = core->get_scene_manager(); // get the scene manager

	// inverse of the rotation part of the capture view matrix (used by the shaders that sample environment maps)
	glm::mat3 inv_view_rot = glm::transpose(glm::mat3(capture_views));

	// set the capture view and projection matrices, and the inverse view rotation, in every shader of the shader
	// library (the main pass sets them again with the camera's matrices)
	for (const auto& shader : core->get_shader_library()->get_shaders())
	{
		shader->use();
		shader->set_mat4("u_view", capture_views);
		shader->set_mat4("u_projection", capture_proj);
		shader->set_mat3("u_inv_view_rot", inv_view_rot);
	}

	// the lights are read from the light buffer, uploaded once per frame by upload_lights() in world space,
	// and transformed to view space by the shaders with the capture view matrix

	// render the drawable models of the scene, as the main pass finds them, so that a reflection shows what the scene shows,
	// except the excluded model (the one whose environment map is being captured) and the gizmos; the transparent models are kept
	// for after the skybox
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	std::vector<std::shared_ptr<Node>> transparent_models;
	for (const auto& model : collect_drawable_nodes(node_manager->get_nodes(Node_Type::MODEL), exclude_model.get()))
	{
		if (model->get_gizmo_type() != Gizmo_Type::NONE)
			continue;

		// render the model's own meshes (if any) with their materials, both faces of a two-sided model (e.g., a plane, which
		// the capture may see from its back face)
		if (is_transparent(*model))
			transparent_models.push_back(model);
		else
			render_node(model);
	}

	// render the skybox as background if available
	auto& skybox_texture = scene_manager->get_skybox();
	if (skybox_texture && skybox_texture->get_texture_type() == Texture_Type::CUBEMAP)
	{ // only render if skybox is a cubemap
		if (!skybox_vao)
			init_skybox_cube(); // initialize skybox cube if not done yet
		// render the skybox cube using the skybox shader and the provided view and projection matrices
		// (const_cast is used here to match the function signature)
		render_skybox_cube(skybox_texture, const_cast<glm::mat4&>(capture_views), const_cast<glm::mat4&>(capture_proj));
	}

	// render the transparent models over the opaque ones and the skybox, as the main pass does: from the farthest to the nearest to
	// the point of the capture (the position of the excluded model, the same for the six faces), without writing their depth, so
	// that they are blended with what is behind them and hide nothing
	if (exclude_model)
		sort_back_to_front(transparent_models, exclude_model->get_world_position());
	glDepthMask(GL_FALSE);
	for (const auto& model : transparent_models) render_node(model);
	glDepthMask(GL_TRUE); // the next face clears its depth, which needs the depth writes
}
