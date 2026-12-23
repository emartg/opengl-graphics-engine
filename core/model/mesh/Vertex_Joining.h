/*
 * Vertex_Joining.h
 * This file defines the function that joins the identical vertices of a mesh, so that the triangles that share a corner
 * also share its vertex. Many model files are read as one vertex for each corner of each face, although a
 * closed surface of triangles that meet with the same normals has about six times fewer different vertices than corners.
 *
 * The step is exact: two vertices are joined only if every bit of their position, normal, and texture coordinates is the
 * same, so every corner of every triangle keeps its values and the image does not change. No OpenGL context is needed, so
 * it is unit tested.
 */

#pragma once

#include <vector>

#include <glad/glad.h> // holds all OpenGL type declarations

#include "Mesh_Geometry.h" // defines the Vertex struct

// Joins the identical vertices and makes the indices point to the ones that are left. The vertices keep the
// order in which each is first found, also the ones that no triangle uses, and the triangles keep theirs. Each index must be
// smaller than the number of vertices
void join_identical_vertices(std::vector<Vertex>& vertices, std::vector<GLuint>& indices);
