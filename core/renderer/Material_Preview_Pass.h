/*
 * Material_Preview_Pass.h
 * This file defines the Material_Preview_Pass class, which owns the OpenGL objects of the previews of the materials: the image of
 * each preview, the framebuffer that they are drawn into, and what a preview shows besides the material: the sphere, the two
 * lights, and the studio around them (a cubemap of the resources directory). It also has the camera that looks at the sphere.
 *
 * It is apart from Render_Pass, whose attachments have one sample for each pixel: here several samples smooth the edge of the
 * sphere, and each image has mipmaps, so that it can also be shown small. What is drawn, and when, is decided by the Renderer,
 * and which previews are kept by the Material_Preview_Cache.
 */

#pragma once

#include <memory>
#include <string>
#include <vector>

#include <glad/glad.h> // holds all OpenGL type declarations
#include <glm/glm.hpp>

class Mesh_Geometry;
class Texture;

class Material_Preview_Pass
{
public:
	// Public Constants
	// ----------------
	// width and height of the image of a preview, in pixels, and its mipmap levels (down to 1 x 1)
	static constexpr GLsizei IMAGE_SIZE{ 256 };
	static constexpr GLsizei IMAGE_LEVELS{ 9 };
	// samples of each pixel while a preview is drawn (every OpenGL 4.5 driver supports 4)
	static constexpr GLsizei SAMPLE_COUNT{ 4 };

	// Constructors
	// ------------
	Material_Preview_Pass()                             = default;
	Material_Preview_Pass(const Material_Preview_Pass&) = delete; // copy constructor (a pass owns its OpenGL objects)

	// Operator overloads
	// ------------------
	Material_Preview_Pass& operator=(const Material_Preview_Pass&) = delete; // copy assignment operator

	// Destructor
	// ----------
	// Releases the OpenGL objects, if there are any (requires the OpenGL context to be current)
	~Material_Preview_Pass();

	// Public Methods
	// --------------
	// Creates the framebuffer, the sphere, and the lights, and loads the studio from the six images of a cubemap (right, left, top,
	// bottom, front, and back). Returns true if the framebuffer is complete, that is, if the previews can be drawn. Without the
	// images (the texture says why), they are drawn over a plain color
	bool create(const std::vector<std::string>& studio_faces);
	// Returns the texture that holds the image of the preview with the given place, which is created (without contents) the first
	// time. As in every image drawn by OpenGL, its first row is the one at the bottom
	GLuint get_or_create_image(std::size_t index);
	// Binds the framebuffer, sets the viewport to the whole image, and clears it. From here to finish_image, the alpha of what is
	// drawn is not written, so that the image stays opaque where a translucent material is blended over the studio
	void start_image() const;
	// Draws the sphere (with the program that is in use)
	void draw_sphere() const;
	// Copies what was drawn since start_image into the image with the given place (see get_or_create_image), and makes its mipmaps
	void finish_image(std::size_t index);
	// Releases the OpenGL objects, if there are any
	void deallocate_resources();

	// Getters
	// Matrices of the camera, which looks at the sphere (of radius 1, at the origin) from slightly above
	static glm::mat4 get_view_matrix();
	static glm::mat4 get_projection_matrix();
	// Shader storage buffer with the lights of the previews, laid out as the one of the scene (see make_light_buffer_data)
	GLuint get_light_buffer_id() const { return light_ssbo; }
	// Cubemap of the studio, or nullptr if its images could not be loaded
	const std::shared_ptr<Texture>& get_studio() const { return studio; }

private:
	// Private Attributes
	// ------------------
	GLuint                         multisampled_fbo{ 0 }; // framebuffer that the previews are drawn into, with its two buffers
	GLuint                         color_rbo{ 0 }, depth_rbo{ 0 };
	GLuint                         image_fbo{ 0 }; // framebuffer that receives the samples, with the image of the preview attached
	std::vector<GLuint>            image_ids;      // texture of each preview (0 until it is asked for)
	GLuint                         light_ssbo{ 0 };
	std::shared_ptr<Mesh_Geometry> sphere;
	std::shared_ptr<Texture>       studio;
};
