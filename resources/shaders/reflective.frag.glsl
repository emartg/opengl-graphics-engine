#version 450 core
out vec4 FragColor;

// struct to hold the material parameters (set by the material, see the material descriptor files)
struct Material
{
	vec3 color;		// color, which tints the reflection (an object can override it)
	float opacity;	// opacity, from 0 to 1 (an object can override it)
};

in vec3 v_position;
in vec3 v_normal;

uniform Material u_material;			// material parameters struct

uniform mat3 u_inv_view_rot;			// inverse of the rotation part of the view matrix
uniform samplerCube u_environment_map;	// environment map (the skybox or a dynamic cubemap, set by the renderer)

void main()
{
	// calculate the view-space incident and reflection vectors
	vec3 incident_view		= normalize(v_position); // from camera (at origin in view space) to fragment
	vec3 reflection_view	= reflect(incident_view, normalize(v_normal));

	// transform the view-space reflection vector to world space for cubemap sampling
	vec3 reflection_world	= u_inv_view_rot * reflection_view;

	// sample the environment map in the reflected direction, tinted by the color
	FragColor				= vec4(texture(u_environment_map, reflection_world).rgb * u_material.color, u_material.opacity);
}
