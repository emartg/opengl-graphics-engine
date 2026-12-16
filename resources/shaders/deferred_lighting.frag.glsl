#version 450 core
out vec4 FragColor;

// Lighting pass of deferred shading (the "Deferred Lighting Shader"): the renderer draws the screen quad into the main pass, and
// each pixel is lit once from the surface that the G-buffer holds there (written by the G-buffer stages of the material shaders,
// see include/gbuffer.glsl), with the same compute_lighting as the forward stages, so that both paths light a surface alike

// lights of the scene and lighting functions (Light_Data, Surface, compute_lighting, etc.)
#include "include/lighting.glsl"

// view matrix, used to transform the lights from world space to view space, where the G-buffer holds the surfaces
uniform mat4 u_view;

// attachments of the G-buffer, which has the size of the main pass, so that a pixel is the same pixel in both (read with
// texelFetch, without filtering)
uniform sampler2D u_gbuffer_position;	// xyz: position in view space, w: 1 where a surface was written, 0 elsewhere
uniform sampler2D u_gbuffer_normal;		// xyz: normal in view space
uniform sampler2D u_gbuffer_albedo;		// rgb: diffuse color
uniform sampler2D u_gbuffer_specular;	// rgb: specular color, a: shininess

void main()
{
	ivec2 pixel		= ivec2(gl_FragCoord.xy);
	vec4 position	= texelFetch(u_gbuffer_position, pixel, 0);

	// no surface was written there: the pixel keeps what the main pass has (the clear color, then whatever the forward passes
	// draw over it)
	if (position.w < 0.5)
		discard;

	// the surface as the G-buffer stage wrote it (the normal is normalized again, since the G-buffer stores it in half floats)
	vec4 specular		= texelFetch(u_gbuffer_specular, pixel, 0);
	Surface surface;
	surface.position	= position.xyz;
	surface.normal		= normalize(texelFetch(u_gbuffer_normal, pixel, 0).xyz);
	surface.albedo		= texelFetch(u_gbuffer_albedo, pixel, 0).rgb;
	surface.specular	= specular.rgb;
	surface.shininess	= specular.a;

	// lighting result of all the lights of the scene (the surfaces of the G-buffer are opaque)
	FragColor = vec4(compute_lighting(surface, u_view), 1.0);
}
