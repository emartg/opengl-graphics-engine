/*
 * Asset_Icon_Images.h
 * This file defines the Asset_Icon_Images class, which draws the icons of the assets and folders (see Asset_Icons) with
 * their images of the resources directory, for the windows of the App that show them.
 */

#pragma once

#include "core/asset/Asset_Icons.h"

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

private:
	// Private Attributes
	// ------------------
	// the images of the icons: they hold OpenGL textures, and are released with the GUI, while the OpenGL context exists
	std::map<Asset_Icon, std::shared_ptr<Texture>> textures;
};
