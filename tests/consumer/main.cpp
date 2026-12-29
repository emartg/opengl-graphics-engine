/*
 * main.cpp
 * This file is the entry point of the consumer test, a standalone application that uses the Engine
 * as an external dependency. It follows these steps:
 * - It creates a GLFW_Renderer with its own GUI layer, and initializes the Core engine.
 * - It sets up a minimal scene (a camera).
 * - It renders a fixed number of frames, with the preview of a material in its GUI, checks the image of the preview and that
 *   OpenGL reports no error, and shuts down the engine.
 */

#include <algorithm>
#include <cstddef>
#include <iostream>
#include <memory>
#include <vector>

#include <imgui.h>

#include "core/Core.h"
#include "core/camera/Camera.h"
#include "core/managers/Node_Manager.h"
#include "core/managers/Scene_Manager.h"
#include "core/material/Material_Library.h"
#include "core/renderer/Material_Preview_Pass.h"

#include "platform/renderer/GLFW_Renderer.h"

// Returns the preview of the default material, which an application asks for while its GUI is built
static GLuint get_default_material_preview()
{
	const Core* engine = Core::get_instance();
	return engine->get_renderer()->get_material_preview(engine->get_material_library()->get(Material_Library::DEFAULT_MATERIAL));
}

// Returns true if the preview of the default material was drawn: it is opaque, and the sphere at its center differs from the
// studio at its corner
static bool check_material_preview()
{
	const GLuint preview = get_default_material_preview();
	if (preview == 0)
		return false;
	constexpr std::size_t      SIZE{ Material_Preview_Pass::IMAGE_SIZE };
	std::vector<unsigned char> pixels(SIZE * SIZE * 4);
	glGetTextureImage(preview, 0, GL_RGBA, GL_UNSIGNED_BYTE, static_cast<GLsizei>(pixels.size()), pixels.data());
	for (std::size_t i = 3; i < pixels.size(); i += 4)
		if (pixels[i] != 255)
			return false;
	const auto center = pixels.begin() + static_cast<std::ptrdiff_t>((SIZE / 2 * SIZE + SIZE / 2) * 4);
	return !std::equal(center, center + 3, pixels.begin());
}

// GUI layer of the consumer test, with a single ImGui window
class Consumer_Gui : public Gui_Layer
{
public:
	void draw() override
	{
		// set the position and size explicitly, so that the window is visible from the first frame
		ImGui::SetNextWindowPos(ImVec2{ 20.0f, 20.0f });
		ImGui::SetNextWindowSize(ImVec2{ 360.0f, 200.0f });
		ImGui::Begin("Consumer Test");
		ImGui::TextUnformatted("Rendered with Engine::Platform");
		// the first row of the image is the one at the bottom
		ImGui::Image(
			static_cast<ImTextureID>(get_default_material_preview()),
			ImVec2{ 128.0f, 128.0f },
			ImVec2{ 0.0f, 1.0f },
			ImVec2{ 1.0f, 0.0f });
		ImGui::End();
	}
};

int main()
{
	Core* engine = Core::get_instance(); // retrieve the singleton instance of the Core class

	// create a GLFW_Renderer instance with the consumer's GUI, and set it as the renderer for the engine
	GLFW_Renderer* renderer = new GLFW_Renderer();
	renderer->set_gui_layer(std::make_unique<Consumer_Gui>());
	engine->set_renderer(renderer);

	if (!engine->init())
	{ // if the initialization fails, shut down the engine and exit with an error code
		engine->shutdown();
		return -1;
	}

	// create a camera, since the renderer requires one to render the scene
	auto camera = std::make_shared<Camera>("Camera");
	engine->get_scene_manager()->set_camera(camera);
	engine->get_node_manager()->add_node(std::move(camera));

	engine->run(60); // render 60 frames and exit the main loop

	// check what was drawn while the OpenGL context exists
	const bool   is_preview_drawn = check_material_preview();
	const GLenum error            = glGetError();
	if (!is_preview_drawn)
		std::cerr << "[ERROR::MAIN::main] The preview of the default material was not drawn" << std::endl;
	if (error != GL_NO_ERROR)
		std::cerr << "[ERROR::MAIN::main] OpenGL reported the error " << error << std::endl;

	engine->shutdown(); // clean up resources in the correct order and shut down the engine

	return is_preview_drawn && error == GL_NO_ERROR ? 0 : -1;
}
