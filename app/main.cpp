/*
 * main.cpp
 * This file is the entry point of the App module. It serves as a simple test
 * of the Core engine. It follows these steps:
 * - It initializes the Core engine, which sets up OpenGL, window, and GUI, and
 * loads its shaders and materials.
 * - It sets up the scene chosen in the command line (see scenes/Scenes.h).
 * - It runs the main loop of the engine, which renders the scene and handles
 * events.
 * - It cleans up resources in the correct order and shuts down the engine.
 * Other important notes:
 * - GLFW_Renderer is used as the renderer implementation for the Core engine.
 * - The application uses the Core library to manage nodes, input, and scene
 * management.
 * Command-line options:
 * - --scene NAME: load the scene with the given name (see --list-scenes; "example" by default).
 * - --objects N, --surface NAME, --lights N, and --seed N: options of the stress scene: how many objects it has and their surface
 * (opaque, transparent, or mirror), how many point lights, and the seed of its random numbers, which makes the same scene again.
 * - --render-path NAME: draw the opaque objects with deferred shading ("deferred", the default) or forward ("forward").
 * - --shadows on|off: whether the directional lights cast shadows (on by default).
 * - --window-size WIDTHxHEIGHT: size of the window, in pixels (1600x1000 by default).
 * - --no-gui: no windows of the editor, so that the scene fills the window.
 * - --list-scenes: print the available scenes and exit.
 * - --frames N: render N frames and exit (e.g., for automated smoke tests).
 * - --help: print the usage and exit.
 */

#include <charconv>
#include <clocale>
#include <cstdint>
#include <filesystem>
#include <system_error>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

#include "gui/Gui.h"
#include "scenes/Scenes.h"

#include "core/Core.h"
#include "core/managers/Input_Manager.h"

#include "platform/renderer/GLFW_Renderer.h"

#include <glm/glm.hpp>

// Largest width and height of the window that can be asked for, in pixels: the largest texture that every OpenGL 4.5 context has
constexpr std::uint64_t MAX_WINDOW_SIZE{ 16384 };

// Command-line options of the application
struct App_Options
{
	std::string_view scene_name{ "example" }; // name of the scene to load
	Scene_Options    scene_options;           // options of the scene, for those that have them
	std::uint64_t    max_frames{ 0 };         // number of frames to render before exiting (0 means no limit)
	bool             list_scenes{ false };    // whether the list of scenes was requested
	bool             show_help{ false };      // whether the usage was requested
	std::string_view assets_dir;              // assets directory to use instead of the one that the engine finds (empty if none)

	std::vector<std::string_view> given_scene_options; // names of the options of the scene that were given (e.g., "--objects")

	bool                      is_deferred_shading_enabled{ true }; // whether the opaque objects are drawn with deferred shading, or forward
	bool                      is_shadow_mapping_enabled{ true };   // whether the directional lights cast shadows
	bool                      has_gui{ true };                     // whether the windows of the editor are drawn
	std::optional<glm::ivec2> window_size;                         // size of the window, in pixels (the engine's default without it)
};

// Parses the command-line arguments into the given options.
// Returns true if the arguments are valid, false otherwise (with error messages)
bool parse_command_line(int argc, char** argv, App_Options& options);

// Prints the command-line usage of the application
void print_usage(const char* program_name);

// Prints the scenes of the App, with their names and descriptions
void print_scenes();

// Initializes the Core engine (which also loads its shaders and materials) and
// sets up the renderer, with the given options. If the application is interactive (without
// a fixed number of frames), waits for the user to press Enter before exiting when the initialization fails.
// Returns true if initialization was successful, false otherwise (with error messages)
bool initialize_core(Core* engine, const App_Options& options);

int main(int argc, char** argv)
{
#ifdef _WIN32
	// the C library converts the characters of the paths in UTF-8 too, the code page that the manifest of the program sets (see
	// engine_use_utf8_code_page in cmake/EngineDependencies.cmake), so that the names of folders and files can have any letter. Only
	// the characters change: the numbers keep their decimal point
	std::setlocale(LC_CTYPE, ".UTF-8");
#endif

	// parse the command-line options
	App_Options options;
	if (!parse_command_line(argc, argv, options))
	{ // if the arguments are not valid, print the usage and exit with an error code
		print_usage(argv[0]);
		return -1;
	}
	if (options.show_help)
	{ // if the usage was requested, print it and exit
		print_usage(argv[0]);
		return 0;
	}
	if (options.list_scenes)
	{ // if the list of scenes was requested, print it and exit
		print_scenes();
		return 0;
	}

	// find the scene to load before initializing the engine, so that an unknown name fails without opening a window
	const Scene_Info* scene = find_scene(options.scene_name);
	if (!scene)
	{ // if there is no scene with that name, print the available scenes and exit with an error code
		std::cerr << "[ERROR::MAIN::main] Unknown scene: '" << options.scene_name << "'" << std::endl;
		print_scenes();
		return -1;
	}

	// the assets directory that was asked for must exist (the engine finds its own otherwise)
	if (!options.assets_dir.empty())
	{
		std::error_code error;
		if (!std::filesystem::is_directory(std::filesystem::path{ std::string{ options.assets_dir } }, error))
		{
			std::cerr << "[ERROR::MAIN::main] The assets directory does not exist: '" << options.assets_dir << "'" << std::endl;
			return -1;
		}
	}

	std::cout << "[INFO::MAIN::main] Starting the application..." << std::endl;

	Core* engine = Core::get_instance(); // retrieve the singleton instance of
										 // the Core class

	if (!options.assets_dir.empty())
		engine->set_assets_dir(std::filesystem::path{ std::string{ options.assets_dir } });

	if (!initialize_core(engine, options))
	{ // if initialization failed, exit with an error code
		return -1;
	}

	// set up the chosen scene, with the chosen options if it has any
	if (!scene->has_options)
		for (const auto& option : options.given_scene_options)
			std::cerr << "[WARNING::MAIN::main] The scene '" << scene->name << "' has no options, so " << option << " is ignored"
					  << std::endl;
	std::cout << "[INFO::MAIN::main] Loading the scene '" << scene->name << "'" << std::endl;
	scene->setup(engine, options.scene_options);

	engine->run(options.max_frames); // run the main loop of the engine, which will render the
									 // scene and handle events

	engine->shutdown(); // clean up resources in the correct order and shut down
						// the engine

	std::cout << "[SUCCESS::MAIN::main] Application finished successfully" << std::endl;

	return 0;
}

bool parse_command_line(int argc, char** argv, App_Options& options)
{
	// reads the value of an option, given as the next argument (e.g., "--frames 120") or in the same argument
	// (e.g., "--frames=120"). Returns false (with an error message) if the value is missing
	const auto read_value = [argc, argv](int& i, std::string_view argument, std::string_view option, std::string_view& value) {
		if (argument.size() > option.size())
		{ // the value is in the same argument, after the '='
			value = argument.substr(option.size() + 1);
			return true;
		}
		if (i + 1 >= argc)
		{ // if there is no next argument, print an error message and return false
			std::cerr << "[ERROR::MAIN::parse_command_line] Missing value for " << option << std::endl;
			return false;
		}
		value = argv[++i];
		return true;
	};

	// converts a value to an integer between the given minimum and maximum (the whole value must be a number).
	// Returns false (with an error message) if the value is not valid
	const auto to_integer =
		[](std::string_view value, std::string_view option, std::uint64_t minimum, std::uint64_t maximum, std::uint64_t& number) {
			auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
			if (error != std::errc{} || end != value.data() + value.size() || number < minimum || number > maximum)
			{
				std::cerr << "[ERROR::MAIN::parse_command_line] Invalid value for " << option << ": '" << value
						  << "' (expected an integer from " << minimum << " to " << maximum << ")" << std::endl;
				return false;
			}
			return true;
		};

	// converts a value that is one of two words to whether it is the first one.
	// Returns false (with an error message) if the value is neither
	const auto to_choice =
		[](std::string_view value, std::string_view option, std::string_view first, std::string_view second, bool& is_first) {
			if (value != first && value != second)
			{
				std::cerr << "[ERROR::MAIN::parse_command_line] Invalid value for " << option << ": '" << value << "' (expected " << first
						  << " or " << second << ")" << std::endl;
				return false;
			}
			is_first = value == first;
			return true;
		};

	// returns true if the argument is the given option, alone or followed by '=' and its value
	const auto is_option = [](std::string_view argument, std::string_view option) {
		return argument == option || (argument.starts_with(option) && argument.size() > option.size() && argument[option.size()] == '=');
	};

	for (int i{ 1 }; i < argc; i++)
	{ // iterate through the arguments (the first one is the program name)
		const std::string_view argument{ argv[i] };
		std::string_view       value;

		if (argument == "--help" || argument == "-h")
		{ // usage requested
			options.show_help = true;
		}
		else if (argument == "--list-scenes")
		{ // list of scenes requested
			options.list_scenes = true;
		}
		else if (is_option(argument, "--scene"))
		{ // name of the scene to load (validated by main, which knows the scenes)
			if (!read_value(i, argument, "--scene", value))
				return false;
			options.scene_name = value;
		}
		else if (is_option(argument, "--assets-dir"))
		{ // assets directory to use (validated by main)
			if (!read_value(i, argument, "--assets-dir", value))
				return false;
			options.assets_dir = value;
		}
		else if (is_option(argument, "--objects"))
		{ // number of objects of the scene
			std::uint64_t object_count{ 0 };
			if (!read_value(i, argument, "--objects", value) ||
				!to_integer(value, "--objects", 1, std::numeric_limits<int>::max(), object_count))
				return false;
			options.scene_options.object_count = static_cast<int>(object_count);
			options.given_scene_options.push_back("--objects");
		}
		else if (is_option(argument, "--surface"))
		{ // surface of the objects of the scene
			if (!read_value(i, argument, "--surface", value))
				return false;
			const auto surface = find_object_surface(value);
			if (!surface)
			{
				std::cerr << "[ERROR::MAIN::parse_command_line] Invalid value for --surface: '" << value
						  << "' (expected opaque, transparent, or mirror)" << std::endl;
				return false;
			}
			options.scene_options.surface = *surface;
			options.given_scene_options.push_back("--surface");
		}
		else if (is_option(argument, "--lights"))
		{ // number of point lights of the scene
			std::uint64_t light_count{ 0 };
			if (!read_value(i, argument, "--lights", value) ||
				!to_integer(value, "--lights", 0, std::numeric_limits<int>::max(), light_count))
				return false;
			options.scene_options.light_count = static_cast<int>(light_count);
			options.given_scene_options.push_back("--lights");
		}
		else if (is_option(argument, "--seed"))
		{ // seed of the random numbers of the scene
			std::uint64_t seed{ 0 };
			if (!read_value(i, argument, "--seed", value) ||
				!to_integer(value, "--seed", 0, std::numeric_limits<std::uint32_t>::max(), seed))
				return false;
			options.scene_options.seed = static_cast<std::uint32_t>(seed);
			options.given_scene_options.push_back("--seed");
		}
		else if (is_option(argument, "--render-path"))
		{ // how the opaque objects are drawn
			if (!read_value(i, argument, "--render-path", value) ||
				!to_choice(value, "--render-path", "deferred", "forward", options.is_deferred_shading_enabled))
				return false;
		}
		else if (is_option(argument, "--shadows"))
		{ // whether the directional lights cast shadows
			if (!read_value(i, argument, "--shadows", value) ||
				!to_choice(value, "--shadows", "on", "off", options.is_shadow_mapping_enabled))
				return false;
		}
		else if (is_option(argument, "--window-size"))
		{ // size of the window: two integers separated by an 'x'
			if (!read_value(i, argument, "--window-size", value))
				return false;
			const std::size_t separator = value.find('x');
			if (separator == std::string_view::npos)
			{
				std::cerr << "[ERROR::MAIN::parse_command_line] Invalid value for --window-size: '" << value
						  << "' (expected a width and a height, such as 1920x1080)" << std::endl;
				return false;
			}
			std::uint64_t width{ 0 }, height{ 0 };
			if (!to_integer(value.substr(0, separator), "the width of --window-size", 1, MAX_WINDOW_SIZE, width) ||
				!to_integer(value.substr(separator + 1), "the height of --window-size", 1, MAX_WINDOW_SIZE, height))
				return false;
			options.window_size = glm::ivec2{ static_cast<int>(width), static_cast<int>(height) };
		}
		else if (argument == "--no-gui")
		{ // no windows of the editor
			options.has_gui = false;
		}
		else if (is_option(argument, "--frames"))
		{ // number of frames to render before exiting
			if (!read_value(i, argument, "--frames", value) ||
				!to_integer(value, "--frames", 1, std::numeric_limits<std::uint64_t>::max(), options.max_frames))
				return false;
		}
		else
		{ // if the argument is unknown, print an error message and return false
			std::cerr << "[ERROR::MAIN::parse_command_line] Unknown argument: " << argument << std::endl;
			return false;
		}
	}

	return true;
}

void print_usage(const char* program_name)
{
	std::cout << "Usage: " << program_name << " [options]\n"
			  << "Options:\n"
			  << "  --scene NAME, --scene=NAME      Load the scene with the given name (\"example\" by default)\n"
			  << "  --objects N, --objects=N        Number of objects of the stress scene (1000 by default, or 25 mirrors)\n"
			  << "  --surface NAME, --surface=NAME  Surface of its objects: opaque (by default), transparent, or mirror\n"
			  << "  --lights N, --lights=N          Number of its point lights, besides its directional light (0 by default)\n"
			  << "  --seed N, --seed=N              Seed of its random numbers, to make the same scene again\n"
			  << "  --render-path NAME              Draw the opaque objects with deferred shading (deferred, by default) or forward\n"
			  << "  --shadows on|off                Whether the directional lights cast shadows (on by default)\n"
			  << "  --window-size WIDTHxHEIGHT      Size of the window, in pixels (1600x1000 by default)\n"
			  << "  --no-gui                        Draw no windows of the editor: the scene fills the window\n"
			  << "  --assets-dir PATH               Use the assets in PATH (e.g., a copy, to try the ASSETS window safely)\n"
			  << "  --list-scenes                   Print the available scenes and exit\n"
			  << "  --frames N, --frames=N          Render N frames and exit (e.g., for automated smoke tests)\n"
			  << "  -h, --help                      Print this help and exit" << std::endl;
}

void print_scenes()
{
	std::cout << "Scenes:\n";
	for (const auto& scene : get_scenes())
	{
		std::cout << "  " << scene.name << ": " << scene.description;
		if (scene.has_options)
			std::cout << " (options: --objects, --surface, --lights, and --seed)";
		std::cout << "\n";
	}
	std::cout << std::flush;
}

bool initialize_core(Core* engine, const App_Options& options)
{
	// create a GLFW_Renderer instance with the application's GUI (unless it was asked for none), and set it as the renderer for the
	// engine. Without a GUI layer, nothing changes the scene viewport, which is the whole window
	GLFW_Renderer* renderer = new GLFW_Renderer();
	if (options.has_gui)
		renderer->set_gui_layer(std::make_unique<GUI>());
	renderer->set_is_deferred_shading_enabled(options.is_deferred_shading_enabled);
	renderer->set_is_shadow_mapping_enabled(options.is_shadow_mapping_enabled);
	engine->set_renderer(renderer);

	if (options.window_size)
	{
		engine->set_screen_width(static_cast<GLuint>(options.window_size->x));
		engine->set_screen_height(static_cast<GLuint>(options.window_size->y));
	}

	if (engine->init()) // initialize the engine (OpenGL, window, GUI, etc.)
	{                   // if the initialization is successful, print a success message
		std::cout << "[SUCCESS::MAIN::initialize_core] Core initialized successfully" << std::endl;
		// the GUI tells in every frame whether the mouse moves the camera; without it, it always does
		if (!options.has_gui)
			engine->get_input_manager()->set_camera_control_enabled(true);
		// the system can give a window of another size than the one that was asked for
		const glm::ivec2 size{ static_cast<int>(engine->get_screen_width()), static_cast<int>(engine->get_screen_height()) };
		if (options.window_size && size != *options.window_size)
			std::cerr << "[WARNING::MAIN::initialize_core] The image has " << size.x << " x " << size.y << " pixels, not the "
					  << options.window_size->x << " x " << options.window_size->y
					  << " asked for (the system limits the sizes that a window can have)" << std::endl;
	}
	else
	{
		// if the initialization fails, print an error messages and shut down
		// the engine, then prompt the user to exit
		std::cerr << "[ERROR::MAIN::initialize_core] Failed to initialize the Core engine" << std::endl;
		engine->shutdown();
		if (options.max_frames == 0)
		{ // wait until the user presses a key before exiting
			std::cout << "[INFO::MAIN::initialize_core] Enter any key and press Enter to exit" << std::endl;
			std::cin.get();
		}
		return false; // indicate that the program should exit with an error
					  // code
	}

	return true; // indicate that the initialization was successful
}
