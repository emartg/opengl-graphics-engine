/*
 * Asset_Importer.cpp
 * This file implements the Asset_Importer class, which works out what has to be copied to import a model, a skybox, or
 * textures into an assets directory.
 */

#include "Asset_Importer.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <set>
#include <system_error>

#include <assimp/DefaultIOSystem.h>
#include <assimp/IOSystem.hpp>
#include <assimp/Importer.hpp>
#include <assimp/material.h>
#include <assimp/scene.h>

namespace fs = std::filesystem;

namespace
{
	// the names of the faces of a cubemap folder, in the order right, left, top, bottom, front, back
	constexpr std::array<const char*, 6> FACE_NAMES{ "posx", "negx", "posy", "negy", "posz", "negz" };

	// the words that tell each face apart, in the same order: the long ones can be part of a longer word (e.g., "skyboxright"),
	// the short ones only count as a word of their own
	const std::array<std::vector<std::string>, 6> LONG_WORDS{
		{ { "right", "posx" }, { "left", "negx" }, { "top", "posy" }, { "bottom", "negy" }, { "front", "posz" }, { "back", "negz" } }
	};
	const std::array<std::vector<std::string>, 6> SHORT_WORDS{
		{ { "px" }, { "nx" }, { "py", "up" }, { "ny", "down" }, { "pz" }, { "nz" } }
	};

	// An Assimp file system that remembers the files that it opens, and the ones that it cannot open (it wraps the default one,
	// which cannot be derived from)
	class Recording_IO_System : public Assimp::IOSystem
	{
	public:
		Recording_IO_System(std::set<std::string>& opened, std::set<std::string>& missing) : opened{ opened }, missing{ missing } {}

		bool Exists(const char* file) const override { return files.Exists(file); }
		char getOsSeparator() const override { return files.getOsSeparator(); }
		void Close(Assimp::IOStream* stream) override { files.Close(stream); }
		bool ComparePaths(const char* one, const char* second) const override { return files.ComparePaths(one, second); }

		Assimp::IOStream* Open(const char* file, const char* mode) override
		{
			Assimp::IOStream* stream = files.Open(file, mode);
			if (stream != nullptr)
				opened.insert(file);
			else
				missing.insert(file);
			return stream;
		}

	private:
		Assimp::DefaultIOSystem files;
		std::set<std::string>&  opened;
		std::set<std::string>&  missing;
	};

	std::string to_lowercase(std::string text)
	{
		std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return text;
	}

	// Returns the words of a file name without its extension, in lowercase, separated by spaces, '_', '-', or '.'
	std::vector<std::string> words_of(const std::string& stem)
	{
		std::vector<std::string> words(1);
		for (const char c : to_lowercase(stem))
			if (c == ' ' || c == '_' || c == '-' || c == '.')
				words.emplace_back();
			else
				words.back() += c;
		std::erase_if(words, [](const std::string& word) { return word.empty(); });
		return words;
	}

	// Returns an absolute path without "." and ".." parts
	fs::path normalized_absolute(const fs::path& path)
	{
		std::error_code error;
		const fs::path  absolute = fs::absolute(path, error);
		return (error ? path : absolute).lexically_normal();
	}

	// Returns the number of folders that a relative path goes up before going down (the leading ".." parts)
	int count_parent_levels(const fs::path& relative)
	{
		int levels{ 0 };
		for (const fs::path& part : relative)
		{
			if (part != "..")
				break;
			++levels;
		}
		return levels;
	}

	// Returns a file with the names of the folders and files as they are on disk, from the folder given (an absolute path
	// without "." or ".."): on a file system that ignores the case of the names, a file is also found with other letter cases
	// (e.g., "Textures/" for a folder "textures"), and a copy keeps the names that the file has
	fs::path with_disk_names(const fs::path& directory, const fs::path& file)
	{
		fs::path result = directory;
		for (const fs::path& part : file.lexically_relative(directory))
		{
			if (part == "..")
			{
				result = result.parent_path();
				continue;
			}
			const std::string name = part.string();
			std::string       found;
			std::error_code   error;
			for (fs::directory_iterator it{ result, error }, end; !error && it != end; it.increment(error))
			{
				const std::string entry = it->path().filename().string();
				if (entry == name)
				{
					found = entry;
					break;
				}
				if (to_lowercase(entry) == to_lowercase(name))
					found = entry;
			}
			result /= found.empty() ? name : found;
		}
		return result;
	}

	// Returns true if every file is a regular file
	bool are_files(const std::vector<fs::path>& files, std::string& error)
	{
		for (const fs::path& file : files)
		{
			std::error_code code;
			if (!fs::is_regular_file(file, code))
			{
				error = "\"" + file.filename().string() + "\" is not a file";
				return false;
			}
		}
		return true;
	}
}

// Public Static Methods
// ---------------------
std::optional<std::string> Asset_Importer::find_texture_file(const std::string& model_directory, const std::string& reference)
{
	// the reference as written, after the folder of the model, and then only its file name, in that folder and its usual folders
	const std::size_t last_slash = reference.find_last_of("/\\");
	const std::string file_name  = last_slash == std::string::npos ? reference : reference.substr(last_slash + 1);

	for (const std::string& candidate : { model_directory + reference,
										  model_directory + file_name,
										  model_directory + "Textures/" + file_name,
										  model_directory + "textures/" + file_name,
										  model_directory + "tex/" + file_name })
	{
		std::error_code error;
		if (fs::is_regular_file(candidate, error) && std::ifstream{ candidate }.good())
			return candidate;
	}
	return std::nullopt;
}

std::optional<Import_Plan> Asset_Importer::plan_model(const fs::path& model_file, std::string& error)
{
	if (Asset_Registry::get_type_from_file(model_file) != Asset_Type::MODEL || !are_files({ model_file }, error))
	{
		if (error.empty())
			error = "\"" + model_file.filename().string() + "\" is not a model file";
		return std::nullopt;
	}

	// read the model (without processing it), remembering the files that Assimp opens for it
	std::set<std::string> opened_files, missing_files;
	Assimp::Importer      importer;
	importer.SetIOHandler(new Recording_IO_System{ opened_files, missing_files }); // the importer deletes it
	const fs::path model = normalized_absolute(model_file);
	const aiScene* scene = importer.ReadFile(model.generic_string(), 0);
	if (scene == nullptr || scene->mRootNode == nullptr)
	{
		error = "Assimp cannot read the model: " + std::string{ importer.GetErrorString() };
		return std::nullopt;
	}

	Import_Plan plan;
	plan.new_folder = model.stem().string();

	// the files that the model refers to: the ones that Assimp opened, and the textures of its materials
	std::set<fs::path> dependencies;
	for (const std::string& file : opened_files) dependencies.insert(normalized_absolute(file));

	for (const std::string& file : missing_files)
		plan.warnings.push_back(
			"A file that the model refers to was not found: \"" + fs::path{ file }.filename().string() +
			"\" (on Linux, its name must have the same upper and lower case letters)");

	const std::string     directory = model.parent_path().generic_string() + "/";
	std::set<std::string> references;
	for (unsigned int m{ 0 }; m < scene->mNumMaterials; ++m)
	{
		const aiMaterial* material = scene->mMaterials[m];
		for (int type{ aiTextureType_NONE + 1 }; type <= AI_TEXTURE_TYPE_MAX; ++type)
			for (unsigned int i{ 0 }; i < material->GetTextureCount(static_cast<aiTextureType>(type)); ++i)
			{
				aiString reference;
				if (material->GetTexture(static_cast<aiTextureType>(type), i, &reference) == aiReturn_SUCCESS)
					references.insert(reference.C_Str());
			}
	}
	for (const std::string& reference : references)
	{
		if (reference.empty() || reference.front() == '*')
			continue; // an embedded texture is inside the model file (the engine does not load it)
		if (const auto file = find_texture_file(directory, reference))
			dependencies.insert(normalized_absolute(*file));
		else
			plan.warnings.push_back("A texture that the model refers to was not found: \"" + reference + "\"");
	}
	std::set<fs::path> files_on_disk;
	for (const fs::path& file : dependencies) files_on_disk.insert(with_disk_names(model.parent_path(), file));
	dependencies = std::move(files_on_disk);
	dependencies.erase(model);

	// the layout is kept from the lowest folder that holds the model and its files, within a few folders above the model
	fs::path              base = model.parent_path();
	std::vector<fs::path> included;
	for (const fs::path& file : dependencies)
	{
		const fs::path relative = file.lexically_relative(model.parent_path());
		const int      levels   = relative.empty() ? MAX_PARENT_LEVELS + 1 : count_parent_levels(relative);
		if (levels > MAX_PARENT_LEVELS)
		{
			plan.warnings.push_back(
				"A file that the model refers to is too far from it and was not copied: \"" + file.generic_string() + "\"");
			continue;
		}
		included.push_back(file);
		fs::path candidate = model.parent_path();
		for (int level{ 0 }; level < levels; ++level) candidate = candidate.parent_path();
		if (std::distance(candidate.begin(), candidate.end()) < std::distance(base.begin(), base.end()))
			base = candidate;
	}

	plan.main_file = model.lexically_relative(base);
	plan.files.push_back({ model, plan.main_file });
	for (const fs::path& file : included) plan.files.push_back({ file, file.lexically_relative(base) });
	return plan;
}

std::optional<std::vector<fs::path>> Asset_Importer::order_cubemap_faces(const std::vector<fs::path>& files, std::string& error)
{
	if (files.size() != FACE_NAMES.size())
	{
		error = "A cubemap has six images";
		return std::nullopt;
	}

	std::vector<fs::path> faces(FACE_NAMES.size());
	for (const fs::path& file : files)
	{
		const std::string              stem  = to_lowercase(file.stem().string());
		const std::vector<std::string> words = words_of(stem);

		// a word of its own is the surest sign; otherwise, a long word inside the name
		std::set<std::size_t> matches;
		for (std::size_t face{ 0 }; face < faces.size(); ++face)
			for (const auto* list : { &LONG_WORDS[face], &SHORT_WORDS[face] })
				for (const std::string& word : *list)
					if (std::find(words.begin(), words.end(), word) != words.end())
						matches.insert(face);
		if (matches.empty())
			for (std::size_t face{ 0 }; face < faces.size(); ++face)
				for (const std::string& word : LONG_WORDS[face])
					if (stem.find(word) != std::string::npos)
						matches.insert(face);

		if (matches.size() != 1 || !faces[*matches.begin()].empty())
		{
			error = "The face of \"" + file.filename().string() +
				"\" cannot be told from its name (use right, left, top, bottom, front, and back, or posx, negx, posy, negy, posz, and "
				"negz)";
			return std::nullopt;
		}
		faces[*matches.begin()] = file;
	}
	return faces;
}

std::optional<Import_Plan> Asset_Importer::plan_skybox(const std::vector<fs::path>& files, std::string& error)
{
	if (!are_files(files, error))
		return std::nullopt;

	Import_Plan plan;
	if (files.size() == 1)
	{
		if (to_lowercase(files.front().extension().string()) != ".hdr")
		{
			error = "A skybox of one file is an .hdr image";
			return std::nullopt;
		}
		plan.main_file = files.front().filename();
		plan.files.push_back({ files.front(), plan.main_file });
		return plan;
	}

	if (files.size() != FACE_NAMES.size())
	{
		error = "Choose one .hdr image, or the six images of a cubemap";
		return std::nullopt;
	}
	for (const fs::path& file : files)
		if (Asset_Registry::get_type_from_file(file) != Asset_Type::TEXTURE)
		{
			error = "\"" + file.filename().string() + "\" is not an image of a cubemap face";
			return std::nullopt;
		}

	const auto faces = order_cubemap_faces(files, error);
	if (!faces)
		return std::nullopt;

	// the folder of the cubemap is named after the folder that the images come from
	const std::string source_folder = normalized_absolute(faces->front()).parent_path().filename().string();
	plan.new_folder                 = Asset_Registry::is_valid_name(source_folder) ? source_folder : "cubemap";
	for (std::size_t face{ 0 }; face < FACE_NAMES.size(); ++face)
		plan.files.push_back({ (*faces)[face], fs::path{ FACE_NAMES[face] + to_lowercase((*faces)[face].extension().string()) } });
	return plan;
}

std::optional<Import_Plan> Asset_Importer::plan_textures(const std::vector<fs::path>& files, std::string& error)
{
	if (files.empty())
	{
		error = "No image was chosen";
		return std::nullopt;
	}
	if (!are_files(files, error))
		return std::nullopt;

	Import_Plan plan;
	for (const fs::path& file : files)
	{
		if (Asset_Registry::get_type_from_file(file) != Asset_Type::TEXTURE)
		{
			error = "\"" + file.filename().string() + "\" is not an image that can be a texture";
			return std::nullopt;
		}
		plan.files.push_back({ file, file.filename() });
	}
	return plan;
}
