/*
 * Asset_Importer.h
 * This file defines the Asset_Importer class, which works out what has to be copied to import a model, a skybox, or
 * textures into an assets directory: which files, and where each one goes inside the folder that receives them. It copies
 * nothing itself (Asset_Registry::import_files does, with the rules of the registry), and it needs no OpenGL context.
 *
 * A model refers to other files: the files that Assimp opens to read it (e.g., the .mtl of an .obj or the .bin of a
 * .gltf) and the textures of its materials, which are looked for as Assimp_Model looks for them when it loads the model
 * (find_texture_file). The import keeps their paths relative to the model, so that the copy loads like the original.
 */

#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "Asset_Registry.h"

// What an import copies
struct Import_Plan
{
	std::vector<Import_File> files;      // the files to copy, each with its path inside the folder that receives them
	std::string              new_folder; // name of the folder to create for them, or empty to copy them into the chosen folder
	std::filesystem::path    main_file;  // the file that is the imported asset, relative to the new folder (empty without one)
	std::vector<std::string> warnings;   // what could not be included (e.g., a texture that the model refers to and is not found)
};

class Asset_Importer
{
public:
	// Public Constants
	// ----------------
	// how many folders above the folder of a model a file that the model refers to can be, and still be imported
	static constexpr int MAX_PARENT_LEVELS{ 3 };

	// Public Static Methods
	// ---------------------
	// Returns the file of a texture that a model refers to, as the model loader finds it: the reference after the folder of the
	// model (which ends with a separator, or is empty), or else the file name of the reference in that folder or in its
	// "Textures", "textures", or "tex" folder. Returns an empty optional if none of them exists
	static std::optional<std::string> find_texture_file(const std::string& model_directory, const std::string& reference);

	// Plans the import of a model into a new folder named after it: the model, and the files that it refers to, with their
	// paths relative to it (if a file is above the folder of the model, the new folder holds that layout from the lowest
	// folder that contains all of them). Files that are missing, embedded textures, and files more than MAX_PARENT_LEVELS
	// folders above the model are left out, with a warning for the missing ones and the far ones. Returns an empty optional
	// (and an error message) if the file is not a model that Assimp can read
	static std::optional<Import_Plan> plan_model(const std::filesystem::path& model_file, std::string& error);

	// Plans the import of a skybox: one HDR image, copied as it is, or the six images of a cubemap, copied into a new folder
	// (named after their folder) with the names posx, negx, posy, negy, posz, and negz. Returns an empty optional (and an
	// error message) for any other selection, or if the faces cannot be told apart by their names
	static std::optional<Import_Plan> plan_skybox(const std::vector<std::filesystem::path>& files, std::string& error);

	// Plans the import of one or more image files as textures, copied as they are. Returns an empty optional (and an error
	// message) if there is none or one of them is not an image
	static std::optional<Import_Plan> plan_textures(const std::vector<std::filesystem::path>& files, std::string& error);

	// Orders six images of a cubemap by their names, as right, left, top, bottom, front, and back: each name holds one of
	// the words right/left/top/bottom/front/back, posx/negx/posy/negy/posz/negz, px/nx/py/ny/pz/nz, or up/down (the short
	// ones only as a word of their own, separated by spaces, '_', '-', or '.'). Returns an empty optional (and an error
	// message) if there are not six, or a face has no image or two
	static std::optional<std::vector<std::filesystem::path>>
	order_cubemap_faces(const std::vector<std::filesystem::path>& files, std::string& error);
};
