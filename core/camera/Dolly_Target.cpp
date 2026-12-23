/*
 * Dolly_Target.cpp
 * This file implements the Dolly_Target class, which keeps the point that the wheel of the mouse moves the camera towards during a
 * series of notches.
 */

#include "Dolly_Target.h"

#include <cmath>

// Public Methods
// --------------
void Dolly_Target::start(const glm::vec3& point, GLdouble x, GLdouble y, GLfloat time)
{
	this->point = point;
	start_x     = x;
	start_y     = y;
	last_time   = time;
}

std::optional<glm::vec3> Dolly_Target::find(GLdouble x, GLdouble y, GLfloat time)
{
	// the mouse is compared with the start of the series, and not with the last notch, so that a slow movement ends it too
	if (std::hypot(x - start_x, y - start_y) > MAX_MOUSE_MOVE || time - last_time > MAX_PAUSE)
		clear();
	last_time = time;
	return point;
}
