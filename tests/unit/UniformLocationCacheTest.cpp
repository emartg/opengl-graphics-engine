/*
 * UniformLocationCacheTest.cpp
 * This file contains the unit tests of the Uniform_Location_Cache class, which remembers the locations of the uniforms of a
 * shader program: it asks for each name only once, also when the program has no uniform with that name, and forgets
 * everything when it is cleared. It needs no OpenGL context, since the lookup is a function that the test passes.
 */

#include <map>
#include <string>

#include <gtest/gtest.h>

#include "core/shader/Uniform_Location_Cache.h"

namespace
{
	// A program with a few uniforms, that counts the questions that it is asked
	struct Test_Program
	{
		std::map<std::string, GLint> uniforms{ { "u_model", 3 }, { "u_material.color", 7 } };
		int                          questions{ 0 };

		GLint find(const std::string& name)
		{
			++questions;
			const auto uniform = uniforms.find(name);
			return uniform != uniforms.end() ? uniform->second : -1;
		}
	};
}

TEST(UniformLocationCacheTest, AsksForTheLocationOfEachNameOnlyOnce)
{
	Uniform_Location_Cache cache;
	Test_Program           program;
	const auto             lookup = [&program](const std::string& name) {
		return program.find(name);
	};

	EXPECT_EQ(cache.get("u_model", lookup), 3);
	EXPECT_EQ(cache.get("u_model", lookup), 3);
	EXPECT_EQ(cache.get("u_material.color", lookup), 7);
	EXPECT_EQ(cache.get("u_model", lookup), 3);
	EXPECT_EQ(cache.get("u_material.color", lookup), 7);

	EXPECT_EQ(program.questions, 2);
	EXPECT_EQ(cache.size(), 2u);
}

TEST(UniformLocationCacheTest, RemembersThatTheProgramHasNoUniformWithAName)
{
	Uniform_Location_Cache cache;
	Test_Program           program;
	const auto             lookup = [&program](const std::string& name) {
		return program.find(name);
	};

	EXPECT_EQ(cache.get("u_missing", lookup), -1);
	EXPECT_EQ(cache.get("u_missing", lookup), -1);

	EXPECT_EQ(program.questions, 1);
}

TEST(UniformLocationCacheTest, ForgetsEveryLocationWhenItIsCleared)
{
	Uniform_Location_Cache cache;
	Test_Program           program;
	const auto             lookup = [&program](const std::string& name) {
		return program.find(name);
	};
	EXPECT_EQ(cache.get("u_model", lookup), 3);

	// the program is replaced by another one, where the same uniform has another location
	cache.clear();
	program.uniforms["u_model"] = 11;

	EXPECT_EQ(cache.size(), 0u);
	EXPECT_EQ(cache.get("u_model", lookup), 11);
	EXPECT_EQ(program.questions, 2);
}
