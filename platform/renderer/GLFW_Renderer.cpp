/*
 * GLFW_Renderer.cpp
 * Implements an inherited class of the Renderer interface using GLFW,
 * a library for creating windows and handling input.
 * It also owns the ImGui context and its GLFW and OpenGL backends, delegating the
 * application-specific windows to a Gui_Layer (if one is set).
 */

#include "GLFW_Renderer.h"

#include <algorithm>

#include <imgui.h>
#include <backends/imgui_impl_glfw.h>
#include <backends/imgui_impl_opengl3.h>

#include "core/Core.h"
#include "core/renderer/Renderer.h"
#include "core/managers/Selection_Manager.h"
#include "core/managers/Input_Manager.h"

GLFW_Renderer::GLFW_Renderer() : window{ nullptr }, gui_layer{ nullptr }, gui_initialized{ false } {}

GLFW_Renderer::~GLFW_Renderer()
{
	if (window)
	{
		std::cout << "[INFO::GLFW_RENDERER::~GLFW_Renderer] Shutting down GLFW..." << std::endl;
		glfwDestroyWindow(window);
		window = nullptr;
	}
	glfwTerminate();
	std::cout << "[INFO::GLFW_RENDERER::~GLFW_Renderer] GLFW shut down successfully" << std::endl;
}

bool GLFW_Renderer::init() const
{
	if (glfwInit() == GLFW_FALSE)
	{
		std::cerr << "[ERROR::GLFW_RENDERER::init] Failed to initialize GLFW" << std::endl;
		return false;
	}
	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 5);
	glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

#ifdef __APPLE__
	glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#endif

	std::cout << "[SUCCESS::GLFW_RENDERER::init] GLFW initialized successfully" << std::endl;
	return true;
}

bool GLFW_Renderer::create_window(int width, int height, const char* title)
{
	window = glfwCreateWindow(width, height, title, nullptr, nullptr);
	if (!window)
	{ // if the window (or its OpenGL context) cannot be created, print an error message and return false
		// (GLFW is terminated by the destructor)
		std::cerr << "[ERROR::GLFW_RENDERER::create_window] Failed to create GLFW window "
					 "(an OpenGL 4.5 core profile context is required; check that the GPU drivers are up to date)"
				  << std::endl;
		return false;
	}
	glfwMakeContextCurrent(window);

	// enable vsync (unless it was turned off) to synchronize the frame rate with the monitor's refresh rate and reduce screen tearing
	glfwSwapInterval(is_vertical_sync_enabled ? 1 : 0);
	return true;
}

void GLFW_Renderer::configure_window() const
{
	glfwSetWindowUserPointer(window, const_cast<GLFW_Renderer*>(this));
	glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
}

void GLFW_Renderer::poll_io_events() const
{
	glfwPollEvents();
}

void GLFW_Renderer::swap_buffers() const
{
	glfwSwapBuffers(window);
}

bool GLFW_Renderer::should_close() const
{
	return glfwWindowShouldClose(window);
}

float GLFW_Renderer::get_time() const
{
	return glfwGetTime();
}

std::optional<glm::ivec2> GLFW_Renderer::get_framebuffer_size() const
{
	if (!window)
		return std::nullopt; // the window is not created yet
	glm::ivec2 size{ 0 };
	glfwGetFramebufferSize(window, &size.x, &size.y);
	return size;
}

GLADloadproc GLFW_Renderer::get_proc_address() const
{
	// GLFW and GLAD declare the loader with different (but call-compatible) function pointer types
	return reinterpret_cast<GLADloadproc>(glfwGetProcAddress);
}

void GLFW_Renderer::set_callback_functions() const
{
	glfwSetFramebufferSizeCallback(window, framebuffer_size_callback);
	glfwSetCursorPosCallback(window, cursor_pos_callback);
	glfwSetScrollCallback(window, scroll_callback);
	glfwSetKeyCallback(window, key_callback);
	glfwSetMouseButtonCallback(window, mouse_button_callback);
}

void GLFW_Renderer::set_window_should_close() const
{
	glfwSetWindowShouldClose(window, true);
}

bool GLFW_Renderer::set_is_vertical_sync_enabled(bool is_enabled)
{
	is_vertical_sync_enabled = is_enabled;
	if (window) // otherwise, create_window applies it
		glfwSwapInterval(is_enabled ? 1 : 0);
	return true;
}

void GLFW_Renderer::wait_for_events() const
{
	ImGuiIO& io = ImGui::GetIO();

	// consider as interactions:
	// - mouse buttons pressed or held down (left, right, middle)
	// - any key pressed (e.g. when typing in a text field or using keyboard shortcuts)
	// - any ImGui widget active (e.g. sliders, buttons, text fields, etc.)
	bool mouse_button_down = io.MouseDown[0] || io.MouseDown[1] || io.MouseDown[2];
	bool key_pressed       = std::any_of(io.KeysData, io.KeysData + ImGuiKey_NamedKey_COUNT, [](const ImGuiKeyData& k) { return k.Down; });
	bool widget_active     = ImGui::IsAnyItemActive();
	// determine if the user is interacting based on the above conditions
	const bool interacting = mouse_button_down || key_pressed || widget_active;

	// define timeout for event waiting when interacting
	constexpr float event_wait_timeout = 1.0f / 60.0f; // ~60 Hz

	if (interacting) // while interacting, wake at ~60 Hz to maintain responsiveness
		glfwWaitEventsTimeout(event_wait_timeout);
	else // when idle, fully block until the next OS event (e.g., passive mouse motion)
		glfwWaitEvents();
}

void GLFW_Renderer::init_gui()
{
	// setup the Dear ImGui context
	IMGUI_CHECKVERSION();
	ImGui::CreateContext();

	// let the application configure the context (input flags, fonts, style, etc.)
	if (gui_layer)
		gui_layer->configure();

	// setup the platform (GLFW) and renderer (OpenGL 4.5 core, GLSL 450) backends
	ImGui_ImplGlfw_InitForOpenGL(window, true);
	ImGui_ImplOpenGL3_Init("#version 450");
	gui_initialized = true;
}

void GLFW_Renderer::build_gui() const
{
	// start a new ImGui frame
	ImGui_ImplOpenGL3_NewFrame();
	ImGui_ImplGlfw_NewFrame();
	ImGui::NewFrame();

	// draw the application-specific windows (if any)
	if (gui_layer)
		gui_layer->draw();
}

void GLFW_Renderer::render_gui() const
{
	ImGui::Render(); // generate the ImGui draw data
	ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

void GLFW_Renderer::shutdown_gui()
{
	if (gui_initialized)
	{ // check if the GUI was initialized before shutting it down
		std::cout << "[INFO::GLFW_RENDERER::shutdown_gui] Shutting down GUI..." << std::endl;
		// destroy the application-specific GUI layer before the ImGui context it uses
		gui_layer.reset();
		// shut down the backends (which release their OpenGL objects) and destroy the ImGui context
		ImGui_ImplOpenGL3_Shutdown();
		ImGui_ImplGlfw_Shutdown();
		ImGui::DestroyContext();
		gui_initialized = false;
	}

	std::cout << "[INFO::GLFW_RENDERER::shutdown_gui] GUI shut down successfully" << std::endl;
}

void GLFW_Renderer::framebuffer_size_callback(GLFWwindow* window, int width, int height)
{
	// set the viewport to the new framebuffer size
	Core::get_instance()->framebuffer_size_callback(width, height);
}

void GLFW_Renderer::cursor_pos_callback(GLFWwindow* window, double xpos, double ypos)
{
	// delegate the cursor position callback to the Input_Manager (it knows whether a drag of the camera is active)
	Core::get_instance()->get_input_manager()->cursor_pos_callback(xpos, ypos);
}

void GLFW_Renderer::scroll_callback(GLFWwindow* window, double xoffset, double yoffset)
{
	double x, y;
	if (!is_cursor_in_scene_viewport(window, x, y))
		return; // the wheel moves the camera only over the view of the scene

	// delegate the scroll callback to the Input_Manager, with the place of the cursor, which the camera moves towards
	Core::get_instance()->get_input_manager()->scroll_callback(xoffset, yoffset, x, y);
}

void GLFW_Renderer::key_callback(GLFWwindow* window, int key, int scancode, int action, int mods)
{
	// the keys belong to a GUI text field while the user types in it (erasing a digit with Delete must not delete the selected node,
	// and Escape must not close the window). WantTextInput is used and not WantCaptureKeyboard, which is also true whenever a GUI window
	// has the focus when keyboard navigation is enabled (for example after selecting a node in a window), and Delete and Escape must
	// work then. The ImGui context does not exist before the GUI is initialized
	// They belong to the GUI too while a popup is open (a menu, the list of a combo, or a dialog), whatever it contains: the user presses
	// Escape to leave it, and Delete must not delete the node behind it. This callback runs before the one of ImGui, so the popup that
	// a key press closes is still open here, and the same press never closes the window too
	if (ImGui::GetCurrentContext() && (ImGui::GetIO().WantTextInput || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)))
		return;

	// delegate the key callback to the Input_Manager
	if (key == GLFW_KEY_ESCAPE && action == GLFW_PRESS)
		Core::get_instance()->get_input_manager()->key_callback("ESC_PRESSED");
	else if (key == GLFW_KEY_DELETE && action == GLFW_PRESS)
		Core::get_instance()->get_input_manager()->key_callback("DEL_PRESSED");
	else if (action == GLFW_PRESS)
	{
		// convert the key code to a string representation
		std::string keyStr(1, static_cast<char>(key));
		Core::get_instance()->get_input_manager()->key_callback(keyStr + "_PRESSED");
	}
}

void GLFW_Renderer::mouse_button_callback(GLFWwindow* window, int button, int action, int mods)
{
	if (button == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_PRESS)
	{                                 // if the left mouse button is pressed, perform object picking
		ImGuiIO& io = ImGui::GetIO(); // get the ImGui IO structure

		if (io.WantCaptureMouse)
			return; // ignore clicks over GUI

		// get the current cursor position in pixels of the framebuffer (on high-DPI displays, the window size in screen coordinates
		// differs from the framebuffer size in pixels)
		double xpos, ypos;
		get_cursor_in_framebuffer(window, xpos, ypos);

		// only a click over the scene viewport picks, at its position in the viewport (whose size the picking pass has)
		auto                 core           = Core::get_instance();
		const Scene_Viewport scene_viewport = core->get_scene_viewport();
		if (!scene_viewport.contains(xpos, ypos))
			return;
		core->get_selection_manager()->queue_pick(
			xpos - scene_viewport.x,
			ypos - scene_viewport.y,
			static_cast<GLsizei>(scene_viewport.width),
			static_cast<GLsizei>(scene_viewport.height));
	}
	else if (button == GLFW_MOUSE_BUTTON_RIGHT || button == GLFW_MOUSE_BUTTON_MIDDLE)
	{ // the right button orbits the camera and the middle button pans it, while it is held
		const std::string name{ button == GLFW_MOUSE_BUTTON_RIGHT ? "RMB" : "MIDDLE" };
		if (action == GLFW_PRESS)
		{
			double x, y;
			if (ImGui::GetIO().WantCaptureMouse || !is_cursor_in_scene_viewport(window, x, y))
				return; // a drag of the camera starts only over the view, not over the GUI or outside the scene viewport
			Core::get_instance()->get_input_manager()->mouse_button_callback(name + "_PRESSED", x, y);
		}
		else if (action == GLFW_RELEASE) // a release always ends the drag, also over the GUI
			Core::get_instance()->get_input_manager()->mouse_button_callback(name + "_RELEASED");
	}
}

// Private Static Methods
// ----------------------
void GLFW_Renderer::get_cursor_in_framebuffer(GLFWwindow* window, double& x, double& y)
{
	glfwGetCursorPos(window, &x, &y);

	// the cursor is in screen coordinates: scale it by the ratio of the framebuffer size to the window size (1 unless the display
	// has a high DPI)
	int window_width, window_height, framebuffer_width, framebuffer_height;
	glfwGetWindowSize(window, &window_width, &window_height);
	glfwGetFramebufferSize(window, &framebuffer_width, &framebuffer_height);
	if (window_width > 0 && window_height > 0)
	{
		x *= static_cast<double>(framebuffer_width) / window_width;
		y *= static_cast<double>(framebuffer_height) / window_height;
	}
}

bool GLFW_Renderer::is_cursor_in_scene_viewport(GLFWwindow* window, double& x, double& y)
{
	get_cursor_in_framebuffer(window, x, y);
	return Core::get_instance()->get_scene_viewport().contains(x, y);
}
