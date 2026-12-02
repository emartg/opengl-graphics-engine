/*
 * Uniform_Location_Cache.h
 * This file defines the Uniform_Location_Cache class, which remembers the location of each uniform of a shader program by
 * its name, so that setting a uniform does not ask OpenGL for its location every time (a lookup by name, for each uniform
 * set, for each object drawn). The location of a uniform does not change while the program is the same, so whoever replaces
 * or releases the program (see Shader) clears the cache. It needs no OpenGL context itself: the lookup is a function that
 * the caller passes, so it is unit tested.
 */

#pragma once

#include <cstddef>
#include <string>
#include <unordered_map>

#include <glad/glad.h> // holds all OpenGL type declarations

class Uniform_Location_Cache
{
public:
	// Public Methods
	// --------------
	// Returns the location of the uniform with the given name: lookup(name) gives it the first time, and the cache remembers it
	// (also the -1 of a name that the program does not have, since that does not change either)
	template<typename Lookup>
	GLint get(const std::string& name, Lookup&& lookup)
	{
		if (const auto location = locations.find(name); location != locations.end())
			return location->second;
		const GLint new_location = lookup(name);
		locations.emplace(name, new_location);
		return new_location;
	}

	// Forgets every location (the program of the shader was replaced or released)
	void clear() { locations.clear(); }

	// Getters
	// number of names whose location is remembered
	std::size_t size() const { return locations.size(); }

private:
	// Private Attributes
	// ------------------
	std::unordered_map<std::string, GLint> locations; // location of each uniform asked for, by its name
};
