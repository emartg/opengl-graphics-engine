/*
 * CameraControllerTest.cpp
 * This file contains the unit tests of the Camera_Controller class: the orbit of a camera about a pivot (rigid, in the directions
 * of the mouse, and with the pitch limited), the pan (a point at the depth of the pivot follows the mouse), and the dolly (the
 * distance to the pivot multiplied by a factor, between limits that follow the clip planes), along the direction of the camera or
 * towards a point, which keeps its place in the view.
 */

#include <cmath>

#include <glm/glm.hpp>

#include <gtest/gtest.h>

#include "core/camera/Camera.h"
#include "core/camera/Camera_Controller.h"

namespace
{
	// Returns a camera at the given position that looks at the given point
	Camera make_camera(const glm::vec3& position, const glm::vec3& target)
	{
		Camera camera{ "Camera" };
		camera.set_position(position);
		camera.look_at(target);
		return camera;
	}

	// Returns the position of a point in the space of the view of the camera
	glm::vec3 in_view(const Camera& camera, const glm::vec3& point)
	{
		return glm::vec3{ camera.get_view_matrix() * glm::vec4{ point, 1.0f } };
	}

	// Returns the position in pixels of a point in a view of the given size (x to the right and y down, as the mouse)
	glm::vec2 on_screen(const Camera& camera, const glm::vec3& point, GLuint width, GLuint height)
	{
		const glm::vec4 clip{ camera.get_projection_matrix(width, height) * camera.get_view_matrix() * glm::vec4{ point, 1.0f } };
		const glm::vec2 ndc{ glm::vec2{ clip } / clip.w };
		return glm::vec2{ (ndc.x + 1.0f) * 0.5f * static_cast<GLfloat>(width), (1.0f - ndc.y) * 0.5f * static_cast<GLfloat>(height) };
	}
} // namespace

TEST(CameraControllerTest, AnOrbitKeepsThePivotInTheSamePlaceOfTheViewAndAtTheSameDistance)
{
	const glm::vec3 pivot{ 1.0f, 0.5f, -2.0f };
	Camera          camera{ make_camera(glm::vec3{ 4.0f, 3.0f, 6.0f }, pivot) };
	const glm::vec3 before{ in_view(camera, pivot) };

	Camera_Controller::orbit(camera, pivot, 40.0f, -30.0f, Camera_Control_Params{});

	const glm::vec3 after{ in_view(camera, pivot) };
	EXPECT_NEAR(after.x, before.x, 1e-3f);
	EXPECT_NEAR(after.y, before.y, 1e-3f);
	EXPECT_NEAR(after.z, before.z, 1e-3f);
	EXPECT_NE(camera.get_position(), (glm::vec3{ 4.0f, 3.0f, 6.0f })); // the camera did move
}

TEST(CameraControllerTest, AnOrbitToTheRightTurnsTheSceneToTheRight)
{
	Camera camera{ make_camera(glm::vec3{ 0.0f, 0.0f, 10.0f }, glm::vec3{ 0.0f }) };

	Camera_Controller::orbit(camera, glm::vec3{ 0.0f }, 40.0f, 0.0f, Camera_Control_Params{});

	// the point of the scene in front of the pivot (towards the camera) moves to the right of the view
	EXPECT_GT(in_view(camera, glm::vec3{ 0.0f, 0.0f, 1.0f }).x, 0.0f);
}

TEST(CameraControllerTest, AnOrbitDownRaisesTheCameraAndMakesItLookDown)
{
	Camera camera{ make_camera(glm::vec3{ 0.0f, 0.0f, 10.0f }, glm::vec3{ 0.0f }) };

	Camera_Controller::orbit(camera, glm::vec3{ 0.0f }, 0.0f, 40.0f, Camera_Control_Params{});

	EXPECT_GT(camera.get_position().y, 0.0f);
	EXPECT_LT(camera.get_front().y, 0.0f);
	EXPECT_NEAR(glm::length(camera.get_position()), 10.0f, 1e-3f);
}

TEST(CameraControllerTest, TheOrbitStopsAtThePitchLimitOfTheCameraAndStaysRigid)
{
	const glm::vec3 pivot{ 0.0f };
	Camera          camera{ make_camera(glm::vec3{ 0.0f, 0.0f, 10.0f }, pivot) };
	const glm::vec3 before{ in_view(camera, pivot) };

	Camera_Controller::orbit(camera, pivot, 0.0f, 10000.0f, Camera_Control_Params{}); // far more than 90 degrees

	EXPECT_NEAR(camera.get_pitch(), -89.0f, 1e-3f);
	EXPECT_NEAR(glm::length(camera.get_position() - pivot), 10.0f, 1e-3f);
	const glm::vec3 after{ in_view(camera, pivot) };
	EXPECT_NEAR(after.x, before.x, 1e-3f);
	EXPECT_NEAR(after.y, before.y, 1e-3f);
}

TEST(CameraControllerTest, APanMovesAPointAtTheDepthOfThePivotWithTheMouse)
{
	const glm::vec3 pivot{ 0.5f, 1.0f, -1.0f };
	Camera          camera{ make_camera(glm::vec3{ 3.0f, 4.0f, 8.0f }, pivot) };
	const glm::vec2 before{ on_screen(camera, pivot, 1600u, 1000u) };

	Camera_Controller::pan(camera, pivot, 30.0f, 20.0f, 1000u);

	const glm::vec2 after{ on_screen(camera, pivot, 1600u, 1000u) };
	EXPECT_NEAR(after.x - before.x, 30.0f, 1e-2f);
	EXPECT_NEAR(after.y - before.y, 20.0f, 1e-2f);
}

TEST(CameraControllerTest, ADollyMultipliesTheDistanceToThePivotByItsFactor)
{
	const glm::vec3 pivot{ 0.0f };
	Camera          camera{ make_camera(glm::vec3{ 0.0f, 0.0f, 10.0f }, pivot) };
	const GLfloat   zoom{ camera.get_zoom() };

	Camera_Controller::dolly(camera, pivot, 1.0f, Camera_Control_Params{});
	EXPECT_NEAR(glm::length(camera.get_position() - pivot), 8.5f, 1e-4f);

	Camera_Controller::dolly(camera, pivot, -1.0f, Camera_Control_Params{});
	EXPECT_NEAR(glm::length(camera.get_position() - pivot), 10.0f, 1e-4f);
	EXPECT_EQ(camera.get_zoom(), zoom); // the field of view does not change
}

TEST(CameraControllerTest, TheDollyStopsAtLimitsThatFollowTheClipPlanes)
{
	const glm::vec3 pivot{ 0.0f };
	Camera          camera{ make_camera(glm::vec3{ 0.0f, 0.0f, 10.0f }, pivot) };

	// the defaults: 5 times the near plane (0.1) and half the far plane (100)
	Camera_Controller::dolly(camera, pivot, 100.0f, Camera_Control_Params{});
	EXPECT_NEAR(glm::length(camera.get_position() - pivot), 0.5f, 1e-4f);
	Camera_Controller::dolly(camera, pivot, -100.0f, Camera_Control_Params{});
	EXPECT_NEAR(glm::length(camera.get_position() - pivot), 50.0f, 1e-3f);

	// with planes for a scene a hundred times larger, the limits are a hundred times larger
	ASSERT_TRUE(camera.set_clip_planes(10.0f, 10000.0f));
	Camera_Controller::dolly(camera, pivot, -100.0f, Camera_Control_Params{});
	EXPECT_NEAR(glm::length(camera.get_position() - pivot), 5000.0f, 0.5f);
}

TEST(CameraControllerTest, ADistancePastALimitNeverMakesTheDollyJumpOrMoveTheOtherWay)
{
	const glm::vec3 pivot{ 0.0f };
	Camera          camera{ make_camera(glm::vec3{ 0.0f, 0.0f, 80.0f }, pivot) }; // the farthest distance is 50 (half the far plane)

	Camera_Controller::dolly(camera, pivot, -1.0f, Camera_Control_Params{});
	EXPECT_NEAR(camera.get_position().z, 80.0f, 1e-3f); // backward: it is already past the limit
	Camera_Controller::dolly(camera, pivot, 1.0f, Camera_Control_Params{});
	EXPECT_NEAR(camera.get_position().z, 68.0f, 1e-3f); // forward: one notch, and not a jump to the limit
}

TEST(CameraControllerTest, ADollyTowardsAPointKeepsItsPlaceInTheViewAndTheDirectionOfTheCamera)
{
	const glm::vec3 point{ 2.5f, 1.0f, -3.0f }; // far from the center of the view
	Camera          camera{ make_camera(glm::vec3{ 0.0f, 2.0f, 6.0f }, glm::vec3{ 0.0f }) };
	const glm::vec2 place{ on_screen(camera, point, 1600u, 1000u) };
	const glm::vec3 front{ camera.get_front() };
	const GLfloat   depth{ -in_view(camera, point).z };

	for (const GLfloat notches : { 1.0f, 1.0f, 3.0f, -2.0f, 0.25f })
	{
		Camera_Controller::dolly_towards(camera, point, notches, Camera_Control_Params{});
		const glm::vec2 new_place{ on_screen(camera, point, 1600u, 1000u) };
		EXPECT_NEAR(new_place.x, place.x, 0.05f);
		EXPECT_NEAR(new_place.y, place.y, 0.05f);
	}
	EXPECT_EQ(camera.get_front(), front);
	EXPECT_NEAR(-in_view(camera, point).z, depth * std::pow(0.85f, 3.25f), 1e-3f); // the notches add up
}

TEST(CameraControllerTest, ADollyTowardsAPointAndBackReturnsToTheSamePlace)
{
	const glm::vec3 point{ -1.0f, 0.5f, -2.0f };
	const glm::vec3 position{ 0.0f, 2.0f, 6.0f };
	Camera          camera{ make_camera(position, glm::vec3{ 0.0f }) };

	Camera_Controller::dolly_towards(camera, point, 6.0f, Camera_Control_Params{});
	EXPECT_GT(glm::length(camera.get_position() - position), 1.0f);
	Camera_Controller::dolly_towards(camera, point, -6.0f, Camera_Control_Params{});
	EXPECT_NEAR(glm::length(camera.get_position() - position), 0.0f, 1e-3f);
}

TEST(CameraControllerTest, ADollyTowardsAPointStopsAtTheLimitsOfTheDollyAndNeverPassesThePoint)
{
	const glm::vec3 point{ 1.0f, 0.0f, 0.0f };
	Camera          camera{ make_camera(glm::vec3{ 0.0f, 0.0f, 10.0f }, glm::vec3{ 0.0f }) };

	Camera_Controller::dolly_towards(camera, point, 100.0f, Camera_Control_Params{});
	EXPECT_NEAR(-in_view(camera, point).z, 0.5f, 1e-4f); // 5 times the near plane
	Camera_Controller::dolly_towards(camera, point, -100.0f, Camera_Control_Params{});
	EXPECT_NEAR(-in_view(camera, point).z, 50.0f, 1e-2f); // half the far plane

	// closer than the limit already: forward does nothing, and backward moves away
	camera.set_position(glm::vec3{ 1.0f, 0.0f, 0.2f });
	Camera_Controller::dolly_towards(camera, point, 1.0f, Camera_Control_Params{});
	EXPECT_NEAR(camera.get_position().z, 0.2f, 1e-5f);
	Camera_Controller::dolly_towards(camera, point, -1.0f, Camera_Control_Params{});
	EXPECT_NEAR(camera.get_position().z, 0.2f / 0.85f, 1e-5f);
}

TEST(CameraControllerTest, ADollyTowardsAPointBehindTheCameraDoesNotMoveIt)
{
	const glm::vec3 position{ 0.0f, 0.0f, 10.0f };
	Camera          camera{ make_camera(position, glm::vec3{ 0.0f }) };

	Camera_Controller::dolly_towards(camera, glm::vec3{ 0.0f, 0.0f, 12.0f }, 1.0f, Camera_Control_Params{});
	Camera_Controller::dolly_towards(camera, position, -1.0f, Camera_Control_Params{});
	EXPECT_EQ(camera.get_position(), position);
}

TEST(CameraControllerTest, ThePointAlongARayIsAtTheDistanceOfThePivotWhereverThePivotIs)
{
	const Camera camera{ make_camera(glm::vec3{ 0.0f, 0.0f, 10.0f }, glm::vec3{ 0.0f }) };
	const Ray    ray{ camera.get_ray(1200.0f, 200.0f, 1600u, 1000u) };
	const auto   distance_for = [&](const glm::vec3& pivot) {
		const glm::vec3 point{ Camera_Controller::point_along(camera, ray, pivot, Camera_Control_Params{}) };
		EXPECT_NEAR(glm::length(glm::cross(glm::normalize(point - ray.origin), ray.direction)), 0.0f, 1e-5f); // it is on the ray
		return glm::length(point - camera.get_position());
	};

	EXPECT_NEAR(distance_for(glm::vec3{ 0.0f }), 10.0f, 1e-3f);
	EXPECT_NEAR(distance_for(glm::vec3{ 0.0f, 0.0f, 17.0f }), 7.0f, 1e-3f);    // behind the camera
	EXPECT_NEAR(distance_for(camera.get_position()), 1.0f, 1e-4f);             // twice the closest distance of the dolly
	EXPECT_NEAR(distance_for(glm::vec3{ 0.0f, 0.0f, -400.0f }), 50.0f, 1e-2f); // the farthest one
}
