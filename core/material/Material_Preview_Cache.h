/*
 * Material_Preview_Cache.h
 * This file defines the Material_Preview_Cache class, which decides which previews of materials are kept (an image of each
 * material on a sphere, see Renderer::get_material_preview), which of them have to be drawn, and which one gives its place to a
 * new one when there is no room, and the Material_Preview_State struct, what the image of a preview depends on. It knows
 * nothing of the images themselves, which belong to the Material_Preview_Pass, so it needs no OpenGL context.
 *
 * A material does not tell when it changes: it is edited in place, and reloading it from its file replaces it whole. So the
 * state that a preview was drawn with is kept, and compared with the one of the material each time that the preview is asked for.
 */

#pragma once

#include "Material.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// Everything that changes the image of a preview: two equal states give the same image
struct Material_Preview_State
{
	std::uint32_t                        shader_id{ 0 };            // identifier of the shader (see Node::get_id)
	std::uint32_t                        shader_compile_count{ 0 }; // changes when the shader is reloaded (see Shader::get_compile_count)
	Material_Parameters                  parameters;                // those of the material
	Material_Parameters                  overrides;                 // those of an object, only the ones that the material allows
	std::map<std::string, std::uint32_t> texture_ids;               // identifier of the texture of each slot (see Node::get_id)
	bool                                 has_environment_map{ false }; // whether the material samples an environment map

	// Operator overloads
	// ------------------
	bool operator==(const Material_Preview_State&) const = default; // equality operator
};

class Material_Preview_Cache
{
public:
	// Public Constants
	// ----------------
	// largest number of previews that are kept
	static constexpr std::size_t MAX_PREVIEWS{ 64 };

	// Public Types
	// ------------
	// A preview that has to be drawn: its place, the material, and the overrides (only the ones that the material allows)
	struct Preview
	{
		std::size_t               index{ 0 };
		std::shared_ptr<Material> material;
		Material_Parameters       overrides;
	};

	// Public Static Methods
	// ---------------------
	// Returns the state of a material as it is now, drawn with the given overrides of an object
	static Material_Preview_State get_state(const Material& material, const Material_Parameters& overrides = {});

	// Public Methods
	// --------------
	// Asks for the preview of a material, drawn with the given overrides of an object, and returns its place, from 0 to
	// MAX_PREVIEWS - 1, which stays the same while the preview is asked for in every frame and nothing changes. A preview that is
	// not kept, or whose state has changed, is drawn at the end of the frame (see finish_frame). It takes, in this order: the place
	// of an earlier preview of the same material (so that a value that is being dragged does not fill the cache), a new place, or
	// the place of the preview that nobody has asked for the longest time. A place that was asked for in this frame is never
	// taken, so nothing is returned when all of them were. Nothing is returned for a material without a shader either
	std::optional<std::size_t> request(const std::shared_ptr<Material>& material, const Material_Parameters& overrides = {});

	// Ends the frame, and returns the previews that were asked for and have to be drawn now
	std::vector<Preview> finish_frame();

	// Forgets every preview
	void clear() { entries.clear(); }

	// Getters
	// number of previews that are kept
	std::size_t get_preview_count() const { return entries.size(); }

private:
	// Private Types
	// -------------
	// A preview that is kept, in its place
	struct Entry
	{
		std::weak_ptr<Material> material;           // the cache does not keep a material alive
		Material_Preview_State  state;              // what it was drawn with (or is going to be drawn with)
		bool                    is_pending{ true }; // whether it has to be drawn at the end of the frame
		std::uint64_t           last_frame{ 0 };    // frame in which it was asked for the last time
		std::uint64_t           last_request{ 0 };  // number of that request, which tells the order within a frame
	};

	// Private Attributes
	// ------------------
	std::vector<Entry> entries;            // the previews, by place
	std::uint64_t      current_frame{ 1 }; // number of the current frame
	std::uint64_t      request_count{ 0 }; // number of requests so far
};
