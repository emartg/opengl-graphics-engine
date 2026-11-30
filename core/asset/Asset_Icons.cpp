/*
 * Asset_Icons.cpp
 * This file implements the Asset_Icons class, which tells which icon stands for a folder or for an asset in a window
 * that lists them, and which image file of the resources directory holds it.
 */

#include "Asset_Icons.h"

// Public Static Methods
// ---------------------
Asset_Icon Asset_Icons::get_icon(Asset_Type type, std::optional<Light_Type> light_type)
{
	switch (type)
	{
		case Asset_Type::MATERIAL: return Asset_Icon::MATERIAL;
		case Asset_Type::MODEL: return Asset_Icon::MODEL;
		case Asset_Type::SHAPE: return Asset_Icon::SHAPE;
		case Asset_Type::SKYBOX: return Asset_Icon::SKYBOX;
		case Asset_Type::TEXTURE: return Asset_Icon::TEXTURE;
		case Asset_Type::LIGHT: break;
	}
	switch (light_type.value_or(Light_Type::UNDEFINED))
	{
		case Light_Type::DIRECTIONAL_LIGHT: return Asset_Icon::DIRECTIONAL_LIGHT;
		case Light_Type::POINT_LIGHT: return Asset_Icon::POINT_LIGHT;
		case Light_Type::SPOTLIGHT: return Asset_Icon::SPOTLIGHT;
		default: return Asset_Icon::LIGHT;
	}
}

std::string Asset_Icons::get_resource_path(Asset_Icon icon)
{
	const char* name{ "light" };
	switch (icon)
	{
		case Asset_Icon::FOLDER: name = "folder"; break;
		case Asset_Icon::MATERIAL: name = "material"; break;
		case Asset_Icon::MODEL: name = "model"; break;
		case Asset_Icon::SHAPE: name = "shape"; break;
		case Asset_Icon::SKYBOX: name = "skybox"; break;
		case Asset_Icon::TEXTURE: name = "texture"; break;
		case Asset_Icon::LIGHT: name = "light"; break;
		case Asset_Icon::DIRECTIONAL_LIGHT: name = "directional_light"; break;
		case Asset_Icon::POINT_LIGHT: name = "point_light"; break;
		case Asset_Icon::SPOTLIGHT: name = "spotlight"; break;
	}
	return std::string{ "icons/" } + name + ".png";
}
