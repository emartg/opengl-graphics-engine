/*
 * Vertex_Joining.cpp
 * This file implements the function that joins the identical vertices of a mesh, with a hash table that is a single block of
 * memory (open addressing): it holds only the index of a vertex in each slot, and a vertex whose slot is taken by a
 * different one goes to the next free slot. The time grows with the number of vertices, and not with its square.
 */

#include "Vertex_Joining.h"

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>

namespace
{
	// the vertices are compared and hashed as raw bytes, which is only right if there are no unused bytes between their members
	static_assert(sizeof(Vertex) == 8 * sizeof(float));

	// Returns whether every bit of two vertices is the same. A comparison of the numbers would join 0 and -0, which are
	// different bits, and would never join a vertex with an invalid number (NaN), which is different from itself
	bool are_identical(const Vertex& a, const Vertex& b)
	{
		return std::memcmp(&a, &b, sizeof(Vertex)) == 0;
	}

	// Returns the hash of the bits of a vertex, whose lowest bits choose its slot in the table
	std::uint64_t compute_hash(const Vertex& vertex)
	{
		std::uint64_t words[sizeof(Vertex) / sizeof(std::uint64_t)];
		std::memcpy(words, &vertex, sizeof(Vertex));

		// each multiplication spreads the bits towards the highest ones, and the shift brings them back to the lowest ones
		std::uint64_t hash{ 0x9e3779b97f4a7c15ull };
		for (const std::uint64_t word : words)
		{
			hash ^= word;
			hash *= 0xff51afd7ed558ccdull;
			hash ^= hash >> 32;
		}
		return hash;
	}
}

void join_identical_vertices(std::vector<Vertex>& vertices, std::vector<GLuint>& indices)
{
	if (vertices.empty())
		return;

	// the table has a power of two of slots, so that a mask gives the slot of a hash, and at least half of them stay free, so
	// that the search of a free slot is short and always ends
	constexpr GLuint    FREE_SLOT{ std::numeric_limits<GLuint>::max() };
	std::vector<GLuint> slots(std::bit_ceil(vertices.size() * 2), FREE_SLOT);
	const std::size_t   mask{ slots.size() - 1 };

	std::vector<GLuint> new_indices(vertices.size()); // index of the vertex that takes the place of each one
	GLuint              vertex_count{ 0 };            // number of different vertices found

	for (std::size_t i{}; i < vertices.size(); ++i)
	{
		const Vertex vertex{ vertices[i] };
		std::size_t  slot{ static_cast<std::size_t>(compute_hash(vertex)) & mask };
		while (slots[slot] != FREE_SLOT && !are_identical(vertices[slots[slot]], vertex)) slot = (slot + 1) & mask;

		// a new vertex is moved next to the ones that were found before it, in the same vector (it never goes to a place that has
		// not been read yet, because there are at most as many different vertices as vertices read)
		if (slots[slot] == FREE_SLOT)
		{
			slots[slot]              = vertex_count;
			vertices[vertex_count++] = vertex;
		}
		new_indices[i] = slots[slot];
	}

	if (vertex_count == vertices.size())
		return; // every vertex is different: nothing has moved

	vertices.resize(vertex_count);
	vertices.shrink_to_fit(); // give back the memory of the joined vertices
	for (GLuint& index : indices) index = new_indices[index];
}
