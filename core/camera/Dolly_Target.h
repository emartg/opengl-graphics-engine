/*
 * Dolly_Target.h
 * This file defines the Dolly_Target class, which keeps the point that the wheel of the mouse moves the camera towards during a
 * series of notches, so that all of them go to the same point: near the edge of an object, looking for the point again at each
 * notch could find the object once and what is behind it the next time. It needs no OpenGL context, so it is unit tested.
 */

#pragma once

#include <optional>

#include <glad/glad.h> // holds all OpenGL type declarations
#include <glm/glm.hpp>

class Dolly_Target
{
public:
	// Public Constants
	// ----------------
	static constexpr GLdouble MAX_MOUSE_MOVE{ 4.0 }; // a series ends when the mouse is farther than this from where it started, in pixels
	static constexpr GLfloat  MAX_PAUSE{ 0.5f };     // and when this time passes without a notch, in seconds

	// Public Methods
	// --------------
	// Starts a series: keeps the point found at a place of the mouse (in pixels) and a time (in seconds)
	void start(const glm::vec3& point, GLdouble x, GLdouble y, GLfloat time);
	// Returns the point of the series that a notch at this place of the mouse and this time belongs to, or nothing when the notch
	// starts a new one
	std::optional<glm::vec3> find(GLdouble x, GLdouble y, GLfloat time);
	// Ends the series
	void clear() { point.reset(); }

private:
	// Private Attributes
	// ------------------
	std::optional<glm::vec3> point;                // the point of the series, in world units, if there is one
	GLdouble                 start_x{}, start_y{}; // where the mouse was when the series started
	GLfloat                  last_time{};          // when its last notch was
};
