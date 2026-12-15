#version 450 core

// G-buffer stage of the Lit shader (the "gbuffer_fragment" of lit.shader.json): it draws the same surface as the
// forward stage, lit.frag.glsl, but writes it into the G-buffer instead of lighting it

// material parameters and textures (u_material), the functions that read its maps, and the surface of a fragment
// (get_surface), shared with the forward stage so that both draw the same surface
#include "include/lit_material.glsl"

// outputs of the G-buffer (g_position, g_normal, g_albedo, and g_specular) and write_gbuffer
#include "include/gbuffer.glsl"

// fragment position, normal and texture coordinates in view space passed from the vertex shader (the same vertex
// shader as the forward stage)
in vec3 v_frag_pos;
in vec3 v_normal;
in vec2 v_tex_coords;
// color and opacity of the instance, passed from the vertex shader (only used with instanced rendering)
flat in vec4 v_instance_color;

// whether the object is drawn with instancing (color and opacity of the instance) or alone (those of u_material)
uniform bool u_instanced;

void main()
{
	// color and opacity of the instance, or of the material (with the object's overrides) when it is drawn alone
	vec4 object_color = u_instanced ? v_instance_color : vec4(u_material.color, u_material.opacity);

	// discard the fragments cut out of a texture with transparency, as the forward stage does (the G-buffer holds
	// opaque surfaces, which nothing is blended with)
	float opacity = get_opacity_component(object_color.a, v_tex_coords);
	if (is_cut_out(opacity)) discard;

	// write the surface of the fragment (the albedo map tinted by the color, and the specular color of the metallic map)
	write_gbuffer(get_surface(v_frag_pos, v_normal, v_tex_coords, object_color.rgb));
}
