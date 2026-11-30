/*
 * Asset_Icons.h
 * This file defines the Asset_Icon enumeration and the Asset_Icons class, which tell which icon stands for a folder or
 * for an asset in a window that lists them, and which image file of the resources directory holds it. A light has an
 * icon for each kind (directional, point, and spot), which its descriptor says. Nothing here needs an OpenGL context:
 * an application loads the images and draws them.
 */

#pragma once

#include "Asset.h"

#include "../light/Light.h"

#include <array>
#include <optional>
#include <string>

// The icons of a window that lists folders and assets
enum class Asset_Icon
{
	FOLDER,
	MATERIAL,
	MODEL,
	SHAPE,
	SKYBOX,
	TEXTURE,
	LIGHT, // a light whose kind is not known (e.g., its descriptor cannot be read)
	DIRECTIONAL_LIGHT,
	POINT_LIGHT,
	SPOTLIGHT
};

class Asset_Icons
{
public:
	// Public Constants
	// ----------------
	// every icon, to load them all or to check their files
	static constexpr std::array<Asset_Icon, 10> ALL{ Asset_Icon::FOLDER,      Asset_Icon::MATERIAL,
													 Asset_Icon::MODEL,       Asset_Icon::SHAPE,
													 Asset_Icon::SKYBOX,      Asset_Icon::TEXTURE,
													 Asset_Icon::LIGHT,       Asset_Icon::DIRECTIONAL_LIGHT,
													 Asset_Icon::POINT_LIGHT, Asset_Icon::SPOTLIGHT };

	// Public Static Methods
	// ---------------------
	// Returns the icon of an asset of a type. The kind of light only matters for a light asset: without it (or when it is
	// undefined), the icon is the one of a light whose kind is not known. A folder is not an asset (see Asset_Icon::FOLDER)
	static Asset_Icon get_icon(Asset_Type type, std::optional<Light_Type> light_type = std::nullopt);
	// Returns the path of the image of an icon relative to the resources directory (e.g., "icons/folder.png"), for
	// Core::get_resource_path
	static std::string get_resource_path(Asset_Icon icon);
};
