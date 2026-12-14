#version 450 core
out vec4 FragColor;

// lights of the scene and lighting functions (Light_Data, Surface, compute_lighting, etc.)
#include "include/lighting.glsl"

// material parameters and textures (u_material) and the functions that read its maps (get_albedo_component, etc.)
#include "include/lit_material.glsl"

// fragment position, normal and texture coordinates in view space passed from the vertex shader
in vec3 v_frag_pos;
in vec3 v_normal;
in vec2 v_tex_coords;
// color and opacity of the instance, passed from the vertex shader (only used with instanced rendering)
flat in vec4 v_instance_color;

// view matrix, used to transform the lights from world space to view space
uniform mat4 u_view;

// whether the object is drawn with instancing (color and opacity of the instance) or alone (those of u_material)
uniform bool u_instanced;

void main()
{
	// color and opacity of the instance, or of the material (with the object's overrides) when it is drawn alone
	vec4 object_color = u_instanced ? v_instance_color : vec4(u_material.color, u_material.opacity);

	// surface properties of the fragment: the albedo map tinted by the color, and the specular color of the metallic
	// map (white, i.e., completely shiny, without one)
	Surface surface;
	surface.position	= v_frag_pos;
	surface.normal		= normalize(v_normal);
	surface.albedo		= object_color.rgb * get_albedo_component(v_tex_coords);
	surface.specular	= get_metallic_component(v_tex_coords);
	surface.shininess	= u_material.shininess;

	// lighting result of all the lights of the scene
	vec3 result = compute_lighting(surface, u_view);

	// get the final opacity from the base opacity and the material's maps (if any)
	float opacity = get_opacity_component(object_color.a, v_tex_coords);

	// discard the nearly transparent fragments of the textures with transparency (e.g., the cut-out parts of a
	// leaf), to improve performance and avoid blending issues (the base opacity alone always blends)
	if ((u_material.has_opacity_map || u_material.has_albedo_map) && opacity < 0.1) discard;

	// set the fragment color with the computed lighting result and the final opacity
	FragColor = vec4(result, opacity);
}
