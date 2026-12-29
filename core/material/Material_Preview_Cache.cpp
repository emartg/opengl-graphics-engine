/*
 * Material_Preview_Cache.cpp
 * This file implements the Material_Preview_Cache class, which decides which previews of materials are kept, which of them have to
 * be drawn, and which one gives its place to a new one when there is no room.
 */

#include "Material_Preview_Cache.h"

#include "../shader/Shader.h"
#include "../texture/Texture.h"

// Public Static Methods
// ---------------------
Material_Preview_State Material_Preview_Cache::get_state(const Material& material, const Material_Parameters& overrides)
{
	Material_Preview_State state;
	if (const auto& shader = material.get_shader())
	{
		state.shader_id            = shader->get_id();
		state.shader_compile_count = shader->get_compile_count();
	}
	state.parameters = material.get_parameters();
	state.overrides  = material.get_allowed_overrides(overrides);
	for (const auto& [slot, texture] : material.get_textures())
		if (texture)
			state.texture_ids[slot] = texture->get_id();
	// the previews have surroundings of their own, so the skybox and a dynamic cubemap give the same image
	state.has_environment_map = material.get_environment_mode() != Environment_Mode::NONE;
	return state;
}

// Public Methods
// --------------
std::optional<std::size_t> Material_Preview_Cache::request(const std::shared_ptr<Material>& material, const Material_Parameters& overrides)
{
	if (!material || !material->get_shader())
		return std::nullopt;

	Material_Preview_State state = get_state(*material, overrides);
	++request_count;

	// the preview that is kept with that state, or else the place to take: of the previews that were not asked for in this frame,
	// the one that nobody has asked for the longest time, of the same material and of any
	constexpr std::size_t NONE{ MAX_PREVIEWS };
	std::size_t           oldest_of_material{ NONE }, oldest{ NONE };
	const auto            is_older = [this](std::size_t index, std::size_t other) {
		return other == NONE || entries[index].last_request < entries[other].last_request;
	};
	for (std::size_t i = 0; i < entries.size(); ++i)
	{
		Entry&     entry            = entries[i];
		const bool is_same_material = entry.material.lock() == material;
		if (is_same_material && entry.state == state)
		{
			entry.last_frame   = current_frame;
			entry.last_request = request_count;
			return i;
		}
		if (entry.last_frame == current_frame)
			continue;
		if (is_older(i, oldest))
			oldest = i;
		if (is_same_material && is_older(i, oldest_of_material))
			oldest_of_material = i;
	}

	std::size_t index{ oldest };
	if (oldest_of_material != NONE)
		index = oldest_of_material;
	else if (entries.size() < MAX_PREVIEWS)
	{
		index = entries.size();
		entries.emplace_back();
	}
	if (index == NONE)
		return std::nullopt; // every place was asked for in this frame
	entries[index] = Entry{ material, std::move(state), true, current_frame, request_count };
	return index;
}

std::vector<Material_Preview_Cache::Preview> Material_Preview_Cache::finish_frame()
{
	std::vector<Preview> previews;
	for (std::size_t i = 0; i < entries.size(); ++i)
	{
		Entry& entry = entries[i];
		if (!entry.is_pending)
			continue;
		const auto material = entry.material.lock();
		if (!material)
			continue; // removed since it was asked for: nobody can ask for this preview again, so its place will be taken
		// the material may have changed since it was asked for (e.g., in a window that is drawn later in the same frame), and it is
		// drawn as it is now, so that is the state to keep
		entry.state      = get_state(*material, entry.state.overrides);
		entry.is_pending = false;
		previews.push_back(Preview{ i, material, entry.state.overrides });
	}
	++current_frame;
	return previews;
}
