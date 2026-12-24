/*
 * Assimp_Model.h
 * This file defines the Assimp_Model class (a derived class of Model),
 * which is used to load and draw 3D models from files using the Assimp library.
 */

#pragma once

#include "Model.h"

#include "mesh/Mesh_Geometry.h" // defines the Vertex struct

#include <iostream>
#include <algorithm>
#include <map>
#include <memory>
#include <vector>

#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>

// Forward declaration of classes to avoid cyclic includes and allow virtual interfaces and pointers
class Shader;
class Mesh;
class Texture;
class Material;

// Forward declaration of enum to avoid cyclic includes
enum class Texture_Type;

class Assimp_Model : public Model
{
public:
	// Public Constants
	// ----------------
	// Post-processing steps of Assimp that every file is read with. The faces of a mesh are separated by their type, so that
	// each mesh holds only triangles, only lines, or only points
	static constexpr unsigned int IMPORT_FLAGS{ aiProcess_Triangulate | aiProcess_SortByPType | aiProcess_FlipUVs | aiProcess_GenNormals |
												aiProcess_PreTransformVertices }; // bake node transformations into vertices

	// Constructors
	// ------------
	// Constructor that loads a model from a file. Only the triangles of the file are loaded: its lines and points are left out
	// with a warning. A model of a file that cannot be read, or without triangles, has no meshes (get_load_error tells why)
	Assimp_Model(
		const std::string& name,
		std::string const& path,
		const glm::vec3    position     = POSITION,
		const glm::quat    rotation     = ROTATION,
		const glm::vec3    scale        = SCALE,
		const glm::vec3    forward      = FORWARD,
		const glm::vec3    mesh_forward = FORWARD);
	// Refuses a color where the constructor took one before (see Node)
	template<typename... Arguments>
	Assimp_Model(const std::string& name, std::string const& path, const glm::vec4& color, Arguments&&...) = delete;

	// Destructor
	// ----------
	~Assimp_Model() = default;

	// Public Static Methods
	// ---------------------
	// Reads the vertices and the indices of the triangles of a mesh that was imported with IMPORT_FLAGS, and joins its identical
	// vertices (it needs no OpenGL context). A triangle with an index of no vertex is left out with a warning. Returns false, and leaves
	// both empty, if no triangle is left (e.g., for a mesh of lines, which can have no normals either)
	static bool read_triangles(const aiMesh& mesh, std::vector<Vertex>& vertices, std::vector<GLuint>& indices);

	// Getters
	// -------
	// Returns why the model has nothing to draw (its file could not be read, or has no triangles), or an empty text if it has meshes.
	// It starts in lowercase and has no final period, so that it can end a message
	const std::string& get_load_error() const { return load_error; }

private:
	// Private Attributes
	// ------------------
	std::string directory;  // directory path of the model file for loading textures
	std::string file_name;  // name of the model file (without its directory), used to name its materials
	std::string load_error; // why the model has nothing to draw (empty if it has meshes)

	// materials created while loading the model, by the index of their imported material (shared by its meshes)
	std::map<unsigned int, std::shared_ptr<Material>> imported_materials;

	// Private Methods
	// ---------------
	// Loads a model with supported Assimp extensions from file and stores the resulting meshes
	// in the meshes vector
	void load_assimp_model(std::string const& path);

	// Processes a node in a recursive fashion. Processes each individual mesh located at the node
	// and repeats this process on its children nodes (if any)
	void process_node(aiNode* node, const aiScene* scene);

	// Processes a mesh and returns a shared pointer to the resulting Mesh object, or nullptr if the mesh has no triangles to draw
	std::shared_ptr<Mesh> process_mesh(aiMesh* mesh, const aiScene* scene);

	// Loads the material textures of a mesh
	std::vector<std::shared_ptr<Texture>> load_material_textures(aiMaterial* mat, aiTextureType type, Texture_Type texture_type);
};
