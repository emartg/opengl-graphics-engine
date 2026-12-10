/*
 * Primitive_Meshes.cpp
 * This file implements the functions that generate the vertex data of the sphere and the cylinder (see
 * Primitive_Meshes.h).
 */

#include "Primitive_Meshes.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace
{
	// Appends one vertex (position, normal, and texture coordinates) to the data
	void add_vertex(Primitive_Mesh_Data& data, GLfloat x, GLfloat y, GLfloat z, GLfloat nx, GLfloat ny, GLfloat nz, GLfloat u, GLfloat v)
	{
		data.vertices.insert(data.vertices.end(), { x, y, z, nx, ny, nz, u, v });
	}

	// Appends the triangles of a grid of vertices of (columns + 1) by (rows + 1), the first of which has the index first_vertex,
	// in rows that go down and columns that go around (the direction of the angle, so that the triangles face outward)
	void add_grid_triangles(Primitive_Mesh_Data& data, GLuint first_vertex, GLuint columns, GLuint rows)
	{
		for (GLuint row{ 0 }; row < rows; ++row)
		{
			for (GLuint column{ 0 }; column < columns; ++column)
			{
				const GLuint upper = first_vertex + row * (columns + 1) + column;
				const GLuint lower = upper + columns + 1;
				data.indices.insert(data.indices.end(), { upper, upper + 1, lower, upper + 1, lower + 1, lower });
			}
		}
	}
}

Primitive_Mesh_Data make_sphere_mesh(GLuint segments, GLuint rings)
{
	segments = std::max(segments, GLuint{ 3 });
	rings    = std::max(rings, GLuint{ 2 });

	Primitive_Mesh_Data data;
	data.vertices.reserve(static_cast<std::size_t>(segments + 1) * (rings + 1) * 8);
	data.indices.reserve(static_cast<std::size_t>(segments) * rings * 6);

	constexpr GLfloat PI = std::numbers::pi_v<GLfloat>;
	for (GLuint ring{ 0 }; ring <= rings; ++ring)
	{
		const GLfloat v      = static_cast<GLfloat>(ring) / static_cast<GLfloat>(rings);
		const GLfloat polar  = v * PI; // 0 at the top pole, pi at the bottom one
		const GLfloat y      = std::cos(polar);
		const GLfloat radius = std::sin(polar);
		for (GLuint segment{ 0 }; segment <= segments; ++segment)
		{
			// the first and the last vertex of a ring are in the same place, with texture coordinates 0 and 1
			const GLfloat u     = static_cast<GLfloat>(segment) / static_cast<GLfloat>(segments);
			const GLfloat angle = u * 2.0f * PI;
			const GLfloat x     = radius * std::cos(angle);
			const GLfloat z     = radius * std::sin(angle);
			// the normal of a sphere of radius 1 is its position
			add_vertex(data, x, y, z, x, y, z, u, v);
		}
	}
	add_grid_triangles(data, 0, segments, rings);
	return data;
}

Primitive_Mesh_Data make_cylinder_mesh(GLuint segments)
{
	segments = std::max(segments, GLuint{ 3 });

	Primitive_Mesh_Data data;
	constexpr GLfloat   PI = std::numbers::pi_v<GLfloat>;

	// the side: a ring at the top and another at the bottom, with normals that point away from the axis
	for (const GLfloat y : { 1.0f, -1.0f })
	{
		for (GLuint segment{ 0 }; segment <= segments; ++segment)
		{
			const GLfloat u     = static_cast<GLfloat>(segment) / static_cast<GLfloat>(segments);
			const GLfloat angle = u * 2.0f * PI;
			add_vertex(data, std::cos(angle), y, std::sin(angle), std::cos(angle), 0.0f, std::sin(angle), u, y > 0.0f ? 0.0f : 1.0f);
		}
	}
	add_grid_triangles(data, 0, segments, 1);

	// the caps: a centre and a ring each, with normals that point up or down, and texture coordinates of a disc
	for (const GLfloat y : { 1.0f, -1.0f })
	{
		const GLuint centre = static_cast<GLuint>(data.vertices.size() / 8);
		add_vertex(data, 0.0f, y, 0.0f, 0.0f, y, 0.0f, 0.5f, 0.5f);
		for (GLuint segment{ 0 }; segment <= segments; ++segment)
		{
			const GLfloat angle = static_cast<GLfloat>(segment) / static_cast<GLfloat>(segments) * 2.0f * PI;
			add_vertex(
				data,
				std::cos(angle),
				y,
				std::sin(angle),
				0.0f,
				y,
				0.0f,
				0.5f + 0.5f * std::cos(angle),
				0.5f + 0.5f * std::sin(angle));
		}
		for (GLuint segment{ 0 }; segment < segments; ++segment)
		{
			const GLuint ring = centre + 1 + segment;
			// the angle goes clockwise seen from above, so the top cap takes the ring in the opposite order
			if (y > 0.0f)
				data.indices.insert(data.indices.end(), { centre, ring + 1, ring });
			else
				data.indices.insert(data.indices.end(), { centre, ring, ring + 1 });
		}
	}
	return data;
}
