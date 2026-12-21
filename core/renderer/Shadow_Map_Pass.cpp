/*
 * Shadow_Map_Pass.cpp
 * This file implements the Shadow_Map_Pass class, which owns the OpenGL objects of the shadow maps of the directional lights: a
 * depth texture with a layer for each light, the framebuffer that draws into one layer at a time, and the sampler that reads the
 * depths as they are.
 */

#include "Shadow_Map_Pass.h"

// Destructor
// ----------
Shadow_Map_Pass::~Shadow_Map_Pass()
{
	deallocate_resources();
}

// Public Methods
// --------------
bool Shadow_Map_Pass::create(GLuint size, GLuint layer_count)
{
	deallocate_resources(); // the storage of the texture cannot be resized
	this->size        = size;
	this->layer_count = layer_count;

	// the depth texture, with a single level, since the maps have no mipmaps
	glCreateTextures(GL_TEXTURE_2D_ARRAY, 1, &texture_id);
	glTextureStorage3D(texture_id, 1, GL_DEPTH_COMPONENT24, static_cast<GLsizei>(size), static_cast<GLsizei>(size), layer_count);

	// the lit shaders compare the depth of a point with the depths of the map: with the linear filter, OpenGL compares it with the
	// four nearest texels and blends the results, not the depths. No object that casts a shadow is outside a map, so a point there
	// is lit: the border has the farthest depth
	const GLfloat farthest_depth[4]{ 1.0f, 1.0f, 1.0f, 1.0f };
	glTextureParameteri(texture_id, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
	glTextureParameteri(texture_id, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
	glTextureParameteri(texture_id, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTextureParameteri(texture_id, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTextureParameteri(texture_id, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
	glTextureParameteri(texture_id, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
	glTextureParameterfv(texture_id, GL_TEXTURE_BORDER_COLOR, farthest_depth);

	// the sampler that reads the depths themselves (it replaces the parameters of the texture on the unit where it is bound), each
	// texel as it was drawn
	glCreateSamplers(1, &depth_sampler_id);
	glSamplerParameteri(depth_sampler_id, GL_TEXTURE_COMPARE_MODE, GL_NONE);
	glSamplerParameteri(depth_sampler_id, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glSamplerParameteri(depth_sampler_id, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glSamplerParameteri(depth_sampler_id, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glSamplerParameteri(depth_sampler_id, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

	// the framebuffer, which has no color to draw or to read; the first layer is attached so that it can be checked (bind_layer
	// attaches the layer to draw)
	glCreateFramebuffers(1, &fbo_id);
	glNamedFramebufferDrawBuffer(fbo_id, GL_NONE);
	glNamedFramebufferReadBuffer(fbo_id, GL_NONE);
	glNamedFramebufferTextureLayer(fbo_id, GL_DEPTH_ATTACHMENT, texture_id, 0, 0);
	is_complete = glCheckNamedFramebufferStatus(fbo_id, GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
	return is_complete;
}

void Shadow_Map_Pass::bind_layer(GLuint layer) const
{
	glNamedFramebufferTextureLayer(fbo_id, GL_DEPTH_ATTACHMENT, texture_id, 0, static_cast<GLint>(layer));
	glBindFramebuffer(GL_FRAMEBUFFER, fbo_id);
	glViewport(0, 0, static_cast<GLsizei>(size), static_cast<GLsizei>(size));
	const GLfloat farthest_depth{ 1.0f };
	glClearBufferfv(GL_DEPTH, 0, &farthest_depth);
}

void Shadow_Map_Pass::deallocate_resources()
{
	// only what was created is deleted, so that nothing is called without an OpenGL context if no map was ever made
	if (fbo_id)
		glDeleteFramebuffers(1, &fbo_id);
	if (texture_id)
		glDeleteTextures(1, &texture_id);
	if (depth_sampler_id)
		glDeleteSamplers(1, &depth_sampler_id);
	fbo_id = texture_id = depth_sampler_id = 0;
	size = layer_count = 0;
	is_complete        = false;
}
