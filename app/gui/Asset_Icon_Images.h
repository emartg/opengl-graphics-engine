/*
 * Asset_Icon_Images.h
 * This file defines the Asset_Icon_Images class, which draws the icons of the assets and folders (see Asset_Icons) with
 * their images of the resources directory, and the previews of the materials, for the windows of the App that show them.
 */

#pragma once

#include "core/asset/Asset_Icons.h"
#include "core/material/Material.h"

#include <map>
#include <memory>

#include <imgui.h>

class Texture;

class Asset_Icon_Images
{
public:
	// Public Methods
	// --------------
	// Draws an icon as a square of the given size, with its top left corner at the given position of a draw list. Its image is
	// loaded the first time that it is drawn, and nothing is drawn if it cannot be loaded
	void draw(ImDrawList* draw_list, Asset_Icon icon, const ImVec2& position, float size);
	// Draws a material in the same way: its preview (see Renderer::get_material_preview), with the given overrides of an object, or
	// the icon of the materials if there is no preview (e.g., without a material). To be called in every frame that shows it, and
	// only while it is in view, since a preview that is asked for is drawn again whenever something of it changes
	void draw_material(
		ImDrawList*                      draw_list,
		const std::shared_ptr<Material>& material,
		const Material_Parameters&       overrides,
		const ImVec2&                    position,
		float                            size);

private:
	// Private Attributes
	// ------------------
	// the images of the icons: they hold OpenGL textures, and are released with the GUI, while the OpenGL context exists
	std::map<Asset_Icon, std::shared_ptr<Texture>> textures;
};
