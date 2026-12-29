/*
 * Material_Preview_Pass.cpp
 * This file implements the Material_Preview_Pass class, which owns the OpenGL objects of the previews of the materials: the image
 * of each preview, the framebuffer that they are drawn into, and the sphere, the lights, and the studio that they show.
 */

#include "Material_Preview_Pass.h"

#include "Light_Data.h"
#include "../model/Primitive_Meshes.h"
#include "../model/mesh/Mesh_Geometry.h"
#include "../texture/Texture.h"

#include <cstddef>

#include <glm/gtc/matrix_transform.hpp>

namespace
{
	// segments around the sphere and rings from pole to pole, enough for a smooth outline at the size of the image
	constexpr GLuint SPHERE_SEGMENTS{ 64 };
	constexpr GLuint SPHERE_RINGS{ 32 };

	// what is behind the sphere if the images of the studio could not be loaded
	constexpr GLfloat PLAIN_BACKGROUND[4]{ 0.6f, 0.6f, 0.6f, 1.0f };

	// Returns the lights of the previews: a key light from the upper left, in front of the sphere, and a weak fill light from the
	// right. Neither has a shadow map, so the shadows of the scene never reach a preview
	std::vector<Light_Data> make_lights()
	{
		Light_Data key_light{};
		key_light.position  = glm::vec4{ 0.0f, 0.0f, 0.0f, Light_Data::DIRECTIONAL_LIGHT };
		key_light.direction = glm::vec4{ 0.55f, -0.75f, -0.75f, 0.0f };
		key_light.ambient   = glm::vec4{ glm::vec3{ 0.22f }, 0.0f };
		key_light.diffuse   = glm::vec4{ glm::vec3{ 0.85f }, 0.0f };
		key_light.specular  = glm::vec4{ glm::vec3{ 0.6f }, 0.0f };

		Light_Data fill_light{};
		fill_light.position  = glm::vec4{ 0.0f, 0.0f, 0.0f, Light_Data::DIRECTIONAL_LIGHT };
		fill_light.direction = glm::vec4{ -0.9f, 0.1f, -0.5f, 0.0f };
		fill_light.ambient   = glm::vec4{ glm::vec3{ 0.06f }, 0.0f };
		fill_light.diffuse   = glm::vec4{ glm::vec3{ 0.22f }, 0.0f };
		fill_light.specular  = glm::vec4{ glm::vec3{ 0.1f }, 0.0f };
		return { key_light, fill_light };
	}

	// Returns the geometry of the sphere, from its interleaved vertices (position, normal, and texture coordinates)
	std::shared_ptr<Mesh_Geometry> make_sphere()
	{
		constexpr std::size_t     FLOATS_PER_VERTEX{ 8 };
		const Primitive_Mesh_Data mesh = make_sphere_mesh(SPHERE_SEGMENTS, SPHERE_RINGS);
		std::vector<Vertex>       vertices;
		vertices.reserve(mesh.vertices.size() / FLOATS_PER_VERTEX);
		for (std::size_t i = 0; i + FLOATS_PER_VERTEX <= mesh.vertices.size(); i += FLOATS_PER_VERTEX)
		{
			const GLfloat* data = &mesh.vertices[i];
			vertices.push_back(
				Vertex{ glm::vec3{ data[0], data[1], data[2] }, glm::vec3{ data[3], data[4], data[5] }, glm::vec2{ data[6], data[7] } });
		}
		return Mesh_Geometry::get_or_create(vertices, mesh.indices);
	}
} // namespace

// Destructor
// ----------
Material_Preview_Pass::~Material_Preview_Pass()
{
	deallocate_resources();
}

// Public Methods
// --------------
bool Material_Preview_Pass::create(const std::vector<std::string>& studio_faces)
{
	deallocate_resources();

	// the buffers with several samples for each pixel, which only the framebuffer uses
	glCreateRenderbuffers(1, &color_rbo);
	glNamedRenderbufferStorageMultisample(color_rbo, SAMPLE_COUNT, GL_RGBA8, IMAGE_SIZE, IMAGE_SIZE);
	glCreateRenderbuffers(1, &depth_rbo);
	glNamedRenderbufferStorageMultisample(depth_rbo, SAMPLE_COUNT, GL_DEPTH_COMPONENT24, IMAGE_SIZE, IMAGE_SIZE);
	glCreateFramebuffers(1, &multisampled_fbo);
	glNamedFramebufferRenderbuffer(multisampled_fbo, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, color_rbo);
	glNamedFramebufferRenderbuffer(multisampled_fbo, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth_rbo);

	// the framebuffer that receives the samples, whose attachment is the image of the preview that is drawn (see finish_image)
	glCreateFramebuffers(1, &image_fbo);

	const std::vector<std::byte> light_data = make_light_buffer_data(make_lights());
	glCreateBuffers(1, &light_ssbo);
	glNamedBufferStorage(light_ssbo, static_cast<GLsizeiptr>(light_data.size()), light_data.data(), 0);

	sphere = make_sphere();
	studio = std::make_shared<Texture>("Preview Studio", studio_faces);
	if (studio->get_texture_id() == 0)
		studio.reset();

	return glCheckNamedFramebufferStatus(multisampled_fbo, GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
}

GLuint Material_Preview_Pass::get_or_create_image(std::size_t index)
{
	if (index >= image_ids.size())
		image_ids.resize(index + 1, 0);
	GLuint& image_id = image_ids[index];
	if (image_id == 0)
	{
		glCreateTextures(GL_TEXTURE_2D, 1, &image_id);
		glTextureStorage2D(image_id, IMAGE_LEVELS, GL_RGBA8, IMAGE_SIZE, IMAGE_SIZE);
		glTextureParameteri(image_id, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
		glTextureParameteri(image_id, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTextureParameteri(image_id, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTextureParameteri(image_id, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	}
	return image_id;
}

void Material_Preview_Pass::start_image() const
{
	glBindFramebuffer(GL_FRAMEBUFFER, multisampled_fbo);
	glViewport(0, 0, IMAGE_SIZE, IMAGE_SIZE);
	const GLfloat farthest_depth{ 1.0f };
	glClearBufferfv(GL_COLOR, 0, PLAIN_BACKGROUND);
	glClearBufferfv(GL_DEPTH, 0, &farthest_depth);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
}

void Material_Preview_Pass::draw_sphere() const
{
	if (sphere)
		sphere->draw();
}

void Material_Preview_Pass::finish_image(std::size_t index)
{
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	const GLuint image_id = get_or_create_image(index);
	glNamedFramebufferTexture(image_fbo, GL_COLOR_ATTACHMENT0, image_id, 0);
	glBlitNamedFramebuffer(
		multisampled_fbo,
		image_fbo,
		0,
		0,
		IMAGE_SIZE,
		IMAGE_SIZE,
		0,
		0,
		IMAGE_SIZE,
		IMAGE_SIZE,
		GL_COLOR_BUFFER_BIT,
		GL_NEAREST);
	glGenerateTextureMipmap(image_id);
}

void Material_Preview_Pass::deallocate_resources()
{
	// only what was created is deleted, so that nothing is called without an OpenGL context if no preview was ever drawn
	if (multisampled_fbo)
		glDeleteFramebuffers(1, &multisampled_fbo);
	if (image_fbo)
		glDeleteFramebuffers(1, &image_fbo);
	if (color_rbo)
		glDeleteRenderbuffers(1, &color_rbo);
	if (depth_rbo)
		glDeleteRenderbuffers(1, &depth_rbo);
	if (light_ssbo)
		glDeleteBuffers(1, &light_ssbo);
	multisampled_fbo = image_fbo = color_rbo = depth_rbo = light_ssbo = 0;
	for (const GLuint image_id : image_ids)
		if (image_id)
			glDeleteTextures(1, &image_id);
	image_ids.clear();
	// they release their own objects
	sphere.reset();
	studio.reset();
}

// Getters
// -------
glm::mat4 Material_Preview_Pass::get_view_matrix()
{
	return glm::lookAt(glm::vec3{ 0.0f, 0.55f, 4.2f }, glm::vec3{ 0.0f }, glm::vec3{ 0.0f, 1.0f, 0.0f });
}

glm::mat4 Material_Preview_Pass::get_projection_matrix()
{
	return glm::perspective(glm::radians(30.0f), 1.0f, 0.1f, 20.0f);
}
