/*
 * AssimpModelTest.cpp
 * This file contains the unit tests of the Assimp_Model class that do not require an OpenGL context: which faces of a
 * file are read (only its triangles), with files written by the tests that have lines and points, alone or together
 * with triangles, and with the sample models of the engine, that joining their identical vertices keeps every corner, and
 * that a model with nothing to draw tells why.
 * A model that has triangles uploads them to the GPU when it is loaded, so here its file is read with the same steps, and
 * only a file with nothing to draw is loaded as a model.
 */

#include <array>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "core/model/Assimp_Model.h"

namespace fs = std::filesystem;

namespace
{
	// Vertices of the files: the corners of a square, and a point far away from it, which only the lines and the points use
	const std::string VERTICES{ "v 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\nv 5 5 5\n" };

	// What is read of a file: the corners of its triangles (three for each one), how many vertices Assimp gives and how many are
	// left once the identical ones are joined, and how many of its meshes have no triangles
	struct Triangles
	{
		std::vector<Vertex> corners;
		std::size_t         vertex_count_of_assimp{ 0 };
		std::size_t         vertex_count{ 0 };
		std::size_t         skipped_meshes{ 0 };
		bool                is_loaded{ false };
	};

	// Returns whether a vertex has the values that Assimp gives for a corner of a triangle, bit by bit
	bool has_values_of(const Vertex& vertex, const aiMesh& mesh, unsigned int index)
	{
		const auto* tex_coords = mesh.mTextureCoords[0];
		return std::memcmp(&vertex.position, &mesh.mVertices[index], sizeof(glm::vec3)) == 0 &&
			std::memcmp(&vertex.normal, &mesh.mNormals[index], sizeof(glm::vec3)) == 0 &&
			(tex_coords ? std::memcmp(&vertex.tex_coords, &tex_coords[index], sizeof(glm::vec2)) == 0
						: vertex.tex_coords == glm::vec2{ 0.0f });
	}

	// Reads the triangles of a file as Assimp_Model does, without uploading them, and checks their corners
	Triangles read_file(const fs::path& file)
	{
		Triangles        triangles;
		Assimp::Importer importer;
		const aiScene*   scene = importer.ReadFile(file.string(), Assimp_Model::IMPORT_FLAGS);
		if (!scene)
			return triangles;
		triangles.is_loaded = true;
		for (unsigned int i{}; i < scene->mNumMeshes; ++i)
		{
			std::vector<Vertex> vertices;
			std::vector<GLuint> indices;
			if (!Assimp_Model::read_triangles(*scene->mMeshes[i], vertices, indices))
			{
				EXPECT_TRUE(vertices.empty() && indices.empty());
				++triangles.skipped_meshes;
				continue;
			}
			const aiMesh& mesh{ *scene->mMeshes[i] };
			triangles.vertex_count_of_assimp += mesh.mNumVertices;
			triangles.vertex_count += vertices.size();
			EXPECT_EQ(indices.size(), std::size_t{ mesh.mNumFaces } * 3);
			std::size_t different_corners{ 0 };
			for (std::size_t corner{}; corner < indices.size(); ++corner)
				different_corners += !has_values_of(vertices.at(indices[corner]), mesh, mesh.mFaces[corner / 3].mIndices[corner % 3]);
			EXPECT_EQ(different_corners, 0u) << file;
			for (const GLuint index : indices) triangles.corners.push_back(vertices.at(index));
		}
		return triangles;
	}

	// A test with a folder of its own for the files that it writes
	class AssimpModelTest : public ::testing::Test
	{
	protected:
		void SetUp() override
		{
			folder = fs::temp_directory_path() /
				("assimp_model_test_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
			fs::create_directories(folder);
		}

		void TearDown() override { fs::remove_all(folder); }

		// Writes an .obj with the vertices above and the given faces, and returns its path
		fs::path write_obj(const std::string& faces) const
		{
			const fs::path file{ folder / "model.obj" };
			std::ofstream{ file, std::ios::binary } << VERTICES << faces;
			return file;
		}

		fs::path folder;
	};

	// Checks that the triangles are the two of the square, facing the viewer, in the order of the file
	void expect_square(const Triangles& triangles)
	{
		const std::vector<glm::vec3> positions{ { 0, 0, 0 }, { 1, 0, 0 }, { 1, 1, 0 }, { 0, 0, 0 }, { 1, 1, 0 }, { 0, 1, 0 } };
		ASSERT_EQ(triangles.corners.size(), positions.size());
		for (std::size_t i{}; i < positions.size(); ++i)
		{
			EXPECT_EQ(triangles.corners[i].position, positions[i]) << "corner " << i;
			EXPECT_EQ(triangles.corners[i].normal, (glm::vec3{ 0.0f, 0.0f, 1.0f })) << "corner " << i;
		}
		// the four corners of the square, joined: no vertex is left of the lines and the points, which would enlarge the bounding box
		EXPECT_EQ(triangles.vertex_count, 4u);
	}

	// Fills a mesh with three vertices and the given triangles, as Assimp does (the mesh releases the memory)
	void fill_mesh(aiMesh& mesh, const std::vector<std::array<unsigned int, 3>>& triangles)
	{
		mesh.mPrimitiveTypes = aiPrimitiveType_TRIANGLE;
		mesh.mNumVertices    = 3;
		mesh.mVertices       = new aiVector3D[3]{ { 0, 0, 0 }, { 1, 0, 0 }, { 0, 1, 0 } };
		mesh.mNormals        = new aiVector3D[3]{ { 0, 0, 1 }, { 0, 0, 1 }, { 0, 0, 1 } };
		mesh.mNumFaces       = static_cast<unsigned int>(triangles.size());
		mesh.mFaces          = new aiFace[triangles.size()];
		for (std::size_t i{}; i < triangles.size(); ++i)
		{
			mesh.mFaces[i].mNumIndices = 3;
			mesh.mFaces[i].mIndices    = new unsigned int[3]{ triangles[i][0], triangles[i][1], triangles[i][2] };
		}
	}
}

TEST_F(AssimpModelTest, LoadsAModelWithoutMeshesFromAFileOfLines)
{
	const Assimp_Model model{ "Lines", write_obj("l 1 2 3 4 5\n").string() };
	EXPECT_TRUE(model.get_meshes().empty());
	EXPECT_EQ(model.get_load_error(), "the file has no triangles to draw");
	EXPECT_FALSE(model.get_local_bounding_box().is_valid());
}

TEST_F(AssimpModelTest, LoadsAModelWithoutMeshesFromAFileOfPoints)
{
	const Assimp_Model model{ "Points", write_obj("p 1 2 3 4 5\n").string() };
	EXPECT_TRUE(model.get_meshes().empty());
}

TEST_F(AssimpModelTest, TellsWhyAFileCannotBeRead)
{
	// a file that does not exist, and one that is not what its extension says: the reason that Assimp gives is part of the text
	const Assimp_Model missing_model{ "Missing", (folder / "missing.obj").string() };
	EXPECT_TRUE(missing_model.get_meshes().empty());
	EXPECT_TRUE(missing_model.get_load_error().starts_with("the file cannot be read (")) << missing_model.get_load_error();
	EXPECT_TRUE(missing_model.get_load_error().contains("missing.obj")) << missing_model.get_load_error();

	const fs::path file{ folder / "broken.gltf" };
	std::ofstream{ file, std::ios::binary } << "{ this is not a model";
	const Assimp_Model broken_model{ "Broken", file.string() };
	EXPECT_TRUE(broken_model.get_meshes().empty());
	EXPECT_TRUE(broken_model.get_load_error().starts_with("the file cannot be read (")) << broken_model.get_load_error();
}

TEST_F(AssimpModelTest, LoadsAModelWithoutMeshesFromLinesWithNormals)
{
	// Assimp reads the normals of the lines of a .gltf, so nothing but their type tells them from triangles
	const fs::path file{ folder / "lines.gltf" };
	std::ofstream{ folder / "lines.bin", std::ios::binary } << std::string(4 * 12 * 2, '\0')
															<< std::string{ "\0\0\1\0\1\0\2\0\2\0\3\0", 12 };
	std::ofstream{ file, std::ios::binary }
		<< R"({ "asset": { "version": "2.0" }, "scene": 0, "scenes": [ { "nodes": [ 0 ] } ], "nodes": [ { "mesh": 0 } ],
		"meshes": [ { "primitives": [ { "attributes": { "POSITION": 0, "NORMAL": 1 }, "indices": 2, "mode": 1 } ] } ],
		"buffers": [ { "byteLength": 108, "uri": "lines.bin" } ],
		"bufferViews": [ { "buffer": 0, "byteOffset": 0, "byteLength": 48 }, { "buffer": 0, "byteOffset": 48, "byteLength": 48 },
			{ "buffer": 0, "byteOffset": 96, "byteLength": 12 } ],
		"accessors": [ { "bufferView": 0, "componentType": 5126, "count": 4, "type": "VEC3", "min": [ 0, 0, 0 ], "max": [ 0, 0, 0 ] },
			{ "bufferView": 1, "componentType": 5126, "count": 4, "type": "VEC3" },
			{ "bufferView": 2, "componentType": 5123, "count": 6, "type": "SCALAR" } ] })";

	const Triangles triangles{ read_file(file) };
	ASSERT_TRUE(triangles.is_loaded);
	EXPECT_EQ(triangles.skipped_meshes, 1u);
	const Assimp_Model model{ "Lines", file.string() };
	EXPECT_TRUE(model.get_meshes().empty());
}

TEST_F(AssimpModelTest, ReadsTheTrianglesOfAFileThatAlsoHasLines)
{
	const Triangles triangles{ read_file(write_obj("o Square\nf 1 2 3\nf 1 3 4\no Edges\nl 1 2 3 4 5\n")) };
	expect_square(triangles);
	EXPECT_EQ(triangles.skipped_meshes, 1u);
}

TEST_F(AssimpModelTest, ReadsTheTrianglesOfAnObjectMixedWithLinesAndPoints)
{
	const Triangles triangles{ read_file(write_obj("o All\np 5\nf 1 2 3\nl 1 5\nf 1 3 4\n")) };
	expect_square(triangles);
	EXPECT_EQ(triangles.skipped_meshes, 2u);
}

TEST_F(AssimpModelTest, ReadsAPolygonAsTriangles)
{
	const Triangles triangles{ read_file(write_obj("o Square\nf 1 2 3 4\nl 1 5\n")) };
	EXPECT_EQ(triangles.corners.size(), 6u);
	EXPECT_EQ(triangles.skipped_meshes, 1u);
}

TEST_F(AssimpModelTest, ReadsEveryMeshOfTheSampleModels)
{
	std::size_t file_count{ 0 };
	for (const auto& entry : fs::recursive_directory_iterator{ fs::path{ ENGINE_UNIT_TESTS_ASSETS_DIR } / "models" })
	{
		const fs::path extension{ entry.path().extension() };
		if (extension != ".obj" && extension != ".gltf" && extension != ".fbx")
			continue;
		const Triangles triangles{ read_file(entry.path()) };
		EXPECT_FALSE(triangles.corners.empty()) << entry.path();
		EXPECT_EQ(triangles.corners.size() % 3, 0u) << entry.path();
		EXPECT_EQ(triangles.skipped_meshes, 0u) << entry.path();
		++file_count;
	}
	EXPECT_GT(file_count, 0u);
}

TEST_F(AssimpModelTest, JoinsTheVerticesOfAModelThatIsReadCornerByCorner)
{
	// Assimp gives a vertex for each corner of each face of this file, and about four faces meet at each of its points
	const Triangles triangles{ read_file(fs::path{ ENGINE_UNIT_TESTS_ASSETS_DIR } / "models" / "obj/teapot/Teapot.obj") };
	ASSERT_TRUE(triangles.is_loaded);
	EXPECT_LT(triangles.vertex_count, triangles.vertex_count_of_assimp / 3);
}

TEST(AssimpMeshTest, LeavesOutATriangleWithAnIndexOfNoVertex)
{
	// a mesh as a broken file gives it: the second triangle has an index that is one more than the last
	aiMesh mesh;
	fill_mesh(mesh, { { 0, 1, 2 }, { 0, 1, 3 }, { 2, 1, 0 } });

	std::vector<Vertex> vertices;
	std::vector<GLuint> indices;
	EXPECT_TRUE(Assimp_Model::read_triangles(mesh, vertices, indices));
	EXPECT_EQ(indices, (std::vector<GLuint>{ 0, 1, 2, 2, 1, 0 }));
	EXPECT_EQ(vertices.size(), 3u);
}

TEST(AssimpMeshTest, HasNoTrianglesWhenEveryOneHasAnIndexOfNoVertex)
{
	aiMesh mesh;
	fill_mesh(mesh, { { 0, 1, 3 }, { 4, 1, 0 } });

	std::vector<Vertex> vertices;
	std::vector<GLuint> indices;
	EXPECT_FALSE(Assimp_Model::read_triangles(mesh, vertices, indices));
	EXPECT_TRUE(vertices.empty() && indices.empty());
}
