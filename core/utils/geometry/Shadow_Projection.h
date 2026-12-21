/*
 * Shadow_Projection.h
 * This file defines the Shadow_Projection class, the box in which the shadow map of a directional light is drawn: an
 * orthographic projection along the direction of the light, fitted to the objects that cast shadows.
 *
 * The box is fitted to the casters and not to what the camera sees: no shadow can fall beside the casters, so a point
 * outside the box is lit, and the same map serves every view of the scene (the camera and the environment maps). Its
 * sides are equal, so that a texel is square, and it changes as little as possible when a caster moves, so that the
 * edges of the other shadows do not crawl: its side takes one of a series of sizes, and it moves by whole texels.
 *
 * It needs no OpenGL context, so it is unit tested.
 */

#pragma once

#include <optional>
#include <span>

#include <glad/glad.h> // holds all OpenGL type declarations
#include <glm/glm.hpp>

#include "Bounding_Box.h"

class Shadow_Projection
{
public:
	// Public Constants
	// ----------------
	// number of sizes that the side of the box can take from one power of ten to the next: the side that the casters need is
	// rounded up to the next size, at most 12.3% larger. The sizes are the same in every power of ten, so a scene in metres and
	// the same scene in centimetres have the same map
	static constexpr int SIZES_PER_POWER_OF_TEN{ 20 };
	// smallest width and height of a shadow map, in texels
	static constexpr GLuint MIN_MAP_SIZE{ 16 };

	// Public Static Methods
	// ---------------------
	// Returns the projection of a square map of map_size x map_size texels for a light that shines in the given direction (in world
	// space, of any length), fitted to the bounding boxes of the casters (in world space; the invalid ones are ignored), or nothing
	// if there is no map to draw: no caster, casters without an area seen from the light, a direction or a box that is not finite, a
	// direction of length 0, or a map smaller than MIN_MAP_SIZE
	static std::optional<Shadow_Projection> fit(const glm::vec3& direction, std::span<const Bounding_Box> casters, GLuint map_size);

	// Getters
	// Matrix from world space to the clip space of the map: the x and the y of a point of the box are its place in the map, and its z
	// is its depth along the light, from -1 (just before the nearest caster to the light) to 1 (just after the farthest one)
	const glm::mat4& get_matrix() const { return matrix; }
	// Side of the box, across the direction of the light, in world units
	GLfloat get_side() const { return side; }
	// Length of the box along the direction of the light, in world units
	GLfloat get_depth() const { return depth; }
	// Side of a texel of the map, in world units
	GLfloat get_texel_size() const { return texel_size; }

private:
	// Constructors
	// ------------
	Shadow_Projection() = default; // made by fit

	// Private Attributes
	// ------------------
	glm::mat4 matrix{ 1.0f };
	GLfloat   side{ 0.0f };
	GLfloat   depth{ 0.0f };
	GLfloat   texel_size{ 0.0f };
};
