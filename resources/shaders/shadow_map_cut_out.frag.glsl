#version 450 core

// Shadow maps of the directional lights, for the materials whose textures cut parts out, such as the leaves of a plant (the
// "Cut-Out Shadow Map Shader"): a fragment that a texture makes more transparent than opaque is left out of the map, so that the
// light goes through it. The renderer gives the textures that the shader of the material reads as opacity, and their channels (the
// "opacity_channels" of its descriptor)

const int MAX_OPACITY_MAPS	= 14;	// as many as the texture slots of a shader (Shader_Library::MAX_TEXTURE_SLOTS)
const float MIN_OPACITY		= 0.5;	// a shadow map has no half shadows: a texel casts a whole one or none

in vec2 v_tex_coords;

uniform sampler2D u_opacity_maps[MAX_OPACITY_MAPS];
uniform int u_opacity_channels[MAX_OPACITY_MAPS];	// channel of each texture, from 0 to 3 (r, g, b, and a)
uniform int u_opacity_map_count;

void main()
{
	// every texture is read before a fragment is discarded, so that the level of detail of all of them is defined
	float opacity = 1.0;
	for (int i = 0; i < u_opacity_map_count; i++)
		opacity = min(opacity, texture(u_opacity_maps[i], v_tex_coords)[u_opacity_channels[i]]);
	if (opacity < MIN_OPACITY)
		discard;
}
