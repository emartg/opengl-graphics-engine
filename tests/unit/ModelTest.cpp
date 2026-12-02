/*
 * ModelTest.cpp
 * This file contains the unit tests of the Model class and its derived classes that do not require an OpenGL context:
 * their constructors take no color, and refuse one where they took it before, since a color left there would otherwise
 * be read as the position without a message (GLM converts a vec4 to a vec3).
 */

#include <string>
#include <type_traits>
#include <vector>

#include <gtest/gtest.h>

#include "core/model/Assimp_Model.h"
#include "core/model/Model.h"
#include "core/model/Shape_Model.h"

namespace
{
	using Floats  = std::vector<GLfloat>;
	using Indices = std::vector<GLuint>;
}

TEST(ModelTest, RefusesAColorWhereTheConstructorsTookOne)
{
	EXPECT_FALSE((std::is_constructible_v<Model, const char*, Node_Type, glm::vec4>));
	EXPECT_FALSE((std::is_constructible_v<Model, std::string, Node_Type, glm::vec4, glm::vec3>));
	// the four constructors of a shape, also followed by what used to follow the color
	EXPECT_FALSE((std::is_constructible_v<Shape_Model, const char*, Floats, Indices, glm::vec4>));
	EXPECT_FALSE((std::is_constructible_v<Shape_Model, const char*, Floats, Indices, glm::vec4, glm::vec3, glm::quat, glm::vec3>));
	EXPECT_FALSE((std::is_constructible_v<Shape_Model, const char*, Floats, Floats, Floats, Indices, glm::vec4>));
	EXPECT_FALSE((std::is_constructible_v<Shape_Model, const char*, const GLfloat*, GLuint, const GLuint*, GLuint, glm::vec4>));
	EXPECT_FALSE((std::is_constructible_v<
				  Shape_Model,
				  const char*,
				  const GLfloat*,
				  const GLfloat*,
				  const GLfloat*,
				  GLuint,
				  const GLuint*,
				  GLuint,
				  glm::vec4>));
	EXPECT_FALSE((std::is_constructible_v<Assimp_Model, const char*, std::string, glm::vec4>));
	EXPECT_FALSE((std::is_constructible_v<Assimp_Model, const char*, std::string, glm::vec4, glm::vec3, glm::quat, glm::vec3>));
}

TEST(ModelTest, TakesAPositionWhereTheConstructorsTookAColor)
{
	EXPECT_TRUE((std::is_constructible_v<Model, const char*>));
	EXPECT_TRUE((std::is_constructible_v<Model, const char*, Node_Type, glm::vec3>));
	EXPECT_TRUE((std::is_constructible_v<Shape_Model, const char*, Floats, Indices>));
	EXPECT_TRUE((std::is_constructible_v<Shape_Model, const char*, Floats, Indices, glm::vec3, glm::quat, glm::vec3>));
	EXPECT_TRUE((std::is_constructible_v<Shape_Model, const char*, Floats, Floats, Floats, Indices, glm::vec3>));
	EXPECT_TRUE((std::is_constructible_v<Shape_Model, const char*, const GLfloat*, GLuint, const GLuint*, GLuint, glm::vec3>));
	EXPECT_TRUE((std::is_constructible_v<
				 Shape_Model,
				 const char*,
				 const GLfloat*,
				 const GLfloat*,
				 const GLfloat*,
				 GLuint,
				 const GLuint*,
				 GLuint,
				 glm::vec3>));
	EXPECT_TRUE((std::is_constructible_v<Assimp_Model, const char*, std::string>));
	EXPECT_TRUE((std::is_constructible_v<Assimp_Model, const char*, std::string, glm::vec3, glm::quat, glm::vec3>));
}
