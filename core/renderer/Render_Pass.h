/*
 * Render_Pass.h
 * This file defines the Render_Pass class, which is used to manage the lifecycle
 * of a framebuffer object (FBO) for rendering to a texture.
 */

#pragma once

#include <cstddef>
#include <iostream>
#include <string>
#include <vector>

#include <glad/glad.h> // holds all OpenGL type declarations

// Struct that defines the specification for creating a render pass
struct Render_Pass_Specification
{
	GLuint    width{ 0 };
	GLuint    height{ 0 };
	GLuint    color_attachment_count{ 1 };
	GLboolean has_depth_attachment{ true };
	GLboolean has_stencil_attachment{ true };
	// if true and has_depth_attachment is true, allocate a depth (or depth-stencil) texture instead of an RBO
	GLboolean depth_as_texture{ false };

	// sized internal format of each color attachment (e.g., GL_RGBA16F for the floating-point data of a G-buffer);
	// the attachments without a format in this vector (all of them, if it is empty) use GL_RGBA8
	std::vector<GLenum> color_formats{};
};

class Render_Pass
{
public:
	// Constructors
	// ------------
	Render_Pass();

	// Destructor
	// ----------
	~Render_Pass();

	// Public Methods
	// --------------
	// create a framebuffer object (FBO) with the specified render pass specification; returns true if the framebuffer is
	// complete (an incomplete one is also reported as an error)
	bool create(const Render_Pass_Specification& spec);
	// Set the framebuffer as the draw buffer for rendering
	void set_as_draw_buffer(GLint index = 0) const;
	// Set the framebuffer as the read buffer for reading back data
	void set_as_read_buffer(GLint index = 0) const;
	// bind the framebuffer for rendering
	void bind() const;
	// unbind the framebuffer
	void unbind() const;
	// Deallocate resources associated with the framebuffer
	void deallocate_resources();

	// Getters
	// Get the render pass specification as a string
	std::string get_specification_str() const;
	// Get the framebuffer object id
	GLuint get_fbo_id() const { return fbo_id; }
	// Get the renderbuffer object id
	GLuint get_rbo_id() const { return rbo_id; }
	// Get the texture id for the specified color attachment index
	GLuint get_texture_id(GLuint index = 0) const;
	// Get the sized internal format of the specified color attachment index (GL_RGBA8 by default)
	GLenum get_color_format(GLuint index = 0) const;
	// Get the texture id of the depth attachment if it was allocated as a texture (0 if not)
	GLuint get_depth_texture_id() const { return depth_texture_id; }
	// Get the memory of the attachments in bytes, from the sizes of their components that OpenGL reports (the driver may
	// add padding of its own), or 0 if the pass was not created
	std::size_t get_memory_size() const;

private:
	// Private Attributes
	// ------------------
	Render_Pass_Specification specification;

	GLuint fbo_id;           // framebuffer object identificator
	GLuint rbo_id;           // renderbuffer object identificator for depth and stencil attachment
	GLuint depth_texture_id; // depth (or depth-stencil) attachment texture id if depth_as_texture is true

	std::vector<GLuint> color_attachment_ids; // texture identificators for color attachments

	// Private Methods
	// ---------------
	// Get the names of the formats of the color attachments as a string (e.g., "RGBA16F, RGBA8")
	std::string get_color_formats_str() const;
};
