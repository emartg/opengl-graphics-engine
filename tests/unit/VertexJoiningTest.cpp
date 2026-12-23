/*
 * VertexJoiningTest.cpp
 * This file contains the unit tests of the function that joins the identical vertices of a mesh (Vertex_Joining.h): what is
 * joined, what is not (any difference of a single bit), and that every corner of every triangle keeps its values.
 */

#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <limits>
#include <random>
#include <set>
#include <vector>

#include <gtest/gtest.h>

#include "core/model/mesh/Vertex_Joining.h"

namespace
{
	using Vertex_Bits = std::array<std::uint32_t, 8>;

	Vertex_Bits bits_of(const Vertex& vertex)
	{
		Vertex_Bits bits;
		std::memcpy(bits.data(), &vertex, sizeof(Vertex));
		return bits;
	}

	Vertex vertex_of(const Vertex_Bits& bits)
	{
		Vertex vertex;
		std::memcpy(&vertex, bits.data(), sizeof(Vertex));
		return vertex;
	}

	// Returns the bits of the vertex of each corner of the triangles, which the joining must not change
	std::vector<Vertex_Bits> corners_of(const std::vector<Vertex>& vertices, const std::vector<GLuint>& indices)
	{
		std::vector<Vertex_Bits> corners;
		for (const GLuint index : indices) corners.push_back(bits_of(vertices.at(index)));
		return corners;
	}

	Vertex make_vertex(float x, float y)
	{
		return { { x, y, 0.0f }, { 0.0f, 0.0f, 1.0f }, { x, y } };
	}
}

TEST(VertexJoiningTest, JoinsTheTwoCornersThatTheTrianglesOfASquareShare)
{
	const Vertex        a{ make_vertex(0, 0) }, b{ make_vertex(1, 0) }, c{ make_vertex(1, 1) }, d{ make_vertex(0, 1) };
	std::vector<Vertex> vertices{ a, b, c, a, c, d };
	std::vector<GLuint> indices{ 0, 1, 2, 3, 4, 5 };
	join_identical_vertices(vertices, indices);

	EXPECT_EQ(indices, (std::vector<GLuint>{ 0, 1, 2, 0, 2, 3 }));
	EXPECT_EQ(corners_of(vertices, { 0, 1, 2, 3 }), corners_of({ a, b, c, d }, { 0, 1, 2, 3 }));
	EXPECT_EQ(vertices.size(), 4u);
}

TEST(VertexJoiningTest, DoesNotJoinVerticesThatDifferInOneBit)
{
	// the lowest bit of a number is the smallest difference that it can have, and its highest bit is its sign (0 and -0)
	const Vertex_Bits   bits{ bits_of({ { 0.0f, 1.0f, 2.0f }, { 0.0f, 0.6f, 0.8f }, { 0.25f, 0.0f } }) };
	std::vector<Vertex> vertices{ vertex_of(bits) };
	for (std::size_t number{}; number < bits.size(); ++number)
		for (int bit{}; bit < 32; ++bit)
		{
			Vertex_Bits other{ bits };
			other[number] ^= std::uint32_t{ 1 } << bit;
			vertices.push_back(vertex_of(other));
		}
	std::vector<GLuint> indices;
	for (GLuint i{}; i < vertices.size(); ++i) indices.push_back(i);

	const std::vector<GLuint>      indices_before{ indices };
	const std::vector<Vertex_Bits> corners_before{ corners_of(vertices, indices) };
	join_identical_vertices(vertices, indices);
	EXPECT_EQ(vertices.size(), 257u);
	EXPECT_EQ(indices, indices_before);
	EXPECT_EQ(corners_of(vertices, indices), corners_before);
}

TEST(VertexJoiningTest, KeepsTheValuesOfEveryCornerOfAMeshOfAnyVertices)
{
	// few different numbers, so that there are many identical vertices and many that differ only in one of them
	const std::array<float, 5> numbers{ 0.0f, -0.0f, 1.0f, std::bit_cast<float>(std::bit_cast<std::uint32_t>(1.0f) + 1), 3.0f };
	std::mt19937               random{ 1 };
	std::vector<Vertex>        vertices(20000);
	std::vector<GLuint>        indices(60000);
	std::set<Vertex_Bits>      different;
	for (Vertex& vertex : vertices)
	{
		const auto number = [&] {
			return numbers[random() % numbers.size()];
		};
		vertex = { { number(), number(), 0.0f }, { number(), 0.0f, number() }, { number(), 0.0f } };
		different.insert(bits_of(vertex));
	}
	for (GLuint& index : indices) index = static_cast<GLuint>(random() % vertices.size());

	const std::vector<Vertex_Bits> corners{ corners_of(vertices, indices) };
	join_identical_vertices(vertices, indices);
	EXPECT_EQ(vertices.size(), different.size());
	EXPECT_LT(vertices.size(), 20000u);
	EXPECT_EQ(corners_of(vertices, indices), corners);
}

TEST(VertexJoiningTest, KeepsTheOrderOfTheVerticesAndTheOnesThatNoTriangleUses)
{
	std::vector<Vertex> vertices{ make_vertex(9, 9), make_vertex(2, 0), make_vertex(1, 0), make_vertex(2, 0), make_vertex(0, 0) };
	std::vector<GLuint> indices{ 4, 3, 2 };
	join_identical_vertices(vertices, indices);
	EXPECT_EQ(indices, (std::vector<GLuint>{ 3, 1, 2 }));
	const std::vector<Vertex> expected{ make_vertex(9, 9), make_vertex(2, 0), make_vertex(1, 0), make_vertex(0, 0) };
	EXPECT_EQ(corners_of(vertices, { 0, 1, 2, 3 }), corners_of(expected, { 0, 1, 2, 3 }));
	EXPECT_EQ(vertices.size(), 4u);
}

TEST(VertexJoiningTest, JoinsTheIdenticalVerticesWithAnInvalidNumber)
{
	// a file can have a normal that is not a number, which is different from itself when the numbers are compared
	Vertex invalid{ make_vertex(1, 0) };
	invalid.normal.x = std::numeric_limits<float>::quiet_NaN();
	std::vector<Vertex> vertices{ invalid, invalid, invalid };
	std::vector<GLuint> indices{ 0, 1, 2 };
	join_identical_vertices(vertices, indices);
	EXPECT_EQ(vertices.size(), 1u);
	EXPECT_EQ(indices, (std::vector<GLuint>{ 0, 0, 0 }));
}

TEST(VertexJoiningTest, AcceptsAMeshWithoutVertices)
{
	std::vector<Vertex> vertices;
	std::vector<GLuint> indices;
	join_identical_vertices(vertices, indices);
	EXPECT_TRUE(vertices.empty() && indices.empty());
}
