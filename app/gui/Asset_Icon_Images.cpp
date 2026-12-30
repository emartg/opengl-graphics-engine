/*
 * Asset_Icon_Images.cpp
 * This file implements the Asset_Icon_Images class, which draws the icons of the assets and folders (see Asset_Icons) with
 * their images of the resources directory, and the previews of the materials, for the windows of the App that show them.
 */

#include "Asset_Icon_Images.h"

#include "core/Core.h"
#include "core/renderer/Renderer.h"
#include "core/texture/Texture.h"

#include <string>

// Public Methods
// --------------
void Asset_Icon_Images::draw(ImDrawList* draw_list, Asset_Icon icon, const ImVec2& position, float size)
{
	auto texture = textures.find(icon);
	if (texture == textures.end())
	{ // loaded once, even if it cannot be (the Texture says why)
		const std::string file{ Core::get_instance()->get_resource_path(Asset_Icons::get_resource_path(icon)) };
		texture = textures.emplace(icon, std::make_shared<Texture>("Asset Icon", file, Texture_Type::UNDEFINED)).first;
	}
	if (texture->second->get_texture_id() != 0)
		draw_list->AddImage(
			static_cast<ImTextureID>(texture->second->get_texture_id()),
			position,
			ImVec2{ position.x + size, position.y + size });
}

void Asset_Icon_Images::draw_material(
	ImDrawList*                      draw_list,
	const std::shared_ptr<Material>& material,
	const Material_Parameters&       overrides,
	const ImVec2&                    position,
	float                            size)
{
	const GLuint preview = Core::get_instance()->get_renderer()->get_material_preview(material, overrides);
	if (preview == 0)
	{
		draw(draw_list, Asset_Icon::MATERIAL, position, size);
		return;
	}
	// the first row of the image is the one at the bottom
	draw_list->AddImage(
		static_cast<ImTextureID>(preview),
		position,
		ImVec2{ position.x + size, position.y + size },
		ImVec2{ 0.0f, 1.0f },
		ImVec2{ 1.0f, 0.0f });
}
