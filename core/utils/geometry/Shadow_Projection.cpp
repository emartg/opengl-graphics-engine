/*
 * Shadow_Projection.cpp
 * This file implements the Shadow_Projection class, the box in which the shadow map of a directional light is drawn: an
 * orthographic projection along the direction of the light, fitted to the objects that cast shadows.
 */

#include "Shadow_Projection.h"

#include <algorithm>
#include <cmath>

#include <glm/gtc/matrix_transform.hpp>

// Public Static Methods
// ---------------------
std::optional<Shadow_Projection> Shadow_Projection::fit(const glm::vec3& direction, std::span<const Bounding_Box> casters, GLuint map_size)
{
	const GLfloat length = glm::length(direction);
	if (!std::isfinite(length) || length <= 0.0f || map_size < MIN_MAP_SIZE)
		return std::nullopt;

	// the view of the light, which looks along its direction from the origin (a directional light has no position). The axis that
	// tells which way is up is the one that is farthest from the direction, so that every direction has one, straight down included
	const glm::vec3 forward = direction / length;
	const glm::vec3 size    = glm::abs(forward);
	glm::vec3       up{ 0.0f };
	up[size.x <= size.y && size.x <= size.z ? 0 : size.y <= size.z ? 1 : 2] = 1.0f;

	const glm::mat4 view = glm::lookAt(glm::vec3{ 0.0f }, forward, up);

	// the box of the casters in the view of the light, which looks down its -z axis
	Bounding_Box bounds;
	for (const auto& caster : casters) bounds.expand(caster.transformed(view));
	if (!bounds.is_valid())
		return std::nullopt;
	const glm::vec3 extents = bounds.get_size();
	const GLfloat   extent  = std::max(extents.x, extents.y);
	if (!std::isfinite(extent) || !std::isfinite(extents.z) || extent <= 0.0f)
		return std::nullopt;

	// the side of the box: what the casters need, with a texel on each side for the step below, rounded up to the next size of the
	// series, so that a caster that moves a little does not change it (the small tolerance keeps the rounding errors of the
	// logarithm from choosing the next size for the same scene in another unit)
	const double texels   = static_cast<double>(map_size);
	const double needed   = extent * texels / (texels - 2.0);
	const double exponent = std::ceil(std::log10(needed) * SIZES_PER_POWER_OF_TEN - 1e-5) / SIZES_PER_POWER_OF_TEN;
	const double side     = std::pow(10.0, exponent);
	const double texel    = side / texels;

	// the corner of the box, centered on the casters and moved back to a whole number of texels from the origin, so that a point
	// that does not move keeps its place within its texel when the box moves
	const glm::dvec3 center = bounds.get_center();
	const double     left   = std::floor((center.x - side / 2.0) / texel) * texel;
	const double     bottom = std::floor((center.y - side / 2.0) / texel) * texel;

	// the depths of the nearest and the farthest caster, with a texel on each side (a flat caster that faces the light has none)
	const double near_depth = -static_cast<double>(bounds.get_max().z) - texel;
	const double far_depth  = -static_cast<double>(bounds.get_min().z) + texel;

	Shadow_Projection projection;
	projection.matrix     = glm::mat4{ glm::ortho(left, left + side, bottom, bottom + side, near_depth, far_depth) * glm::dmat4{ view } };
	projection.side       = static_cast<GLfloat>(side);
	projection.depth      = static_cast<GLfloat>(far_depth - near_depth);
	projection.texel_size = static_cast<GLfloat>(texel);
	return projection;
}
