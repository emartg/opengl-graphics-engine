/*
 * Renderer.h
 * Defines the interface for all renderers, which are responsible for:
 * - Initializing OpenGL
 * - Creating and managing windows
 * - Rendering graphics
 * - Managing GUI elements
 * - Event polling and buffer swapping
 * - Handling input
 * - Etc.
 * This interface allows for different implementations of renderers, such as GLFW_Renderer, SDLRenderer, etc.
 */

#pragma once

#include <iostream>
#include <string>
#include <vector>
#include <algorithm>
#include <array>
#include <memory>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>

#include <glad/glad.h> // holds all OpenGL type declarations
#include <glm/glm.hpp>

#include "Frame_Timer.h"
#include "../material/Material_Preview_Cache.h"
#include "../utils/geometry/Shadow_Projection.h"

// Forward declaration of classes to avoid cyclic includes and allow virtual interfaces and pointers
class Core;
class Node;
class Render_Pass;
struct Render_Pass_Specification;
class Shadow_Map_Pass;
class Material_Preview_Pass;
class Shader;
class Shader_Library;
class Mesh;
class Texture;

enum class Buffer_Type
{
	UNDEFINED = 0,
	COLOR,
	DEPTH,
	STENCIL,
	COLOR_DEPTH,
	COLOR_STENCIL,
	DEPTH_STENCIL,
	ALL
};

// What the composite shows in the scene viewport: the value of Renderer::Screen_Debug_Params::debug_mode (see
// Renderer::get_screen_debug_mode_name). The G-buffer views show an attachment of the G-buffer of deferred shading, or all of
// them side by side in a grid of tiles (GBUFFER_OVERVIEW, see Renderer::get_gbuffer_overview_tile_name); the Render Path view
// tints the final image by the path that drew each pixel (see Render_Path), from the depth of the G-buffer and of the frame, and
// marks the pixels that the transparent nodes cover; the Forward and Deferred Difference view draws the frame both ways and shows
// their difference (see Renderer::get_path_difference); the Shadow Map view shows the shadow map of a directional light (see
// Renderer::get_shown_shadow_map)
enum class Screen_Debug_Mode : GLuint
{
	NORMAL = 0,
	INVERTED_COLORS,
	PICKING_COLORS,
	SOLID_COLOR,
	GRID_OVERLAY,
	GBUFFER_POSITION,
	GBUFFER_NORMAL,
	GBUFFER_ALBEDO,
	GBUFFER_SPECULAR,
	GBUFFER_SHININESS,
	GBUFFER_DEPTH,
	GBUFFER_OVERVIEW,
	RENDER_PATH,
	PATH_DIFFERENCE,
	SHADOW_MAP
};

// How a node is drawn (see Renderer::get_render_path): through the G-buffer of deferred shading (while deferred shading is on,
// see Renderer::set_is_deferred_shading_enabled), or forward, for the reason given by the name (see Renderer::get_render_path_name)
enum class Render_Path
{
	DEFERRED = 0,
	FORWARD_GIZMO,                 // a gizmo, drawn in wireframe with the color of its light
	FORWARD_TRANSPARENT,           // drawn with an opacity below 1, blended with what is behind it
	FORWARD_WITHOUT_GBUFFER_STAGE, // a material of the node has a shader without a G-buffer stage (or none that works)
	FORWARD_TRANSLUCENT_TEXTURE    // a material of the node has a texture whose opacity is below 1 somewhere
};

class Renderer
{
public:
	// Public Types
	// ------------
	// Struct that holds screen debug parameters to test screen-to-texture rendering (with default values)
	struct Screen_Debug_Params
	{
		GLuint    debug_mode{ 0 };                    // a Screen_Debug_Mode (0: regular rendering)
		glm::vec3 solid_color{ 0.75f, 0.25f, 0.25f }; // solid color for debug mode 1
		GLuint    grid_line_count{ 50 };              // number of lines for the grid overlay for debug mode 2
		GLfloat   grid_line_thickness{ 1.50f };       // line thickness in pixels for the grid overlay for debug mode 2
		glm::vec3 grid_bg_color{ 0.25f };             // background color for the grid overlay for debug mode 2
		glm::vec3 grid_line_color{ 0.75f };           // line color for the grid overlay for debug mode 2
	};
	// Struct that holds the difference between two images of the same size (see get_image_difference), in steps of 1 of 255 of
	// each channel
	struct Image_Difference
	{
		glm::uvec3  largest{ 0 };                      // largest difference of the red, green, and blue channels
		std::size_t different_pixel_count{ 0 };        // pixels with a channel that differs
		std::size_t large_difference_pixel_count{ 0 }; // pixels with a channel that differs by more than LARGE_IMAGE_DIFFERENCE
		std::size_t pixel_count{ 0 };                  // pixels compared (0 when the images were not compared)
	};
	// Struct that describes the shadow map of a directional light (see get_shadow_maps)
	struct Shadow_Map
	{
		std::uint32_t     light_id{ 0 }; // identifier of the light (see Node::get_id)
		std::string       light_name;
		Shadow_Projection projection;         // the box that the map covers
		GLfloat           bias{ 1.0f };       // how the map is sampled, the settings of the light (see
		GLint             filter_radius{ 1 }; // Directional_Light::get_shadow_bias and get_shadow_filter_radius)
	};

	// Constructor
	// -----------
	Renderer();

	// Destructor
	// ----------
	// pure virtual destructor, must be defined to allow derived classes to implement it
	virtual ~Renderer();

	// Public Static Methods
	// ---------------------
	// Returns the size of the faces of the cube map made from an equirectangular (HDR) skybox of the given width: half the width.
	// A face spans a quarter of the image (90 of its 360 degrees), and twice as many texels keep its detail through the second
	// filtering, when the sky is drawn (a quarter of the width visibly softens it); more only spends memory. Rounded up to a power
	// of two, kept between MIN_SKYBOX_FACE_SIZE and MAX_SKYBOX_FACE_SIZE, and within max_size (the largest cube map that the
	// driver supports; 0 or less for no such limit)
	static GLuint get_skybox_face_size(GLint equirect_width, GLint max_size);
	// Returns the name of a screen debug mode (see Screen_Debug_Mode), as a GUI lists it (e.g., "G-Buffer Normal"), or
	// "Unknown" for a value that is not a mode
	static const char* get_screen_debug_mode_name(GLuint mode);
	// Returns true if the screen debug mode shows the G-buffer or reads it (the Render Path view, and the Forward and Deferred
	// Difference view, which draws the frame through it), so that the G-buffer pass runs while it is shown
	static bool is_gbuffer_debug_mode(GLuint mode);
	// Returns the name of a tile of the G-Buffer Overview, counted from the top-left tile, row by row, in a grid of
	// GBUFFER_OVERVIEW_COLUMNS x GBUFFER_OVERVIEW_ROWS tiles (e.g., "Normal" for tile 2), or an empty string for an empty tile.
	// The composite draws the images and an application draws the names over them, if it wants to
	static const char* get_gbuffer_overview_tile_name(GLuint tile);
	// Returns how a render path is described in the console and in a GUI (e.g., "forward, its shader has no G-buffer stage"), or
	// "unknown" for a value that is not a path
	static const char* get_render_path_name(Render_Path path);
	// Returns the formats of the attachments of the G-buffer and of its depth, as the console and a GUI describe them
	static const char* get_gbuffer_formats();
	// Returns the difference between two images of 8-bit RGBA pixels (four bytes each, row by row, the alpha left out), or no
	// pixel compared (see Image_Difference::pixel_count) if their sizes differ or are not made of whole pixels
	static Image_Difference get_image_difference(std::span<const std::uint8_t> first_image, std::span<const std::uint8_t> second_image);
	// Sorts the nodes from the farthest to the nearest to a point in world space (the camera, or the center of an environment map),
	// by their world positions: the order in which the transparent nodes are blended
	static void sort_back_to_front(std::vector<std::shared_ptr<Node>>& nodes, const glm::vec3& viewpoint);
	// Returns the nodes that a pass of the scene can draw, found from the nodes of the list without a parent (the others are found
	// through theirs) in depth-first order: a hidden node is left out with everything inside it, and so are a light (the gizmos are
	// drawn apart) and the excluded node, if one is given; a group has nothing to draw itself, so only what is inside it is returned
	static std::vector<std::shared_ptr<Node>>
	collect_drawable_nodes(const std::vector<std::shared_ptr<Node>>& nodes, const Node* excluded_node = nullptr);

	// Public Constants
	// ----------------
	// limits of the size of the faces of a skybox converted from an equirectangular image (see get_skybox_face_size)
	static constexpr GLuint MIN_SKYBOX_FACE_SIZE{ 64 };
	static constexpr GLuint MAX_SKYBOX_FACE_SIZE{ 4096 };
	// number of screen debug modes (the values of Screen_Debug_Mode go from 0 to this number minus 1)
	static constexpr GLuint SCREEN_DEBUG_MODE_COUNT{ 15 };
	// color attachments of the G-buffer: the position, the normal, the albedo, and the specular color with the shininess, all
	// in view space, as resources/shaders/include/gbuffer.glsl writes them
	static constexpr GLuint GBUFFER_ATTACHMENT_COUNT{ 4 };
	// grid of the tiles of the G-Buffer Overview (the final image, the five views of the attachments, and the depth)
	static constexpr GLuint GBUFFER_OVERVIEW_COLUMNS{ 3 };
	static constexpr GLuint GBUFFER_OVERVIEW_ROWS{ 3 };
	// number of render paths (the values of Render_Path go from 0 to this number minus 1)
	static constexpr std::size_t RENDER_PATH_COUNT{ 5 };
	// difference of a channel, out of 255, above which a pixel counts as a large difference (see Image_Difference), and the factor
	// by which the Forward and Deferred Difference view multiplies the difference, so that the small ones can be seen
	static constexpr GLuint  LARGE_IMAGE_DIFFERENCE{ 2 };
	static constexpr GLfloat PATH_DIFFERENCE_AMPLIFICATION{ 16.0f };
	// texture units that the renderer reserves in every shader, after the units of the materials' texture slots (which are
	// limited to Shader_Library::MAX_TEXTURE_SLOTS, so that a slot never shares a unit with them): the shadow maps of the
	// directional lights, and the environment map of a material (the skybox or a dynamic cubemap). A shader of an application
	// leaves them to the renderer
	static constexpr GLuint SHADOW_MAP_UNIT{ 14 };
	static constexpr GLuint ENVIRONMENT_MAP_UNIT{ 15 };
	// width and height of a shadow map, in texels (see set_shadow_map_size): the default size, the smallest, and the largest, which
	// every OpenGL 4.5 driver supports; and largest number of directional lights that have a map
	static constexpr GLuint      DEFAULT_SHADOW_MAP_SIZE{ 2048 };
	static constexpr GLuint      MIN_SHADOW_MAP_SIZE{ 256 };
	static constexpr GLuint      MAX_SHADOW_MAP_SIZE{ 8192 };
	static constexpr std::size_t MAX_SHADOW_MAPS{ 4 };
	// binding points of the shader storage buffers that the renderer reserves, read by the shaders that include
	// resources/shaders/include/lighting.glsl: the lights of the scene, and the shadow maps of the directional lights
	static constexpr GLuint LIGHT_BUFFER_BINDING{ 0 };
	static constexpr GLuint SHADOW_MAP_BUFFER_BINDING{ 1 };

	// Public Methods
	// --------------
	virtual bool init() const = 0;
	virtual void config_opengl() const;
	// Prints the limits of the OpenGL context that the renderer relies on (the draw buffers and color attachments of the
	// G-buffer, the texture units of a fragment shader), with a warning for each one below what the renderer needs. Returns
	// true if none is below it. Call it once the context is current and OpenGL is loaded
	bool check_opengl_limits() const;
	// Creates a window with an OpenGL 4.5 core profile context and makes the context current.
	// Returns true if successful, false otherwise (e.g., if OpenGL 4.5 is not supported)
	virtual bool create_window(int width, int height, const char* title) = 0;
	virtual void configure_window() const                                = 0;
	virtual void poll_io_events() const                                  = 0;
	virtual void swap_buffers() const                                    = 0;
	virtual void clear_buffers(Buffer_Type buffer_type = Buffer_Type::ALL) const;
	virtual bool should_close() const = 0;

	// Blocks the main thread until an event occurs
	// (mouse movement, key press, node manipulation via GUI, etc.)
	// Keeps held widgets responsive thanks to a reasonable throttle refresh rate
	// when events are being processed
	virtual void wait_for_events() const = 0;

	// Getters
	// returns the function used by GLAD to load the OpenGL function pointers of the current context
	virtual GLADloadproc get_proc_address() const = 0;
	virtual float        get_time() const         = 0;
	virtual float        get_delta_time() const { return delta_time; }
	// returns the size of the framebuffer of the window, in pixels, which may differ from the one given to create_window (the system
	// can limit the size of a window, and a pixel is not a screen coordinate on high-DPI displays), or nothing if the renderer does
	// not tell it: the engine then draws with the size that it asked for
	virtual std::optional<glm::ivec2> get_framebuffer_size() const { return std::nullopt; }

	virtual Screen_Debug_Params& get_screen_debug_params() { return screen_debug_params; }

	// the timer of the frames, off until an application starts it (see Frame_Timer::start)
	Frame_Timer& get_frame_timer() { return frame_timer; }

	bool get_is_frustum_culling_enabled() const { return is_frustum_culling_enabled; }
	// number of drawable nodes in the scene, and number of them skipped by frustum culling, in the last frame
	std::size_t get_drawable_node_count() const { return drawable_node_count; }
	std::size_t get_culled_node_count() const { return culled_node_count; }

	bool get_is_instancing_enabled() const { return is_instancing_enabled; }
	// number of nodes drawn with instancing, and number of instanced draw calls used for them, in the last frame
	std::size_t get_instanced_node_count() const { return instanced_node_count; }
	std::size_t get_instanced_draw_call_count() const { return instanced_draw_call_count; }

	// number of lights uploaded to the light buffer in the last frame (only the isolated light, if one is, see
	// set_isolated_light_id)
	std::size_t get_light_count() const { return light_count_last_frame; }
	// identifier of the light that alone lights the frame (see Node::get_id), or 0 when every light does
	std::uint32_t get_isolated_light_id() const { return isolated_light_id; }

	// whether the opaque nodes that the G-buffer can draw (see get_render_path) are drawn into it and lit once per pixel by the
	// lighting pass (deferred shading, on by default), or forward, like every other node
	bool get_is_deferred_shading_enabled() const { return is_deferred_shading_enabled; }
	// number of the drawn nodes of a render path in the last frame (after frustum culling, whether deferred shading is on or
	// not; the light gizmos count as Render_Path::FORWARD_GIZMO)
	std::size_t get_render_path_node_count(Render_Path path) const;

	// whether the directional lights cast shadows (on by default): their shadow maps are drawn before each frame, and read by
	// every shader that lights a surface with compute_lighting (resources/shaders/include/lighting.glsl), in both paths and in the
	// environment maps. The maps are also drawn while the Shadow Map view is shown, so that it always has one to show, but then the
	// lighting does not read them
	bool get_is_shadow_mapping_enabled() const { return is_shadow_mapping_enabled; }
	// width and height of each shadow map, in texels (see set_shadow_map_size)
	GLuint get_shadow_map_size() const { return shadow_map_size; }
	// the shadow maps drawn for the last frame, one for each directional light with shadows (see Directional_Light::get_has_shadows;
	// the first MAX_SHADOW_MAPS of the scene, or only the isolated light, see set_isolated_light_id), in the order of their layers in
	// the texture; a light has none when nothing casts a shadow or its direction is not one
	const std::vector<Shadow_Map>& get_shadow_maps() const { return shadow_maps; }
	// number of nodes drawn into each shadow map for the last frame (see is_shadow_caster), and memory of the maps, in bytes
	std::size_t get_shadow_caster_count() const { return shadow_caster_count; }
	std::size_t get_shadow_map_memory_size() const;
	// the map that the Shadow Map view shows: the one of the light chosen with set_shown_shadow_map_light_id, or the first one if
	// that light has none; nullptr without maps
	const Shadow_Map* get_shown_shadow_map() const;

	// Returns the depth of the scene at a pixel of the scene viewport (measured from its top-left corner), as the depth buffer of
	// the last rendered frame stores it (0 at the near plane, 1 at the far plane, and 1 where nothing was drawn or only the sky), or
	// nothing when the pixel is outside the image or no frame was rendered yet. The image is the one of the last frame until the
	// next frame clears it, so a GUI layer reads what is on the screen while it is drawn. Transparent objects do not write depth, so
	// they are not found
	std::optional<GLfloat> read_scene_depth(GLint x, GLint y) const;
	// Returns the point of the surface drawn at a pixel of the scene viewport (measured from its top-left corner) in the last
	// rendered frame, in world units, or nothing where read_scene_depth finds nothing or only the sky. It is calculated with the
	// view of that frame, so it is right also when the camera has moved since then (for example with the first of several events
	// that arrive between two frames)
	std::optional<glm::vec3> read_scene_point(GLint x, GLint y) const;

	// Returns the material that draws a mesh of a node: the node's material (if it has one, for all its meshes),
	// the mesh's own material (e.g., the material of an imported model), or the default material
	std::shared_ptr<Material> get_mesh_material(const Node& node, const Mesh& mesh) const;
	// Returns true if the node is drawn as a transparent one: the material of one of its meshes draws it with an
	// opacity below 1, the node's own if the material allows it (see Material::get_opacity). The transparent nodes are
	// drawn after the opaque ones, from back to front, without writing their depth. A gizmo is never transparent
	bool is_transparent(const Node& node) const;
	// Returns how a node is drawn: through the G-buffer, if it is not a gizmo nor transparent and the shader of every material
	// that draws it has a G-buffer stage that works and reads no opacity below 1 from the material's textures (the channels
	// that the shader's descriptor gives as "opacity_channels"); forward otherwise, with the reason
	Render_Path get_render_path(const Node& node) const;
	// Returns true if the node is drawn into the shadow maps: it has geometry, neither it nor an ancestor is set to cast no shadows
	// (see Node::set_is_shadow_caster), and it is not a gizmo nor transparent (the shadow of a transparent object would be as dark
	// as the one of an opaque object)
	bool is_shadow_caster(const Node& node) const;

	// the G-buffer of deferred shading, which exists only while deferred shading is on or a G-buffer view is shown (see
	// is_gbuffer_debug_mode): its width and height (0 without one), the memory of its attachments in bytes, and the distances
	// from the camera, along its direction, to the nearest and the farthest point of the bounding boxes of the nodes drawn into
	// it in the last frame (within the clip planes), which the position and depth views are scaled to
	GLuint           get_gbuffer_width() const { return gbuffer_width; }
	GLuint           get_gbuffer_height() const { return gbuffer_height; }
	std::size_t      get_gbuffer_memory_size() const { return gbuffer_memory_size; }
	const glm::vec2& get_gbuffer_visible_depths() const { return gbuffer_visible_depths; }
	// number of nodes drawn into the G-buffer in the last frame (0 while there is no G-buffer)
	std::size_t get_gbuffer_node_count() const { return gbuffer_node_count; }
	// the difference between the frame drawn forward and drawn with deferred shading, measured in the last frame while the Forward
	// and Deferred Difference view is shown (no pixel compared otherwise)
	const Image_Difference& get_path_difference() const { return path_difference; }

	// Setters
	virtual void set_callback_functions() const = 0;
	virtual void set_viewport(int width, int height) const;
	virtual void set_clear_color(float r, float g, float b, float a = 1.0f) const;
	virtual void set_window_should_close() const = 0;
	// Chooses whether the swap of the buffers waits for the monitor (vertical synchronization), so that the image is never cut, or
	// not, so that the time of a frame can be measured. Returns false, and changes nothing, if the renderer cannot choose it. The
	// driver of the graphics card can be set to ignore it
	virtual bool set_is_vertical_sync_enabled(bool is_enabled) { return false; }

	virtual void set_screen_debug_params(const Screen_Debug_Params& params) { screen_debug_params = params; }

	void set_is_frustum_culling_enabled(bool is_enabled) { is_frustum_culling_enabled = is_enabled; }
	void set_is_instancing_enabled(bool is_enabled) { is_instancing_enabled = is_enabled; }
	// Turns deferred shading on or off (see get_is_deferred_shading_enabled), and reports a change in the console
	void set_is_deferred_shading_enabled(bool is_enabled);
	// Makes the light with the given identifier the only one that lights the frame, in both paths and in the environment maps
	// (only that light is uploaded to the light buffer), or every light with 0, and reports a change in the console. A light that
	// no longer exists gives the frame back to every light
	void set_isolated_light_id(std::uint32_t light_id);
	// Turns the shadows on or off (see get_is_shadow_mapping_enabled), and reports a change in the console
	void set_is_shadow_mapping_enabled(bool is_enabled);
	// Sets the width and height of each shadow map, in texels, from the next frame on, reports a change in the console, and returns
	// true. Returns false and keeps the current size when the given one is not from MIN_SHADOW_MAP_SIZE to MAX_SHADOW_MAP_SIZE. A
	// larger map has finer edges, and takes four times the memory for twice the size (16 MB for each light with the default one)
	bool set_shadow_map_size(GLuint size);
	// Chooses the light whose map the Shadow Map view shows (0 for the first map), and reports a change in the console
	void set_shown_shadow_map_light_id(std::uint32_t light_id);
	// Returns a texture with the preview of a material: a sphere drawn with it, and with the given parameters that an object
	// overrides (those that the material allows), in a small studio with lights of its own, so that the image does not depend on the
	// scene. It is an opaque image of Material_Preview_Pass::IMAGE_SIZE pixels of side, with mipmaps, whose first row is the one at
	// the bottom (ImGui shows it upright with the texture coordinates (0, 1) and (1, 0) for its corners).
	// It is called while the GUI is built, in every frame that shows the preview: the image is drawn later in the same frame, before
	// the GUI, and only if the material, its shader, or the overrides have changed since it was drawn. The renderer owns the
	// texture, which can hold another preview once this one is no longer asked for, so it is not kept for another frame. Returns 0
	// when there is no preview: no material, or one without a shader that works, or more than
	// Material_Preview_Cache::MAX_PREVIEWS different previews in one frame
	GLuint get_material_preview(const std::shared_ptr<Material>& material, const Material_Parameters& overrides = {});
	// Prints, once, the passes of the next frame in order and each drawn node with its render path, then the totals
	void request_frame_breakdown() { is_frame_breakdown_requested = true; }

	// Takes the shader programs used by the render passes from the shader library, by name (e.g., "Skybox Shader").
	// Returns true if the library has all of them, false otherwise (printing the missing ones)
	virtual bool set_shaders(const Shader_Library& shader_library);

	// Releases the OpenGL objects owned by the renderer (render passes, buffers, etc.).
	// It must be called while the OpenGL context still exists (i.e., before the window is destroyed);
	// otherwise, the destructor releases them. It can be called more than once
	void release_resources();

	// GUI
	virtual void init_gui() {};
	virtual void build_gui() const {};
	virtual void render_gui() const {};
	virtual void shutdown_gui() {};

	// Render Passes
	virtual void frame_start_config();
	virtual void render_scene();
	virtual void frame_end_config() const;


protected:
	// Protected Types
	// ---------------
	// Program that draws the meshes of a material: its shader (forward, lit and blended into the main pass), the G-buffer
	// variant of its shader (written into the G-buffer, see Shader::get_gbuffer_variant), or one of the two shadow map shaders
	// (only the depths are drawn, into a shadow map, see bind_shadow_map_shader)
	enum class Draw_Stage
	{
		FORWARD,
		GBUFFER,
		SHADOW
	};
	// Numbers of nodes drawn with instancing, and of the instanced draw calls used for them, by a call of render_opaque_nodes
	struct Instancing_Counts
	{
		std::size_t node_count{ 0 };
		std::size_t draw_call_count{ 0 };
	};
	// The drawable nodes of a frame, sorted by the passes that draw them (see render_scene_passes)
	struct Frame_Nodes
	{
		std::vector<std::shared_ptr<Node>> opaque;         // every opaque node, for a frame drawn forward
		std::vector<std::shared_ptr<Node>> deferred;       // the opaque nodes that the G-buffer can draw (only with a G-buffer)
		std::vector<std::shared_ptr<Node>> forward_opaque; // the other opaque nodes (only with a G-buffer)
		std::vector<std::shared_ptr<Node>> transparent;    // from back to front
	};
	// What render_scene_passes drew: the instancing counts of its opaque passes, the light gizmos, and whether the skybox was drawn
	struct Scene_Pass_Counts
	{
		Instancing_Counts gbuffer_counts{};
		Instancing_Counts forward_counts{};
		std::size_t       gizmo_count{ 0 };
		bool              has_skybox{ false };
	};

	// Protected Attributes
	// --------------------
	Render_Pass* main_render_pass;
	GLfloat      delta_time, last_frame_time; // time settings
	Frame_Timer  frame_timer;                 // see get_frame_timer

	// shader programs' smart pointers
	std::shared_ptr<Shader> single_albedo_shader;
	std::shared_ptr<Shader> screen_quad_shader;
	std::shared_ptr<Shader> picking_shader;
	std::shared_ptr<Shader> skybox_shader;
	std::shared_ptr<Shader> equirect_to_cubemap_shader;
	std::shared_ptr<Shader> deferred_lighting_shader;
	std::shared_ptr<Shader> shadow_map_shader;
	std::shared_ptr<Shader> cut_out_shadow_map_shader;

	// buffers for the screen quad (for rendering the offscreen texture to the screen)
	GLuint screen_quad_vao{}, screen_quad_vbo{}, screen_quad_ebo{};
	GLuint offscreen_width{}, offscreen_height{};
	// product of the projection and view matrices of the last rendered frame, which its depth belongs to (see read_scene_point)
	glm::mat4 scene_view_projection{ 1.0f };

	// screen debug parameters for testing screen-to-texture rendering
	Screen_Debug_Params screen_debug_params;

	// frustum culling: whether the nodes outside the camera's view are skipped, and statistics of the last frame
	bool        is_frustum_culling_enabled{ true };
	std::size_t drawable_node_count{ 0 }; // nodes with geometry to draw (visible and not pure containers)
	std::size_t culled_node_count{ 0 };   // drawable nodes skipped because they are outside the camera's view

	// instanced rendering: whether opaque shapes sharing a geometry are drawn with a single draw call,
	// the buffer with their per-instance data, and statistics of the last frame
	bool        is_instancing_enabled{ true };
	GLuint      instance_vbo{ 0 };
	std::size_t instanced_node_count{ 0 };      // nodes drawn with instancing
	std::size_t instanced_draw_call_count{ 0 }; // instanced draw calls (one per group of nodes sharing a geometry)

	// light buffer: a shader storage buffer with all the lights of the scene in world space (any number of them),
	// uploaded once per frame and read by the lit shaders from the binding point LIGHT_BUFFER_BINDING
	GLuint        light_ssbo{ 0 };
	std::size_t   light_count_last_frame{ 0 };
	std::uint32_t isolated_light_id{ 0 }; // see set_isolated_light_id

	// deferred shading (see set_is_deferred_shading_enabled), the drawn nodes of each render path in the last frame (indexed by
	// Render_Path), and whether the next frame is described in the console (see request_frame_breakdown)
	bool                                       is_deferred_shading_enabled{ true };
	std::array<std::size_t, RENDER_PATH_COUNT> render_path_node_counts{};
	bool                                       is_frame_breakdown_requested{ false };

	// G-buffer of deferred shading (see GBUFFER_ATTACHMENT_COUNT), created only while deferred shading is on or a G-buffer view
	// is shown, and released afterwards, with the size of the scene viewport, the memory of its attachments, and whether its
	// framebuffer is complete
	std::unique_ptr<Render_Pass> gbuffer_render_pass;
	GLuint                       gbuffer_width{ 0 }, gbuffer_height{ 0 };
	std::size_t                  gbuffer_memory_size{ 0 };
	bool                         is_gbuffer_complete{ false };
	glm::vec2                    gbuffer_visible_depths{ 0.0f }; // see get_gbuffer_visible_depths
	std::size_t                  gbuffer_node_count{ 0 };        // nodes drawn into the G-buffer in the last frame
	// screen debug mode of the previous frame, so that a change is reported once
	GLuint last_debug_mode{ 0 };
	// texture unit of the first G-buffer attachment in the composite, after the units of the screen, the outline mask, and
	// the two depth textures (0 to 3); the depth of the G-buffer follows its color attachments
	static constexpr GLuint GBUFFER_FIRST_COMPOSITE_UNIT{ 4 };

	// Forward and Deferred Difference view: the pass that the frame is also drawn into forward (the main pass is drawn with deferred
	// shading), created only while the view is shown, with the specification of the main pass, and whether its framebuffer is
	// complete; the difference measured in the last frame, whether it is printed once measured (when the view has just been
	// chosen), and the texture unit of the forward image in the composite, after the G-buffer and its depth
	std::unique_ptr<Render_Pass> comparison_render_pass;
	bool                         is_comparison_complete{ false };
	Image_Difference             path_difference{};
	bool                         is_path_difference_report_pending{ false };
	static constexpr GLuint      COMPARISON_COMPOSITE_UNIT{ GBUFFER_FIRST_COMPOSITE_UNIT + GBUFFER_ATTACHMENT_COUNT + 1 };

	// Render Path view: the pass that marks the pixels that the transparent nodes cover, which write no depth (see
	// render_coverage_pass), created only while the view is shown, with the size of the main pass, and whether its framebuffer is
	// complete; and the texture unit of its image in the composite, after the one of the comparison pass
	std::unique_ptr<Render_Pass> coverage_render_pass;
	bool                         is_coverage_complete{ false };
	static constexpr GLuint      COVERAGE_COMPOSITE_UNIT{ COMPARISON_COMPOSITE_UNIT + 1 };

	// shadow maps of the directional lights (see get_is_shadow_mapping_enabled): their OpenGL objects, created only while the maps
	// are drawn, with a layer for each of them, and the size of a map; the maps and the counts of the last frame (the nodes drawn
	// into each map, those of them drawn with instancing, the transparent nodes left out, the opaque ones set to cast no shadows, the
	// lights left without a map because there are too many, and those whose own shadows are off); the light whose map is shown (0 for
	// the first one); and the texture unit of the maps in the composite, after the one of the coverage pass
	bool                             is_shadow_mapping_enabled{ true };
	GLuint                           shadow_map_size{ DEFAULT_SHADOW_MAP_SIZE };
	std::unique_ptr<Shadow_Map_Pass> shadow_map_pass;
	std::vector<Shadow_Map>          shadow_maps;
	std::size_t                      shadow_caster_count{ 0 };
	Instancing_Counts                shadow_instancing_counts{};
	std::size_t                      shadowless_transparent_count{ 0 };
	std::size_t                      switched_off_caster_count{ 0 };
	std::size_t                      shadowless_light_count{ 0 };
	std::size_t                      switched_off_light_count{ 0 };
	std::uint32_t                    shown_shadow_map_light_id{ 0 };
	// shader storage buffer with the data of the maps, uploaded with them and read by the lit shaders from the binding point
	// SHADOW_MAP_BUFFER_BINDING
	GLuint                  shadow_map_ssbo{ 0 };
	static constexpr GLuint SHADOW_MAP_COMPOSITE_UNIT{ COVERAGE_COMPOSITE_UNIT + 1 };

	// fraction of its distance by which the selected object must be in front of the scene behind its outline for the outline to be
	// drawn there (the depths are compared as distances, so the same fraction holds near and far from the camera)
	static constexpr GLfloat OUTLINE_RELATIVE_DEPTH_BIAS{ 0.001f };

	// previews of the materials (see get_material_preview): which ones are kept, their OpenGL objects, created when the first one is
	// asked for, whether they could not be created (so that it is tried and reported once), and the number of them drawn for the
	// last frame
	Material_Preview_Cache                 material_preview_cache;
	std::unique_ptr<Material_Preview_Pass> material_preview_pass;
	bool                                   has_material_preview_error{ false };
	std::size_t                            drawn_material_preview_count{ 0 };

	// buffers for the skybox cube
	GLuint skybox_vao{}, skybox_vbo{}, skybox_ebo{};

	// buffers and flags for the HDR to cubemap conversion
	GLuint hdr_to_cubemap_fbo{}, hdr_to_cubemap_rbo{};
	bool   hdr_to_cubemap_converted{ false };
	GLuint hdr_source_tex_id{ 0 }; // to track if the HDR source texture has changed

	// attributes for dynamic environment maps
	struct Dynamic_Env_Map_Entry
	{
		GLuint fbo{ 0 }, rbo{ 0 };
		GLuint cubemap_tex_id{ 0 };      // write target for this frame
		GLuint prev_cubemap_tex_id{ 0 }; // stable sampling source for this frame
		GLuint resolution{ 512 };        // default resolution
		bool   initialized{ false };
		bool   has_prev_cubemap{ false }; // indicates if prev_cubemap_tex_id is valid (rendered at least once)
	};
	// map of dynamic env maps by node id, kept in sync with the nodes drawn with a dynamic environment material (on the texture
	// unit ENVIRONMENT_MAP_UNIT)
	std::unordered_map<std::uint32_t, Dynamic_Env_Map_Entry> dynamic_env_maps;
	bool is_capturing_dynamic_env_map{ false }; // flag to prevent recursion during dynamic env map capture

	// Protected Methods
	// -----------------
	// Renders a single node (i.e., only its own meshes if it has any, without rendering its children)
	// with the appropriate shader program (in the G-buffer and shadow stages, only the meshes of a node that is not a gizmo)
	void render_node(const std::shared_ptr<Node>& node, Draw_Stage stage = Draw_Stage::FORWARD);

	// Uses the program of the material for the stage (its shader, or the G-buffer variant of its shader), and sets the
	// material parameters and textures, the parameters that the node overrides and the material allows, the node's world
	// model matrix, and, forward, the environment map (in the shadow stage, only the matrix, on the shader of
	// bind_shadow_map_shader). Returns the program, or nullptr if the material has none for the stage
	const Shader* bind_material(const Material& material, const Node& node, Draw_Stage stage = Draw_Stage::FORWARD) const;
	// Uses the shader that draws a material into a shadow map, and returns it: the Shadow Map Shader, the same one for every
	// material, or, for a material whose textures cut parts out (see Material::get_opacity_maps), the Cut-Out Shadow Map Shader,
	// with those textures, so that the light goes through the holes. They are two programs because one that can discard a
	// fragment keeps the graphics card from testing the depths early, which only the materials with holes should pay for
	const Shader& bind_shadow_map_shader(const Material& material) const;
	// Draws the meshes of a node (if any), each one with its material, with the program of the stage
	void draw_model_meshes(const Node& node, Draw_Stage stage = Draw_Stage::FORWARD) const;
	// Binds the environment map of a material for a node (the skybox, or the node's dynamic cubemap) to the
	// ENVIRONMENT_MAP_UNIT texture unit, as the cubemap u_environment_map of the shader (which must be in use)
	void bind_environment_map(const Material& material, const Node& node, const Shader& shader) const;

	// Renders the opaque nodes: the nodes that share a geometry and a material that supports instancing (with a
	// single mesh, single-sided, and without overrides that the material allows other than the color and the opacity,
	// which each instance carries) are drawn with one instanced draw call per geometry and material, and the other
	// nodes one by one, with the programs of the stage. Returns the instancing counts of the call
	Instancing_Counts render_opaque_nodes(const std::vector<std::shared_ptr<Node>>& nodes, Draw_Stage stage = Draw_Stage::FORWARD);

	// Creates the G-buffer while deferred shading is on or a G-buffer view is shown (or recreates it when the scene viewport
	// changes size) and releases it otherwise, and reports a change of the screen debug mode
	void ensure_gbuffer_render_pass();
	// Releases the OpenGL objects of the G-buffer (if any)
	void release_gbuffer_render_pass();
	// Draws the given nodes (those whose render path is Render_Path::DEFERRED) into the G-buffer, with the G-buffer variants
	// of their shaders and without blending, and computes the depths that the views are scaled to (get_gbuffer_visible_depths).
	// The main pass is bound again afterwards. Returns the instancing counts of the pass
	Instancing_Counts render_gbuffer_pass(const std::vector<std::shared_ptr<Node>>& nodes, const glm::mat4& view);
	// Lights each pixel of the main pass that holds a surface of the G-buffer (the lighting pass of deferred shading, with the
	// Deferred Lighting Shader), then copies the depth of the G-buffer into the main pass, so that the passes that follow
	// (the forward nodes, the skybox, the transparent nodes, the gizmos) and the outline are drawn against it
	void render_deferred_lighting_pass(const glm::mat4& view);
	// Draws the passes of the scene into the bound pass, which is cleared: the opaque pass (with deferred shading, the G-buffer
	// pass, the lighting pass, the depth copy, and the other opaque nodes forward), the skybox, the transparent nodes, and the
	// light gizmos. Returns what it drew
	Scene_Pass_Counts render_scene_passes(const Frame_Nodes& nodes, bool is_deferred, glm::mat4& view, glm::mat4& projection);
	// Creates the comparison pass while the Forward and Deferred Difference view is shown (or recreates it when the scene viewport
	// changes size) and releases it otherwise
	void ensure_comparison_render_pass();
	// Reads the image of the comparison pass (drawn forward) and of the main pass (drawn with deferred shading), keeps their
	// difference (see get_path_difference), and prints it once when the view has just been chosen
	void measure_path_difference();
	// Creates the coverage pass while the Render Path view is shown, and releases it otherwise (ensure_offscren_render_pass recreates
	// it when the scene viewport changes size)
	void ensure_coverage_render_pass();
	// Marks in the coverage pass the pixels where the given nodes (the transparent ones) are visible in the frame that the main pass
	// holds: 0 where one of them is drawn, and 1 elsewhere. They are drawn with their own shaders, so that the texels that a
	// texture cuts out are not marked. The main pass is bound again afterwards
	void render_coverage_pass(const std::vector<std::shared_ptr<Node>>& nodes);
	// Prints the frame that was just drawn (see request_frame_breakdown): its passes in order (first the shadow maps, with the box
	// and the texel of each light, and before the passes of the scene the forward comparison, when the frame was also drawn forward
	// for the Forward and Deferred Difference view), with the instancing counts of the opaque passes, then each drawn node (after
	// frustum culling) with its render path, and the totals
	void print_frame_breakdown(
		const std::vector<std::shared_ptr<Node>>& nodes,
		const std::vector<Render_Path>&           paths,
		bool                                      is_deferred,
		bool                                      has_comparison,
		const Scene_Pass_Counts&                  counts) const;

	// Gives the frame back to every light if the isolated one (see set_isolated_light_id) is no longer in the scene, before anything
	// of the frame depends on it
	void check_isolated_light();
	// Draws the shadow maps of the frame, while they are on or the Shadow Map view is shown, or releases them otherwise: fits the
	// map of each directional light with shadows to the nodes that cast them, wherever the camera looks, and draws them into it. The
	// framebuffer and the viewport are put back afterwards
	void update_shadow_maps();
	// Uploads the data that the lit shaders need to read the shadow maps of the frame (see Shadow_Map_Data in
	// include/lighting.glsl), and binds it and the texture of the maps
	void upload_shadow_maps();
	// Uploads the lights of the scene to the light buffer (in world space, sorted by type; only the isolated light, if one is), each
	// directional light with the number of its shadow map while the shadows are on,
	// and binds it
	void upload_lights();

	// Draws the previews of the materials that were asked for while the GUI was built and have changed (see get_material_preview),
	// forward, one object each. The framebuffer, the viewport, the light buffer, and the cubemaps are put back afterwards, so that
	// the frame of the scene is the same with previews and without them
	void render_material_previews();

	// Returns the specification of the main pass of the given size, which the comparison pass shares: one color attachment, and
	// a depth and stencil texture (the outline composite reads the depth)
	static Render_Pass_Specification get_scene_pass_specification(GLuint width, GLuint height);
	// Returns the specification of the coverage pass of the given size: one channel of 8 bits, and a depth texture with the format
	// of the one of the main pass, which is copied into it
	static Render_Pass_Specification get_coverage_pass_specification(GLuint width, GLuint height);
	// Ensures the offscreen render pass, and the picking and outline passes of the selection manager, have the size of the scene
	// viewport (Core::get_scene_viewport)
	void ensure_offscren_render_pass();
	// Initializes the screen quad if it has not been initialized yet
	void init_screen_quad();
	// Composites the offscreen render pass texture into the scene viewport of the screen, and clears the rest of the screen
	void composite_to_screen();

	// Creates and configures the skybox cube buffers if not already done
	void init_skybox_cube();
	// Renders the skybox cube with the given texture, view, and projection matrices
	void render_skybox_cube(std::shared_ptr<Texture> skybox_texture, glm::mat4& view, glm::mat4& projection);

	// Converts an equirectangular HDR texture to a cubemap texture if needed
	void convert_hdr_to_cubemap_if_needed();

	// Dynamic environment map helpers
	// Updates the dynamic env maps: creates or releases the cubemaps of the nodes as their materials require them,
	// and captures the cubemap of each node from its position
	void update_dynamic_env_maps();
	// Releases the OpenGL objects of a dynamic env map entry
	void release_dynamic_env_map(Dynamic_Env_Map_Entry& entry);
	void capture_dynamic_env_map_for_model(const std::shared_ptr<Node>& model, Dynamic_Env_Map_Entry& entry);
	// Renders the visible models of the scene (forward, both faces of the two-sided ones), except the given one, whose environment
	// map is being captured, into a face of that map: the opaque models, the skybox, and the transparent models from back to front
	void render_scene_for_env_map_capture(
		const glm::mat4&             capture_view,
		const glm::mat4&             capture_projection,
		const std::shared_ptr<Node>& exclude_model);
};
