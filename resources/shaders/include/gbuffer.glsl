// gbuffer.glsl
// Outputs of a G-buffer stage, which includes it with #include "include/gbuffer.glsl" (resolved by the engine's shader
// preprocessor): instead of being lit, the surface of each fragment (see Surface in lighting.glsl) is written into the
// color attachments of the G-buffer, so that a lighting pass can light each pixel of the screen once, with the same
// compute_lighting as a forward stage

// properties of the surface at a fragment (Surface)
#include "lighting.glsl"

// attachments of the G-buffer, one output each (the vectors are in view space, like those of the surface)
layout(location = 0) out vec4 g_position;	// xyz: position of the fragment, w: 1 (a surface was written)
layout(location = 1) out vec4 g_normal;		// xyz: normalized normal
layout(location = 2) out vec4 g_albedo;		// rgb: diffuse color
layout(location = 3) out vec4 g_specular;	// rgb: specular color, a: shininess (the specular exponent)

// Writes the surface of the fragment into the G-buffer
void write_gbuffer(Surface surface)
{
	g_position	= vec4(surface.position, 1.0);
	g_normal	= vec4(surface.normal, 0.0);
	g_albedo	= vec4(surface.albedo, 1.0);
	g_specular	= vec4(surface.specular, surface.shininess);
}
