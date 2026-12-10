/*
 * Primitive_Meshes.h
 * This file defines the functions that generate the vertex data of the built-in shapes that are curved (a sphere and a
 * cylinder), which the cube and the plane (CUBE.h and PLANE.h) do not need because they are written as data. The data
 * is interleaved, like cube_vertices_vector: for each vertex, its position (3 floats), its normal (3 floats), and its
 * texture coordinates (2 floats). The triangles are counter-clockwise seen from outside, like the ones of the cube, and
 * no OpenGL context is needed to generate the data, so it is unit tested.
 *
 * Both shapes are 2 units across, like the cube and the plane (a radius of 1, centred on the origin), so that the same
 * scale gives each of them the same size in a shape descriptor.
 */

#pragma once

#include <vector>

#include <glad/glad.h> // holds all OpenGL type declarations

// Vertex and index data of a shape, ready for the interleaved constructor of Shape_Model
struct Primitive_Mesh_Data
{
	std::vector<GLfloat> vertices; // interleaved: position, normal, texture coordinates
	std::vector<GLuint>  indices;  // triangles, counter-clockwise seen from outside
};

// Generates a sphere of radius 1 with the given number of segments around its vertical axis (at least 3) and of rings
// from pole to pole (at least 2). Its texture coordinates go around it (u) and from the top to the bottom (v)
Primitive_Mesh_Data make_sphere_mesh(GLuint segments = 32, GLuint rings = 16);

// Generates a cylinder of radius 1 and height 2, on the vertical axis, with a cap at each end, with the given number of
// segments around it (at least 3). The side and the caps have their own vertices, so that each has its own normals
Primitive_Mesh_Data make_cylinder_mesh(GLuint segments = 32);
