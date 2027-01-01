/*
 * Core.h
 * This file implments the Core class, which is is responsible for initializing OpenGL,
 * creating a window, and running the main loop.
 * It also manages the various managers used in the engine and holds the renderer instance,
 * and is thus responsible for coordinating their interactions.
 * It is a Singleton class.
 */

#include "Core.h"
#include "asset/Asset_Registry.h"

#include <iostream>
#include <memory>
#include <algorithm>

#include "shader/Shader.h"
#include "shader/Shader_Library.h"
#include "material/Material_Library.h"
#include "texture/Texture.h"
#include "camera/Camera.h"
#include "managers/Node_Manager.h"
#include "managers/Input_Manager.h"
#include "managers/Scene_Manager.h"
#include "managers/Selection_Manager.h"
#include "renderer/Renderer.h"
#include "utils/file_system/File_System_Utils.h"

// Static Instance initialization
// ------------------------------
Core* Core::instance{ nullptr };

// Constructors
// ------------
Core::Core() :
	renderer{ nullptr },
	node_manager{ std::make_shared<Node_Manager>() },
	input_manager{ std::make_shared<Input_Manager>() },
	scene_manager{ std::make_shared<Scene_Manager>() },
	selection_manager{ std::make_shared<Selection_Manager>() },
	shader_library{ std::make_shared<Shader_Library>() },
	material_library{ std::make_shared<Material_Library>() }
{}

// Destructor
// ----------
Core::~Core()
{
	std::cout << "[INFO::CORE::~Core] Core destructor called" << std::endl;
}

// Public Static Methods
// ---------------------
Core* Core::get_instance()
{
	if (!instance)
	{ // if the Core instance is null, create a new instance
		std::cout << "[INFO::CORE::get_instance] Creating Core instance..." << std::endl;
		instance = new Core();
	}
	return instance;
}

// Private Static Methods
// ----------------------
void Core::destroy_instance()
{
	if (instance)
	{ // check if the Core instance is not null before destroying it
		std::cout << "[INFO::CORE::destroy_instance] Destroying Core instance..." << std::endl;
		delete instance;    // destroy the Core instance
		instance = nullptr; // nullify the pointer to avoid dangling pointer issues
	}
}

// Private Methods
// ---------------
bool Core::resolve_directory(
	std::filesystem::path&       directory,
	const std::string&           folder_name,
	const std::filesystem::path& install_directory,
	const std::filesystem::path& source_directory)
{
	if (!directory.empty())
	{ // if the directory was set explicitly, only verify that it exists
		std::error_code error;
		if (!std::filesystem::is_directory(directory, error))
		{ // if it doesn't exist, print an error message and return false
			std::cerr << "[ERROR::CORE::resolve_directory] The " << folder_name << " directory was not found: " << directory.string()
					  << std::endl;
			return false;
		}
		directory = std::filesystem::absolute(directory, error);
	}
	else
	{ // otherwise, search the candidate locations in order of precedence
		std::filesystem::path executable_dir = File_System_Utils::get_executable_directory();
		std::error_code       error;
		std::filesystem::path current_dir = std::filesystem::current_path(error);

		std::vector<std::filesystem::path> candidates;
		if (!executable_dir.empty())
		{
			// the directory staged beside the executable (e.g., a packaged build)
			candidates.push_back(executable_dir / folder_name);
			// installation layout (<prefix>/bin/<executable> and <prefix>/<data dir>/...)
			candidates.push_back(executable_dir.parent_path() / install_directory);
		}
		if (!current_dir.empty())
		{ // the directory in the current working directory
			candidates.push_back(current_dir / folder_name);
		}
		// the directory in the Engine's source tree (development builds, where it is not copied)
		candidates.push_back(source_directory);

		directory = File_System_Utils::find_first_existing_directory(candidates);
		if (directory.empty())
		{ // if none of the candidates exists, print the searched locations and return false
			std::cerr << "[ERROR::CORE::resolve_directory] The " << folder_name << " directory was not found. Searched in:" << std::endl;
			for (const auto& candidate : candidates) std::cerr << "  " << candidate.string() << std::endl;
			return false;
		}
	}

	std::cout << "[INFO::CORE::resolve_directory] Using the " << folder_name << " directory: " << directory.string() << std::endl;
	return true;
}

bool Core::resolve_resources_dir()
{
	return resolve_directory(resources_dir, "resources", ENGINE_INSTALL_RESOURCES_DIR, ENGINE_SOURCE_RESOURCES_DIR);
}

bool Core::resolve_assets_dir()
{
	return resolve_directory(assets_dir, "assets", ENGINE_INSTALL_ASSETS_DIR, ENGINE_SOURCE_ASSETS_DIR);
}

bool Core::load_shaders()
{
	// load the engine's shader programs, described by the descriptor files of the shaders directory
	if (!shader_library->load_directory(resources_dir / "shaders"))
		return false;

	// give the renderer the shaders of its passes, and the selection manager the picking shader
	if (!renderer->set_shaders(*shader_library))
		return false;
	if (selection_manager)
		selection_manager->set_picking_shader(shader_library->get("Picking Shader"));

	return true;
}

bool Core::load_materials()
{
	// load the engine's materials, described by the descriptor files of the materials directory of the assets
	if (!material_library->load_directory(assets_dir / "materials", *shader_library))
		return false;

	// the renderer draws the meshes without a material of their own with the default material
	if (!material_library->get(Material_Library::DEFAULT_MATERIAL))
	{
		std::cerr << "[ERROR::CORE::load_materials] The material library has no material named '" << Material_Library::DEFAULT_MATERIAL
				  << "'" << std::endl;
		return false;
	}

	// the materials of the other folders of the assets, where a user can create, move, or copy them (after the ones of the
	// materials directory, whose names come first)
	Asset_Registry registry;
	if (registry.scan(assets_dir))
	{
		std::vector<std::filesystem::path> files;
		for (const Asset* asset : registry.get_assets_of_type(Asset_Type::MATERIAL))
			if (asset->path.parent_path() != "materials")
				files.push_back(assets_dir / asset->path);
		if (const std::size_t count = material_library->load_other_files(files, *shader_library); count > 0)
			std::cout << "[INFO::CORE::load_materials] Loaded " << count << " material(s) from other folders of the assets" << std::endl;
	}
	return true;
}

// Public Methods
// --------------
std::string Core::get_resource_path(const std::string& relative_path) const
{
	return (resources_dir / relative_path).string();
}

std::string Core::get_asset_path(const std::string& relative_path) const
{
	return (assets_dir / relative_path).string();
}

bool Core::init()
{
	// locate the resources and assets directories before anything is loaded from them
	if (!resolve_resources_dir())
	{ // if the resources directory is not found, print an error message and return false
		std::cerr << "[ERROR::CORE::init] Failed to locate the resources directory" << std::endl;
		return false;
	}
	if (!resolve_assets_dir())
	{ // if the assets directory is not found, print an error message and return false
		std::cerr << "[ERROR::CORE::init] Failed to locate the assets directory" << std::endl;
		return false;
	}

	// initialize the renderer
	if (!renderer->init())
	{ // if the renderer initialization fails, print an error message and return false
		std::cerr << "[ERROR::CORE::init] Failed to initialize renderer" << std::endl;
		return false;
	}

	// create a window with the specified width, height, and title; and configure it
	if (!renderer->create_window(screen_width, screen_height, "Test Window"))
	{ // if the window cannot be created, print an error message and return false
		std::cerr << "[ERROR::CORE::init] Failed to create the window" << std::endl;
		return false;
	}
	renderer->configure_window();

	// draw with the size that the framebuffer of the window really has, which may not be the one that was asked for (later changes
	// arrive at framebuffer_size_callback)
	if (const auto framebuffer_size = renderer->get_framebuffer_size())
	{
		screen_width  = static_cast<GLuint>(std::max(0, framebuffer_size->x));
		screen_height = static_cast<GLuint>(std::max(0, framebuffer_size->y));
	}

	// set callback functions
	renderer->set_callback_functions();

	// load all OpenGL function pointers with GLAD
	if (!gladLoadGLLoader(renderer->get_proc_address()))
	{ // if GLAD fails to load OpenGL functions, print an error message and return false
		std::cerr << "[ERROR::CORE::init] Failed to initialize GLAD" << std::endl;
		return false;
	}
	// now the OpenGL context is set up, and we can use OpenGL functions

	// print the OpenGL version and renderer of the context (useful to diagnose driver issues)
	std::cout << "[INFO::CORE::init] OpenGL " << glGetString(GL_VERSION) << " (" << glGetString(GL_RENDERER) << ", "
			  << glGetString(GL_VENDOR) << ")" << std::endl;
	// and the limits of the context that the renderer relies on (a limit below its needs is only a warning: the engine still
	// starts, and what needs more is not drawn)
	renderer->check_opengl_limits();

	// set the viewport to the window size
	renderer->set_viewport(screen_width, screen_height);

	// configure OpenGL global state
	renderer->config_opengl();
	// initialize the user interface
	renderer->init_gui();

	// load the engine's shaders, required by the renderer
	if (!load_shaders())
	{ // if the shaders fail to load, print an error message and return false
		std::cerr << "[ERROR::CORE::init] Failed to load the shaders" << std::endl;
		return false;
	}

	// load the engine's materials, which use the shaders
	if (!load_materials())
	{ // if the materials fail to load, print an error message and return false
		std::cerr << "[ERROR::CORE::init] Failed to load the materials" << std::endl;
		return false;
	}

	// if all the initializations are successful, print a success message and return true
	std::cout << "[SUCCESS::CORE::init] Core initialized successfully" << std::endl;
	return true;
}

void Core::run(std::uint64_t max_frames)
{
	std::cout << "[INFO::CORE::run] Starting main loop..." << std::endl;
	if (max_frames > 0)
		std::cout << "[INFO::CORE::run] The main loop will stop after " << max_frames << " frames" << std::endl;

	// number of frames rendered without waiting for events, at startup and after each event: the GUI needs
	// a few frames to settle some changes (e.g., new windows are laid out and become visible on the frame
	// after they first appear), which would otherwise only be displayed after the next event
	constexpr int FRAMES_AFTER_EVENT{ 3 };

	std::uint64_t frame_count{ 0 };                     // number of frames rendered so far
	int           pending_frames{ FRAMES_AFTER_EVENT }; // frames still to render before waiting for events again
	while (!renderer->should_close())
	{
		// while the window is minimized (or resized to an empty area), its framebuffer is 0 x 0, so nothing can be
		// rendered (e.g., the aspect ratio of the projection would be 0 / 0): wait for events until it is restored,
		// and then render a few frames, as after any event (even with a frame limit, since no frame is rendered)
		if (screen_width == 0 || screen_height == 0)
		{
			renderer->wait_for_events();
			pending_frames = FRAMES_AFTER_EVENT;
			continue;
		}

		// without a frame limit, wait for events once the pending frames have been rendered: the renderer
		// fully blocks until an event occurs, and when that happens, the renderer processes frames but
		// throttles the frame rate, reducing CPU / GPU usage and improving performance.
		// With a frame limit (e.g., automated tests without user input), never block, so that frames keep
		// being rendered (the events are still polled at the start of every frame)
		if (max_frames == 0)
		{
			if (pending_frames == 0)
			{
				renderer->wait_for_events();
				pending_frames = FRAMES_AFTER_EVENT;
			}
			--pending_frames;
		}

		// the marks of the frame timer do nothing unless the application has started it; the renderer marks its own passes
		Frame_Timer& frame_timer = renderer->get_frame_timer();
		frame_timer.begin_frame();
		renderer->frame_start_config(); // start of the frame configuration
		renderer->render_scene();       // composite the scene
		frame_timer.begin_pass(Frame_Pass::GUI);
		renderer->render_gui(); // render the GUI
		frame_timer.end_pass(Frame_Pass::GUI);
		frame_timer.end_frame_work();
		renderer->frame_end_config(); // end of the frame configuration
		frame_timer.end_frame();

		// stop once the requested number of frames has been rendered (if there is a frame limit), without the frames of the warm-up
		// of the frame timer
		if (max_frames > 0 && !frame_timer.get_is_warming_up() && ++frame_count >= max_frames)
		{
			std::cout << "[INFO::CORE::run] Frame limit reached (" << frame_count << " frames)" << std::endl;
			break;
		}
	}
}

void Core::shutdown()
{
	if (renderer)
	{ // check if the renderer is not null before shutting it down
		std::cout << "[INFO::CORE::shutdown] Destroying renderer..." << std::endl;
		renderer->shutdown_gui(); // the GUI must be shut down before the renderer

		// release every OpenGL object while the OpenGL context still exists (i.e., before the renderer
		// destroys the window): the selection render passes, the scene nodes, the shader programs,
		// and the renderer's own objects
		selection_manager.reset();
		scene_manager.reset();
		node_manager.reset();
		material_library.reset();
		shader_library.reset();
		renderer->release_resources();

		delete renderer;    // destroy the renderer (and its window) before the Core instance
		renderer = nullptr; // nullify the pointer to avoid dangling pointer issues
	}
	else
	{ // if the renderer is null, print an error message and return
		std::cerr << "[INFO::CORE::shutdown] Renderer is null during Core destruction!" << std::endl;
		return;
	}

	// destroy the Core instance itself and print a message to the console
	destroy_instance();
	std::cout << "[INFO::CORE::shutdown] Core shutdown complete" << std::endl;
}

void Core::load_textures(
	const std::vector<std::string>& texture_names,
	const std::vector<std::string>& texture_paths,
	const std::vector<std::string>& texture_types)
{
	for (GLuint i{}; i < texture_names.size(); i++)
	{
		auto texture = std::make_shared<Texture>(texture_names[i], texture_paths[i], Texture_Type::DIFFUSE);
		node_manager->add_node(std::move(texture));
	}
}

void Core::framebuffer_size_callback(GLint width, GLint height)
{
	// keep Core's notion of the default framebuffer size in sync with the actual window size
	screen_width  = static_cast<GLuint>(std::max(0, width));
	screen_height = static_cast<GLuint>(std::max(0, height));

	// a minimized window has an empty framebuffer (0 x 0), which is not rendered (see run): the viewport keeps its size until the
	// window is restored
	if (screen_width == 0 || screen_height == 0)
		return;

	// update the default framebuffer viewport (the offscreen, picking, and outline passes follow the scene viewport at the start of
	// the next frame, see Renderer::ensure_offscren_render_pass)
	if (renderer)
		renderer->set_viewport(screen_width, screen_height);
}

Scene_Viewport Core::get_scene_viewport() const
{
	const Scene_Viewport whole_framebuffer{ 0, 0, screen_width, screen_height };
	return requested_scene_viewport.value_or(whole_framebuffer).clipped_to(screen_width, screen_height);
}

std::optional<glm::vec3> Core::find_surface_point(GLdouble x, GLdouble y) const
{
	const Scene_Viewport viewport{ get_scene_viewport() };
	const auto           camera = scene_manager ? scene_manager->get_camera() : nullptr;
	if (!renderer || !camera || !viewport.contains(x, y))
		return std::nullopt;

	// the pixel of the offscreen image under the point (the image has the size of the scene viewport)
	return renderer->read_scene_point(static_cast<GLint>(x - viewport.x), static_cast<GLint>(y - viewport.y));
}

std::optional<Ray> Core::get_scene_ray(GLdouble x, GLdouble y) const
{
	const Scene_Viewport viewport{ get_scene_viewport() };
	const auto           camera = scene_manager ? scene_manager->get_camera() : nullptr;
	if (!camera || !viewport.contains(x, y))
		return std::nullopt;
	return camera->get_ray(static_cast<GLfloat>(x - viewport.x), static_cast<GLfloat>(y - viewport.y), viewport.width, viewport.height);
}

std::shared_ptr<Node> Core::find_node_at(GLdouble x, GLdouble y) const
{
	const Scene_Viewport viewport{ get_scene_viewport() };
	const auto           camera = scene_manager ? scene_manager->get_camera() : nullptr;
	if (!selection_manager || !camera || !viewport.contains(x, y))
		return nullptr;
	return selection_manager
		->find_node_at(static_cast<GLint>(x - viewport.x), static_cast<GLint>(y - viewport.y), camera.get(), node_manager.get());
}
