/*
 * PrimitiveMeshesTest.cpp
 * This file tests the vertex data that make_sphere_mesh and make_cylinder_mesh generate (its layout, its size, the
 * bounds of the shapes, the unit length of the normals, and that every triangle faces outward), which needs no OpenGL
 * context.
 */

#include <cmath>
#include <cstddef>

#include <glm/glm.hpp>
#include <glm/gtc/epsilon.hpp>

#include <gtest/gtest.h>

#include "core/model/Primitive_Meshes.h"

namespace
{
	constexpr std::size_t FLOATS_PER_VERTEX{ 8 }; // position, normal, texture coordinates

	glm::vec3 position_of(const Primitive_Mesh_Data& data, GLuint index)
	{
		const GLfloat* vertex = &data.vertices[index * FLOATS_PER_VERTEX];
		return { vertex[0], vertex[1], vertex[2] };
	}

	glm::vec3 normal_of(const Primitive_Mesh_Data& data, GLuint index)
	{
		const GLfloat* vertex = &data.vertices[index * FLOATS_PER_VERTEX];
		return { vertex[3], vertex[4], vertex[5] };
	}

	// Checks the layout of the data: whole vertices, whole triangles, indices in range, and normals of length 1
	void expect_well_formed(const Primitive_Mesh_Data& data)
	{
		ASSERT_EQ(data.vertices.size() % FLOATS_PER_VERTEX, 0u);
		ASSERT_EQ(data.indices.size() % 3, 0u);
		const auto vertex_count = static_cast<GLuint>(data.vertices.size() / FLOATS_PER_VERTEX);
		for (const GLuint index : data.indices) ASSERT_LT(index, vertex_count);
		for (GLuint i{ 0 }; i < vertex_count; ++i) EXPECT_NEAR(glm::length(normal_of(data, i)), 1.0f, 1e-5f) << "vertex " << i;
	}

	// Checks that each triangle that has an area faces the way its vertex normals do (counter-clockwise seen from outside)
	void expect_triangles_face_outward(const Primitive_Mesh_Data& data)
	{
		std::size_t counted{ 0 };
		for (std::size_t i{ 0 }; i < data.indices.size(); i += 3)
		{
			const glm::vec3 a    = position_of(data, data.indices[i]);
			const glm::vec3 b    = position_of(data, data.indices[i + 1]);
			const glm::vec3 c    = position_of(data, data.indices[i + 2]);
			const glm::vec3 face = glm::cross(b - a, c - a);
			if (glm::length(face) < 1e-6f) // a triangle at a pole has no area
				continue;
			const glm::vec3 normal =
				normal_of(data, data.indices[i]) + normal_of(data, data.indices[i + 1]) + normal_of(data, data.indices[i + 2]);
			EXPECT_GT(glm::dot(face, normal), 0.0f) << "triangle " << i / 3;
			++counted;
		}
		EXPECT_GT(counted, 0u);
	}
}

TEST(PrimitiveMeshesTest, GeneratesASphereOfRadiusOne)
{
	const auto data = make_sphere_mesh(8, 4);
	expect_well_formed(data);
	EXPECT_EQ(data.vertices.size() / FLOATS_PER_VERTEX, 9u * 5u); // (segments + 1) * (rings + 1)
	EXPECT_EQ(data.indices.size(), 8u * 4u * 6u);                 // two triangles for each quad
	for (GLuint i{ 0 }; i < data.vertices.size() / FLOATS_PER_VERTEX; ++i)
	{
		EXPECT_NEAR(glm::length(position_of(data, i)), 1.0f, 1e-5f);
		EXPECT_TRUE(glm::all(glm::epsilonEqual(position_of(data, i), normal_of(data, i), 1e-5f))); // the normal of a sphere is its position
	}
	expect_triangles_face_outward(data);
}

TEST(PrimitiveMeshesTest, GeneratesACylinderOfRadiusOneAndHeightTwo)
{
	const auto data = make_cylinder_mesh(8);
	expect_well_formed(data);
	// the side is 2 rings of 9 vertices and 8 quads; each cap has a centre and 9 ring vertices and 8 triangles
	EXPECT_EQ(data.vertices.size() / FLOATS_PER_VERTEX, 2u * 9u + 2u * 10u);
	EXPECT_EQ(data.indices.size(), 8u * 6u + 2u * 8u * 3u);
	for (GLuint i{ 0 }; i < data.vertices.size() / FLOATS_PER_VERTEX; ++i)
	{
		const glm::vec3 position = position_of(data, i);
		EXPECT_LE(std::abs(position.y), 1.0f);
		EXPECT_LE(glm::length(glm::vec2{ position.x, position.z }), 1.0f + 1e-5f);
	}
	expect_triangles_face_outward(data);
}

TEST(PrimitiveMeshesTest, KeepsTheMinimumNumberOfSegmentsAndRings)
{
	// fewer than 3 segments or 2 rings would not enclose a volume, so the minimum is used
	const auto sphere = make_sphere_mesh(0, 0);
	expect_well_formed(sphere);
	EXPECT_EQ(sphere.indices.size(), 3u * 2u * 6u);
	const auto cylinder = make_cylinder_mesh(1);
	expect_well_formed(cylinder);
	EXPECT_EQ(cylinder.indices.size(), 3u * 6u + 2u * 3u * 3u);
}
