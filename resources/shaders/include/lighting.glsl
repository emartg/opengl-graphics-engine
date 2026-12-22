// lighting.glsl
// Lighting shared by the lit shaders, which include it with #include "include/lighting.glsl" (resolved by
// the engine's shader preprocessor): the lights of the scene, read from the light buffer, the shadow maps of the
// directional lights, and the Phong lighting model of directional lights, point lights, and spotlights, computed in
// view space

// lights of the scene, read from a shader storage buffer (binding point 0) filled by the renderer
// every frame, in world space (sorted by type: directional lights, point lights, and spotlights)
#define DIRECTIONAL_LIGHT	0
#define POINT_LIGHT			1
#define SPOTLIGHT			2

struct Light_Data
{
	vec4 position;		// xyz: position (point lights and spotlights), w: light type
	vec4 direction;		// xyz: direction (directional lights and spotlights), w: number of the shadow map of the light,
						// counted from 1, or 0 without one (directional lights)
	vec4 ambient;		// rgb: ambient component
	vec4 diffuse;		// rgb: diffuse component
	vec4 specular;		// rgb: specular component
	vec4 attenuation;	// x: constant, y: linear, z: quadratic factor (point lights and spotlights)
	vec4 cutoffs;		// x: inner, y: outer cut-off (spotlights)
};

layout(std430, binding = 0) readonly buffer Light_Buffer
{
	int light_count;		// number of lights in the scene
	Light_Data lights[];	// lights of the scene (as many as light_count)
};

// shadow maps of the directional lights, read from a shader storage buffer (binding point 1) filled by the renderer every
// frame, in the order of the layers of their texture
struct Shadow_Map_Data
{
	mat4 matrix;		// from world space to the clip space of the map (see Shadow_Projection)
	vec4 parameters;	// x: side of a texel in world units, y: multiplier of the bias, z: radius of the filter in texels
};

layout(std430, binding = 1) readonly buffer Shadow_Map_Buffer
{
	Shadow_Map_Data shadow_maps[];
};

// the depths of the maps, a layer for each one, compared with the depth of a point when they are sampled (1 where the point is
// lit, 0 where something is nearer to the light). The unit is fixed here (Renderer::SHADOW_MAP_UNIT), so that every program that
// includes this file has it, whether there are shadows or not: a sampler that nobody sets is on unit 0, with the texture of a
// material, and two samplers of different types on one unit make the draw fail
layout(binding = 14) uniform sampler2DArrayShadow u_shadow_maps;

// the bias of the shadows, in texels, for a surface that faces the light: it only has to be larger than the rounding errors
const float MIN_SHADOW_BIAS = 0.1;

// properties of the surface at a fragment, needed to light it (position and normal in view space)
struct Surface
{
	vec3 position;		// position of the fragment in view space
	vec3 normal;		// normalized normal in view space
	vec3 albedo;		// diffuse color (also used for the ambient component)
	vec3 specular;		// specular color (white for a completely shiny surface)
	float shininess;	// specular exponent
};

// Returns how much of a directional light reaches the surface, from 0 (in shadow) to 1 (lit), given the index of the shadow map
// of the light, the light direction (from the light towards the scene, in view space), and the view matrix
float compute_shadow_factor(int shadow_map, vec3 directional_light_dir, Surface surface, mat4 view)
{
	// a surface turned away from the light is in its own shadow
	float cos_angle = dot(surface.normal, normalize(-directional_light_dir));
	if (cos_angle <= 0.0)
		return 0.0;

	// a texel of the map covers an area of the surface with a single depth, so the lit surface would hide parts of itself
	// (in stripes). The point is moved away from it, along its normal, just enough that no texel that the filter reads of a
	// flat surface is in front of it: the farthest one is (radius + 1) texels away along both sides of the map
	Shadow_Map_Data map	= shadow_maps[shadow_map];
	int radius			= int(map.parameters.z);
	float sin_angle		= sqrt(max(1.0 - cos_angle * cos_angle, 0.0));
	float bias			= map.parameters.x * map.parameters.y * (float(radius + 1) * sqrt(2.0) * sin_angle + MIN_SHADOW_BIAS);

	// the point in world space, from the view matrix, which is a rotation and a translation (so that the view of the camera and
	// the ones of the environment maps need nothing else), and then in the map
	mat3 inverse_rotation	= transpose(mat3(view));
	vec3 world_position		= inverse_rotation * (surface.position + surface.normal * bias - view[3].xyz);
	vec3 map_position		= (map.matrix * vec4(world_position, 1.0)).xyz * 0.5 + 0.5;

	// beyond the farthest object that casts a shadow, the point is still behind it; beside the map, its border is lit
	float depth = min(map_position.z, 1.0);

	// the fraction of the filter that is lit: each sample compares the depth with the four nearest texels and blends the results
	vec2 texel	= 1.0 / vec2(textureSize(u_shadow_maps, 0).xy);
	float lit	= 0.0;
	for (int y = -radius; y <= radius; y++)
		for (int x = -radius; x <= radius; x++)
			lit += texture(u_shadow_maps, vec4(map_position.xy + vec2(x, y) * texel, float(shadow_map), depth));
	return lit / float((2 * radius + 1) * (2 * radius + 1));
}

// Calculates the color of a single directional light given its light direction
// (from the light towards the scene), the surface, the view direction (all in view space), and how much of the
// light reaches the surface (see compute_shadow_factor): the ambient component is not affected by the shadows
vec3 compute_directional_light_component(
	Light_Data light, vec3 directional_light_dir, Surface surface, vec3 view_dir, float shadow_factor)
{
	vec3 light_dir	= normalize(-directional_light_dir);

	// diffuse shading
	float diff		= max(dot(surface.normal, light_dir), 0.0);

	// specular shading
	vec3 reflect_dir	= reflect(-light_dir, surface.normal);
	float spec			= pow(max(dot(view_dir, reflect_dir), 0.0), surface.shininess);

	// combine results
	vec3 ambient    = light.ambient.rgb * surface.albedo;
	vec3 diffuse    = light.diffuse.rgb * diff * surface.albedo;
	vec3 specular   = light.specular.rgb * spec * surface.specular;
	if (shadow_factor < 1.0)
	{ // only what comes straight from the light is lost in the shadow
		diffuse		*= shadow_factor;
		specular	*= shadow_factor;
	}
	return (ambient + diffuse + specular);
}

// Calculates the color of a single point light given its position, the surface,
// and the view direction (all in view space)
vec3 compute_point_light_component(Light_Data light, vec3 point_light_pos, Surface surface, vec3 view_dir)
{
	vec3 light_dir	= normalize(point_light_pos - surface.position);

	// diffuse shading
	float diff		= max(dot(surface.normal, light_dir), 0.0);

	// specular shading
	vec3 reflect_dir	= reflect(-light_dir, surface.normal);
	float spec			= pow(max(dot(view_dir, reflect_dir), 0.0), surface.shininess);

	// attenuation
	float distance      = length(point_light_pos - surface.position);
	float attenuation   = 1.0 / (light.attenuation.x + light.attenuation.y * distance
						  + light.attenuation.z * (distance * distance));

	// combine results
	vec3 ambient    = light.ambient.rgb * surface.albedo;
	vec3 diffuse    = light.diffuse.rgb * diff * surface.albedo;
	vec3 specular   = light.specular.rgb * spec * surface.specular;
	ambient         *= attenuation;
	diffuse         *= attenuation;
	specular        *= attenuation;
	return (ambient + diffuse + specular);
}

// Calculates the color of a single spotlight given its position and direction, the surface,
// and the view direction (all in view space)
vec3 compute_spotlight_component(Light_Data light, vec3 spotlight_pos, vec3 spotlight_dir, Surface surface, vec3 view_dir)
{
	vec3 light_dir	= normalize(spotlight_pos - surface.position);

	// diffuse shading
	float diff		= max(dot(surface.normal, light_dir), 0.0);

	// specular shading
	vec3 reflect_dir	= reflect(-light_dir, surface.normal);
	float spec			= pow(max(dot(view_dir, reflect_dir), 0.0), surface.shininess);

	// attenuation
	float distance      = length(spotlight_pos - surface.position);
	float attenuation   = 1.0 / (light.attenuation.x + light.attenuation.y * distance
						  + light.attenuation.z * (distance * distance));

	// spotlight intensity (smooth transition between the inner and outer cut-offs)
	float theta     = dot(light_dir, normalize(-spotlight_dir));
	float epsilon   = light.cutoffs.x - light.cutoffs.y;
	float intensity = clamp((theta - light.cutoffs.y) / epsilon, 0.0, 1.0);

	// combine results
	vec3 ambient    = light.ambient.rgb * surface.albedo;
	vec3 diffuse    = light.diffuse.rgb * diff * surface.albedo;
	vec3 specular   = light.specular.rgb * spec * surface.specular;
	ambient         *= attenuation * intensity;
	diffuse         *= attenuation * intensity;
	specular        *= attenuation * intensity;
	return (ambient + diffuse + specular);
}

// Calculates the color of the surface lit by all the lights of the scene, given the view matrix
// (used to transform the lights from world space to view space, where the camera is at the origin)
vec3 compute_lighting(Surface surface, mat4 view)
{
	vec3 view_dir = normalize(-surface.position);

	// accumulate the contribution of every light (directions are not translated, so their w component is 0.0)
	vec3 result = vec3(0.0);
	for (int i = 0; i < light_count; i++)
	{
		Light_Data light = lights[i];
		int light_type   = int(light.position.w);

		if (light_type == DIRECTIONAL_LIGHT)
		{
			vec3 light_dir = vec3(view * vec4(light.direction.xyz, 0.0));
			int shadow_map			= int(light.direction.w) - 1; // -1 without a shadow map
			float shadow_factor		= shadow_map < 0 ? 1.0 : compute_shadow_factor(shadow_map, light_dir, surface, view);
			result += compute_directional_light_component(light, light_dir, surface, view_dir, shadow_factor);
		}
		else if (light_type == POINT_LIGHT)
		{
			vec3 light_pos = vec3(view * vec4(light.position.xyz, 1.0));
			result += compute_point_light_component(light, light_pos, surface, view_dir);
		}
		else if (light_type == SPOTLIGHT)
		{
			vec3 light_pos = vec3(view * vec4(light.position.xyz, 1.0));
			vec3 light_dir = vec3(view * vec4(light.direction.xyz, 0.0));
			result += compute_spotlight_component(light, light_pos, light_dir, surface, view_dir);
		}
	}
	return result;
}
