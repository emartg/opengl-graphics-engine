/*
 * Assimp_Model.cpp
 * This file implements the Assimp_Model class (a derived class of Model),
 * which is used to load and draw 3D models from files using the Assimp library.
 */

#include "Assimp_Model.h"

#include "mesh/Mesh.h"
#include "mesh/Vertex_Joining.h"
#include "../asset/Asset_Importer.h"
#include "../Core.h"
#include "../Node.h"
#include "../material/Material.h"
#include "../material/Material_Library.h"
#include "../shader/Shader.h"
#include "../texture/Texture.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <utility>

namespace
{
	// Textures of the texture slots of the lit shader, selected among the textures of an imported material
	struct Material_Maps
	{
		std::shared_ptr<Texture> albedo_map;
		std::shared_ptr<Texture> metallic_map;
		std::shared_ptr<Texture> opacity_map;
	};

	// Selects the albedo, metallic, and opacity maps among the textures of an imported material: first by their
	// type (the first texture of each type), and then, for the textures of unknown type, by their file names
	Material_Maps select_material_maps(const std::vector<std::shared_ptr<Texture>>& textures)
	{
		Material_Maps maps;

		// type-based selection of the known texture types
		for (const auto& texture : textures)
		{
			const Texture_Type type = texture->get_texture_type();
			if (!maps.albedo_map && (type == Texture_Type::DIFFUSE || type == Texture_Type::AMBIENT))
				maps.albedo_map = texture;
			else if (!maps.metallic_map && (type == Texture_Type::SPECULAR || type == Texture_Type::METALNESS))
				maps.metallic_map = texture;
			else if (!maps.opacity_map && type == Texture_Type::OPACITY)
				maps.opacity_map = texture;
		}

		// file name hints for the textures of unknown type, for the maps that are still missing
		for (const auto& texture : textures)
		{
			if (maps.albedo_map && maps.metallic_map && maps.opacity_map)
				break;
			if (texture->get_texture_type() != Texture_Type::UNDEFINED)
				continue;

			const std::string& name     = texture->get_name();
			const auto         contains = [&name](const char* text) {
				return name.find(text) != std::string::npos;
			};
			if (!maps.albedo_map && (contains("albedo") || contains("diffuse") || contains("basecolor") || contains("bcolor")))
				maps.albedo_map = texture;
			else if (!maps.metallic_map && (contains("specular") || contains("reflective") || contains("metal") || contains("metallic")))
				maps.metallic_map = texture;
			else if (!maps.opacity_map && (contains("opacity") || contains("alpha") || contains("transparent") || contains("transparency")))
				maps.opacity_map = texture;
		}

		return maps;
	}
}

// Constructors
// ------------
// Constructor that loads a model from a file
Assimp_Model::Assimp_Model(
	const std::string& name,
	const std::string& path,
	const glm::vec3    position,
	const glm::quat    rotation,
	const glm::vec3    scale,
	const glm::vec3    forward,
	const glm::vec3    mesh_forward) :
	Model(
		name,
		Node_Type::ASSIMP_MODEL, // set the model type to ASSIMP_MODEL
		position,
		rotation,
		scale,
		forward,
		mesh_forward)
{
	load_assimp_model(path); // load the model from the specified path
}

// Public Static Methods
// ---------------------
bool Assimp_Model::read_triangles(const aiMesh& mesh, std::vector<Vertex>& vertices, std::vector<GLuint>& indices)
{
	vertices.clear();
	indices.clear();

	// Assimp generates no normals for the lines and the points, so the normals are only read once the mesh is known to have triangles
	if (!(mesh.mPrimitiveTypes & aiPrimitiveType_TRIANGLE) || !mesh.HasPositions() || !mesh.HasNormals())
		return false;

	// process vertices
	vertices.reserve(mesh.mNumVertices);
	for (GLuint i{}; i < mesh.mNumVertices; i++)
	{
		Vertex vertex;
		// process vertex positions, normals and texture coordinates (if available)
		vertex.position = glm::vec3{ mesh.mVertices[i].x, mesh.mVertices[i].y, mesh.mVertices[i].z };
		vertex.normal   = glm::vec3{ mesh.mNormals[i].x, mesh.mNormals[i].y, mesh.mNormals[i].z };
		// if the mesh doesn't contain texture coordinates, set them to (0, 0)
		vertex.tex_coords =
			mesh.mTextureCoords[0] ? glm::vec2{ mesh.mTextureCoords[0][i].x, mesh.mTextureCoords[0][i].y } : glm::vec2{ 0.0f };

		// add the vertex to the vertices vector
		vertices.push_back(vertex);
	}

	// process indices (a face with another number of them would shift the triangles that come after it, and Assimp does not check
	// in every format that they are smaller than the number of vertices, which the joining of the vertices needs)
	indices.reserve(static_cast<std::size_t>(mesh.mNumFaces) * 3);
	for (GLuint i{}; i < mesh.mNumFaces; i++)
	{
		const aiFace& face = mesh.mFaces[i];
		if (face.mNumIndices == 3 &&
			std::ranges::all_of(face.mIndices, face.mIndices + 3, [&mesh](unsigned int index) { return index < mesh.mNumVertices; }))
			indices.insert(indices.end(), { face.mIndices[0], face.mIndices[1], face.mIndices[2] });
	}
	if (const std::size_t triangle_count = indices.size() / 3; triangle_count < mesh.mNumFaces)
		std::cerr << "[WARNING::ASSIMP_MODEL::read_triangles] Left out " << mesh.mNumFaces - triangle_count << " of the " << mesh.mNumFaces
				  << " triangles of a mesh, which have an index of no vertex" << std::endl;
	if (indices.empty())
	{ // every triangle was left out
		vertices.clear();
		return false;
	}

	// many files are read as one vertex for each corner of each face: the triangles that share a corner share its vertex
	join_identical_vertices(vertices, indices);
	return true;
}

// Private Methods
// ---------------
void Assimp_Model::load_assimp_model(std::string const& path)
{
	Assimp::Importer importer;

	// read file via Assimp (the second argument of ReadFile is a combination of post-processing options)
	const aiScene* scene = importer.ReadFile(path, IMPORT_FLAGS);

	// check for errors in the importing process
	if (!scene || scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE || !scene->mRootNode)
	{
		const std::string importer_error{ importer.GetErrorString() };
		load_error = "the file cannot be read" + (importer_error.empty() ? std::string{} : " (" + importer_error + ")");
		std::cerr << "[ERROR::ASSIMP_MODEL::load_assimp_model] "
				  << "Assimp failed to load model from:\n\t" << path << "\n\tImporter error: " << importer_error << std::endl;
		return;
	}

	// store the directory of the model file, handling both '/' and '\'
	// as separators for cross-platform compatibility
	size_t slash_fwd  = path.find_last_of('/');
	size_t slash_bwd  = path.find_last_of('\\');
	size_t last_slash = std::string::npos;

	if (slash_fwd != std::string::npos && slash_bwd != std::string::npos)
		last_slash = std::max(slash_fwd, slash_bwd);
	else
		last_slash = (slash_fwd != std::string::npos) ? slash_fwd : slash_bwd;

	if (last_slash != std::string::npos)
	{ // if a slash was found, set the directory accordingly
		// preserve the same separator as in the original path string
		char separator = path[last_slash];               // either '/' or '\'
		directory      = path.substr(0, last_slash + 1); // include the slash
	}
	else
	{
		// if no slash was found, clear the directory
		// so that textures are loaded from the current working directory
		directory.clear();
	}

	// name of the model file (without its directory), used to name the materials of the model
	file_name = std::filesystem::path(path).filename().string();

	// process the root node (recursively process all of its children)
	imported_materials.clear();
	process_node(scene->mRootNode, scene);
	imported_materials.clear(); // the meshes and the material library keep the materials

	if (meshes.empty())
	{
		load_error = "the file has no triangles to draw";
		std::cerr << "[WARNING::ASSIMP_MODEL::load_assimp_model] There are no triangles to draw in:\n\t" << path << std::endl;
	}
	else
		std::cout << "[SUCCESS::ASSIMP_MODEL::load_assimp_model] Model loaded successfully from:\n\t" << path << std::endl;
}

void Assimp_Model::process_node(aiNode* node, const aiScene* scene)
{
	// process each mesh located at the current node (the ones without triangles are left out)
	for (GLuint i{}; i < node->mNumMeshes; i++)
		if (auto mesh = process_mesh(scene->mMeshes[node->mMeshes[i]], scene))
			meshes.push_back(std::move(mesh));

	// recursively process each of the children's nodes (if any)
	for (GLuint i{}; i < node->mNumChildren; i++) process_node(node->mChildren[i], scene);
}

std::shared_ptr<Mesh> Assimp_Model::process_mesh(aiMesh* mesh, const aiScene* scene)
{
	// vector to store vertices, indices and textures
	std::vector<Vertex> vertices; // each vertex contains position, normal and texture coordinates
	std::vector<GLuint> indices;  // each index corresponds to a vertex in the vertices vector
	// each texture corresponds to a material texture of the mesh
	std::vector<std::shared_ptr<Texture>> textures;
	// material of the mesh, created from the textures of its imported material (shared by the meshes that use it)
	std::shared_ptr<Material> mesh_material;

	// process vertices and indices, and leave out a mesh of lines or points, which the engine does not draw, and one whose triangles
	// were all left out
	if (!read_triangles(*mesh, vertices, indices))
	{
		if (mesh->mPrimitiveTypes & aiPrimitiveType_TRIANGLE)
			std::cerr << "[WARNING::ASSIMP_MODEL::process_mesh] Skipped a mesh of \"" << file_name
					  << "\": none of its triangles can be drawn" << std::endl;
		else
			std::cerr << "[WARNING::ASSIMP_MODEL::process_mesh] Skipped " << mesh->mNumFaces << " line(s) or point(s) of \"" << file_name
					  << "\": only the triangles of a model are drawn" << std::endl;
		return nullptr;
	}

	// process material (load all supported types of texture maps), unless it was already processed for another mesh
	if (const auto it = imported_materials.find(mesh->mMaterialIndex); it != imported_materials.end())
	{
		mesh_material = it->second;
	}
	else if (mesh->mMaterialIndex >= 0)
	{
		// retrieve the material of the mesh
		aiMaterial* material = scene->mMaterials[mesh->mMaterialIndex];

		// lambda function to load and append textures of a specific type
		auto append = [&](aiTextureType ai_type, Texture_Type texture_type) {
			std::vector<std::shared_ptr<Texture>> maps = load_material_textures(material, ai_type, texture_type);
			textures.insert(textures.end(), maps.begin(), maps.end());
		};

		// load different types of textures and append them to the textures vector
		// (these are the most common types, more can be added if needed)
		append(aiTextureType_DIFFUSE, Texture_Type::DIFFUSE);
		append(aiTextureType_BASE_COLOR, Texture_Type::DIFFUSE);
		append(aiTextureType_SPECULAR, Texture_Type::SPECULAR);
		append(aiTextureType_NORMALS, Texture_Type::NORMAL);
		append(aiTextureType_HEIGHT, Texture_Type::HEIGHT);
		append(aiTextureType_AMBIENT, Texture_Type::AMBIENT);
		append(aiTextureType_EMISSIVE, Texture_Type::EMISSIVE);
		append(aiTextureType_LIGHTMAP, Texture_Type::LIGHTMAP);
		append(aiTextureType_DIFFUSE_ROUGHNESS, Texture_Type::ROUGHNESS);
		append(aiTextureType_METALNESS, Texture_Type::METALNESS);
		append(aiTextureType_DISPLACEMENT, Texture_Type::DISPLACEMENT);
		append(aiTextureType_OPACITY, Texture_Type::OPACITY);
		append(aiTextureType_REFLECTION, Texture_Type::REFLECTION);
		// unknown texture type (fallback)
		append(aiTextureType_UNKNOWN, Texture_Type::UNDEFINED);

		// create a material for the imported material, with its maps if it has any, and add it to the material library,
		// so that it can also be assigned to other objects. It is based on the default material, which provides the shader
		// and the parameters, but it is white and opaque, so that the color of the default material does not tint it
		const Material_Maps maps             = select_material_maps(textures);
		const auto          default_material = Core::get_instance()->get_material_library()->get(Material_Library::DEFAULT_MATERIAL);
		if (default_material)
		{
			auto new_material = std::make_shared<Material>(
				file_name + ": " + material->GetName().C_Str(),
				default_material->get_shader(),
				default_material->get_parameters(),
				default_material->get_supports_instancing());
			new_material->set_parameter(Material::COLOR_PARAMETER, glm::vec3{ 1.0f });
			new_material->set_parameter(Material::OPACITY_PARAMETER, 1.0f);
			if (maps.albedo_map)
				new_material->set_texture("albedo_map", maps.albedo_map);
			if (maps.metallic_map)
				new_material->set_texture("metallic_map", maps.metallic_map);
			if (maps.opacity_map)
				new_material->set_texture("opacity_map", maps.opacity_map);
			mesh_material = Core::get_instance()->get_material_library()->add(new_material);
		}
		imported_materials[mesh->mMaterialIndex] = mesh_material;
	}

	// return a mesh object created from the extracted mesh data
	return std::make_shared<Mesh>(vertices, indices, mesh_material);
}

std::vector<std::shared_ptr<Texture>> Assimp_Model::load_material_textures(aiMaterial* mat, aiTextureType type, Texture_Type texture_type)
{
	// vector to store the loaded textures of the specified type from the material,
	// avoiding duplicates
	std::vector<std::shared_ptr<Texture>> loaded_textures;

	GLuint texture_count = mat->GetTextureCount(type);
	std::cout << "[INFO::ASSIMP_MODEL::load_material_textures] Material has " << texture_count << " texture(s) of type "
			  << Texture::texture_type_to_string(texture_type) << std::endl;

	// iterate over all textures of the specified type in the material
	// and add them to the textures vector if they haven't been loaded before
	for (GLuint i{}; i < texture_count; i++)
	{
		aiString str;
		mat->GetTexture(type, i, &str);

		std::cout << "[INFO::ASSIMP_MODEL::load_material_textures] Raw texture path from Assimp: \"" << str.C_Str() << "\"" << std::endl;

		// check for embedded textures (those starting with '*'), which are not yet supported,
		// hence why they are not loaded and a warning is issued
		const char* path_c_string = str.C_Str();
		if (path_c_string && path_c_string[0] == '*')
		{
			// embedded texture, warn and skip loading
			std::cerr << "[WARNING::ASSIMP_MODEL::load_material_textures] "
						 "Embedded textures not supported, skipping texture:\n"
					  << path_c_string << " of type " << Texture::texture_type_to_string(texture_type) << std::endl;
			// TO DO: implement support for embedded textures in the future
			// (requires extracting the texture data from the Assimp scene and creating
			// a Texture object from it without loading from file)
			continue;
		}

		std::string texture_path = directory + str.C_Str(); // construct the full path to the texture file
		std::cout << "[INFO::ASSIMP_MODEL::load_material_textures] Full texture path: \"" << texture_path << "\"" << std::endl;

		// check if the texture file exists at the constructed path, and if not, try the other places where it is looked for (the
		// same ones that an import of the model copies from, see Asset_Importer::find_texture_file)
		const std::optional<std::string> found_path = Asset_Importer::find_texture_file(directory, str.C_Str());
		if (!found_path)
		{
			std::cerr << "[ERROR::ASSIMP_MODEL::load_material_textures] Could not locate texture: " << texture_path << std::endl;
			continue;
		}
		if (*found_path != texture_path)
		{
			std::cerr << "[WARNING::ASSIMP_MODEL::load_material_textures] Texture file not found: " << texture_path << std::endl;
			texture_path = *found_path;
			std::cout << "[INFO::ASSIMP_MODEL::load_material_textures] Found texture at: " << texture_path << std::endl;
		}

		// check if the texture was loaded before by comparing the file paths
		// of the previously loaded textures with the current one, and if so,
		// skip loading and reuse the existing texture
		bool skip = false;
		for (const auto& cached_texture : textures)
		{
			if (cached_texture->get_texture_path() == texture_path)
			{ // if a texture with the same file path was loaded before, reuse it and break out of the loop
				loaded_textures.push_back(cached_texture);
				skip = true;
				break;
			}
		}

		// if the texture hasn't been loaded already, load it from file and add it to both
		// the textures vector (cache for the current mesh) and
		// the loaded textures vector (to be returned to the caller)
		if (!skip)
		{
			auto texture = std::make_shared<Texture>(str.C_Str(), texture_path, texture_type);
			textures.push_back(texture);
			loaded_textures.push_back(texture);
		}
	}

	return loaded_textures;
}
