/*
 * Shadow_Map_Pass.h
 * This file defines the Shadow_Map_Pass class, which owns the OpenGL objects of the shadow maps of the directional lights: a
 * depth texture with a layer for each light, the framebuffer that draws into one layer at a time, and the sampler that reads the
 * depths as they are.
 *
 * It is apart from Render_Pass, whose attachments are 2D textures: here every map is a layer of one texture array, so that the
 * lit shaders can reach the maps of all the lights through a single texture unit. What is drawn into the maps, and with which
 * projection (see Shadow_Projection), is decided by the Renderer.
 */

#pragma once

#include <cstddef>

#include <glad/glad.h> // holds all OpenGL type declarations

class Shadow_Map_Pass
{
public:
	// Constructors
	// ------------
	Shadow_Map_Pass()                       = default;
	Shadow_Map_Pass(const Shadow_Map_Pass&) = delete; // copy constructor (a pass owns its OpenGL objects)

	// Operator overloads
	// ------------------
	Shadow_Map_Pass& operator=(const Shadow_Map_Pass&) = delete; // copy assignment operator

	// Destructor
	// ----------
	// Releases the OpenGL objects, if there are any (requires the OpenGL context to be current)
	~Shadow_Map_Pass();

	// Public Methods
	// --------------
	// Creates (or recreates) the maps: layer_count layers of size x size texels with a depth of 24 bits. Returns true if the
	// framebuffer is complete, that is, if the maps can be drawn
	bool create(GLuint size, GLuint layer_count);
	// Binds the framebuffer with the given layer attached, sets the viewport to the whole map, and clears it to the farthest depth
	// (which needs the depth writes on, as they are between two passes)
	void bind_layer(GLuint layer) const;
	// Releases the OpenGL objects, if there are any
	void deallocate_resources();

	// Getters
	// Texture with the maps, a GL_TEXTURE_2D_ARRAY that compares a reference with the depths that it stores and gives the fraction
	// of them that are not nearer to the light (a sampler2DArrayShadow in GLSL); everything outside a map is at the farthest depth
	GLuint get_texture_id() const { return texture_id; }
	// Sampler that reads the depths of the texture as they are, without the comparison (a sampler2DArray in GLSL, whose result is
	// undefined while the comparison is on), to show a map
	GLuint get_depth_sampler_id() const { return depth_sampler_id; }
	// Width and height of each map, in texels, and number of maps (0 without them)
	GLuint get_size() const { return size; }
	GLuint get_layer_count() const { return layer_count; }
	// Whether the maps can be drawn (see create)
	bool get_is_complete() const { return is_complete; }
	// Memory of the maps, in bytes: 4 for each texel, since a depth of 24 bits is stored in 32
	std::size_t get_memory_size() const { return static_cast<std::size_t>(size) * size * layer_count * 4; }

private:
	// Private Attributes
	// ------------------
	GLuint fbo_id{ 0 };
	GLuint texture_id{ 0 };
	GLuint depth_sampler_id{ 0 };
	GLuint size{ 0 };
	GLuint layer_count{ 0 };
	bool   is_complete{ false };
};
