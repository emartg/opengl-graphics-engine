/*
 * Light_Data.h
 * This file defines the Light_Data struct, a light as the lit shaders read it from the light buffer (see
 * resources/shaders/include/lighting.glsl), and the function that puts lights into the layout of that buffer, for the lights of
 * the scene and for those of the previews of the materials.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

#include <glm/glm.hpp>

// Data of a light in world space, laid out as the Light_Data struct of the lit shaders (std430: each vec4 takes 16 bytes)
struct Light_Data
{
	// light types, as defined in the lit shaders
	static constexpr float DIRECTIONAL_LIGHT{ 0.0f };
	static constexpr float POINT_LIGHT{ 1.0f };
	static constexpr float SPOTLIGHT{ 2.0f };

	glm::vec4 position;    // xyz: world-space position (point lights and spotlights), w: light type
	glm::vec4 direction;   // xyz: world-space direction (directional lights and spotlights), w: number of the shadow map,
						   // counted from 1, or 0 without one (directional lights)
	glm::vec4 ambient;     // rgb: ambient component
	glm::vec4 diffuse;     // rgb: diffuse component
	glm::vec4 specular;    // rgb: specular component
	glm::vec4 attenuation; // x: constant, y: linear, z: quadratic factor (point lights and spotlights)
	glm::vec4 cutoffs;     // x: inner, y: outer cut-off (spotlights)
};
static_assert(sizeof(Light_Data) == 7 * sizeof(glm::vec4), "Light_Data must match the std430 layout of the shaders");

// Returns the contents of the light buffer: the number of lights (padded to 16 bytes, the alignment of the struct array that
// follows it in the std430 layout), followed by the lights
inline std::vector<std::byte> make_light_buffer_data(std::span<const Light_Data> lights)
{
	constexpr std::size_t  LIGHTS_OFFSET{ 16 };
	const std::int32_t     light_count{ static_cast<std::int32_t>(lights.size()) };
	std::vector<std::byte> buffer_data(LIGHTS_OFFSET + lights.size_bytes());
	std::memcpy(buffer_data.data(), &light_count, sizeof(light_count));
	if (!lights.empty())
		std::memcpy(buffer_data.data() + LIGHTS_OFFSET, lights.data(), lights.size_bytes());
	return buffer_data;
}
