// lit_material.glsl
// Material of the Lit shader, which its fragment stages (lit.frag.glsl, which lights the fragments, and
// lit_gbuffer.frag.glsl, which writes them into the G-buffer) include with #include "include/lit_material.glsl"
// (resolved by the engine's shader preprocessor): the parameters and the textures that the material sets, the
// functions that read its maps, and the surface of a fragment, kept in one file so that both stages draw the same
// surface

// properties of the surface at a fragment (Surface), and the lights of the scene
#include "lighting.glsl"

// struct to hold the material parameters and textures (set by the material, see the material descriptor files):
// each texture slot of the shader descriptor (albedo, metallic, and opacity maps) has a sampler and a flag that
// tells whether the material has a texture for it
struct Material
{
	vec3 color;				// color, which tints the albedo map (an object can override it)
	float opacity;			// base opacity, from 0 to 1 (an object can override it)
	float shininess;

	sampler2D albedo_map;	// albedo (diffuse) map, which tints the color
	sampler2D metallic_map;	// metallic (specular) map, which tints the specular highlights
	sampler2D opacity_map;	// opacity (alpha) map, read from its red channel

	bool has_albedo_map;
	bool has_metallic_map;
	bool has_opacity_map;
};

// material parameters and textures struct
uniform Material u_material;

// Returns the color of the albedo map at the given texture coordinates, or white if the material has no albedo map
vec3 get_albedo_component(vec2 tex_coords)
{
	vec3 sampled_color = texture(u_material.albedo_map, tex_coords).rgb;
	// fallback to white so the color is used as is if there is no albedo map
	return mix(vec3(1.0), sampled_color, float(u_material.has_albedo_map));
}

// Returns the color of the metallic map at the given texture coordinates, or white if the material has no metallic map
vec3 get_metallic_component(vec2 tex_coords)
{
	vec3 sampled_color = texture(u_material.metallic_map, tex_coords).rgb;
	// fallback to white so specular highlights remain visible if no metallic map is used
	return mix(vec3(1.0), sampled_color, float(u_material.has_metallic_map));
}

// Returns the opacity at the given texture coordinates: the base opacity times the opacity map (or, without one,
// times the alpha channel of the albedo map, if the material has one)
float get_opacity_component(float base_opacity, vec2 tex_coords)
{
	float opacity = base_opacity; // the base opacity by default

	// if an opacity map is used, fetch the opacity from the red channel of the texture
	// (convention for opacity maps is to store opacity in the red channel)
	// and combine it with the base opacity for overall control
	if (u_material.has_opacity_map)
	{
		// sample the red channel of the opacity map to get the opacity value
		opacity = texture(u_material.opacity_map, tex_coords).r;
		// combine the sampled opacity with the base opacity to get the final opacity value for the fragment
		// (common convention is to multiply the base opacity by the sampled opacity from the opacity map)
		opacity *= base_opacity;
	}
	// if no opacity map is used but an albedo map is used,
	// the alpha channel of the albedo map can be used for opacity (if it exists in the texture);
	// and in any case, the alpha channel is combined with the base opacity for overall control
	else if (u_material.has_albedo_map)
	{
		// sample the alpha channel of the albedo map
		// (if the texture doesn't have an alpha channel, this returns 1.0)
		float albedo_alpha = texture(u_material.albedo_map, tex_coords).a;
		// combine the albedo alpha with the base opacity to get the final opacity value for the fragment
		// (common convention is to multiply the base opacity by the sampled alpha from the albedo map)
		opacity *= albedo_alpha;
	}

	return opacity;
}

// Returns true if a fragment with the given opacity is cut out of a texture with transparency (e.g., the transparent
// parts of a leaf), so that it is discarded instead of blended (the base opacity alone never cuts a fragment out)
bool is_cut_out(float opacity)
{
	return (u_material.has_opacity_map || u_material.has_albedo_map) && opacity < 0.1;
}

// Returns the surface of a fragment drawn with the material, given its position and normal in view space, its texture
// coordinates, and the color of the object: the albedo map tinted by the color, and the specular color of the metallic
// map (white, i.e., completely shiny, without one)
Surface get_surface(vec3 position, vec3 normal, vec2 tex_coords, vec3 color)
{
	Surface surface;
	surface.position	= position;
	surface.normal		= normalize(normal);
	surface.albedo		= color * get_albedo_component(tex_coords);
	surface.specular	= get_metallic_component(tex_coords);
	surface.shininess	= u_material.shininess;
	return surface;
}
