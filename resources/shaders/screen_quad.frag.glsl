#version 450 core
out vec4 FragColor;

// struct to hold screen debug mode parameters
struct Screen_Debug_Params
{
	int debug_mode;				// current debug mode (0 = normal, 1 = inverted colors,
								//					   2 = picking colors, 3 = solid color, 4 = grid overlay,
								//					   5 to 10 = a view of the G-buffer: position, normal, albedo,
								//					   specular, shininess, and depth, 11 = G-buffer overview,
								//					   12 = render path, 13 = forward and deferred difference,
								//					   14 = shadow map)
	vec3 solid_color;			// color to use when the debug mode is 1
	int grid_line_count;		// number of lines in the grid overlay when the debug mode is 2
	float grid_line_thickness;	// thickness of the lines in the grid overlay when the debug mode is 2
	vec3 grid_bg_color;			// background color for the grid overlay when the debug mode is 2
	vec3 grid_line_color;		// line color for the grid overlay when the debug mode is 2
};

// texture coordinates in clip space passed from the vertex shader
in vec2 v_tex_coords;

// screen dimensions and screen texture to be sampled
uniform vec2 u_screen_size;
uniform sampler2D u_screen_texture; // regular scene texture or picking visualization texture

// outline mask texture (alpha channel = 1.0 inside object silhouette, 0.0 outside)
uniform sampler2D u_outline_mask_texture;

// outline uniforms (used if the screen texture has an outline mask)
uniform int u_has_outline;			// whether the screen texture has an outline
									// (1 if outline mask is present)
uniform vec3 u_outline_color;		// color to use for the outline if present
uniform int u_outline_thickness;	// thickness of the outline in pixels (radius)

// depth-aware outline uniforms
uniform int u_has_depth_textures;			// 1 if depth textures are bound (scene and selected object 
											// depth textures), 0 otherwise (no depth-aware outline)
uniform sampler2D u_scene_depth_texture;	// full screen depth texture of the scene
uniform sampler2D u_outline_depth_texture;	// depth texture of the selected object, 
											// i.e. where the outline mask > 0
uniform float u_outline_relative_bias;		// the selected surface must be nearer than the scene behind the outline
											// by this fraction of its distance (so that touching surfaces do not flicker)
uniform float u_near_plane;					// near and far planes of the camera, which turn the depths
uniform float u_far_plane;					// of the depth textures into distances from the camera

// one step of the 24-bit depth textures: the depths of the selected object and of the scene must differ by a few of them, so
// that the precision of the buffer (coarse far from the camera) cannot decide whether the outline is drawn
const float DEPTH_STEP = 1.0 / 16777215.0;
const float MIN_DEPTH_STEPS = 4.0;

// screen debug mode parameters to control the rendering mode
uniform Screen_Debug_Params u_screen_debug_params;

// G-buffer of deferred shading, bound only in the G-buffer views (see resources/shaders/include/gbuffer.glsl): the position, the
// normal, the albedo, and the specular color with the shininess, in view space, and the depth
uniform sampler2D u_gbuffer_position;		// xyz: position, w: 1 where a surface was written, 0 elsewhere
uniform sampler2D u_gbuffer_normal;
uniform sampler2D u_gbuffer_albedo;
uniform sampler2D u_gbuffer_specular;		// rgb: specular color, a: shininess
uniform sampler2D u_gbuffer_depth;
uniform vec2 u_gbuffer_visible_depths;		// distances to the nearest and the farthest drawn point, which the position and depth
											// views are scaled to

// the Forward and Deferred Difference view: the frame drawn forward (bound only in that view; the screen texture holds the frame
// drawn with deferred shading), and the factor that the difference is multiplied by, so that the small differences can be seen
uniform sampler2D u_comparison_texture;
uniform float u_difference_amplification;

// the Render Path view: the pixels that the transparent objects cover, which write no depth (bound only in that view)
uniform sampler2D u_transparent_coverage;	// r: 0 where a transparent object is drawn, 1 elsewhere
uniform bool u_has_transparent_coverage;	// whether it is bound

// the Shadow Map view: the shadow maps of the directional lights, a layer for each one, read as the depths that they store, from 0
// near the light to 1 far from it and where nothing was drawn (bound only in that view), and the layer to show (-1 for none)
uniform sampler2DArray u_shadow_maps;
uniform int u_shadow_map_layer;

// first G-buffer view, and the overview: a grid of GBUFFER_OVERVIEW_SIZE x GBUFFER_OVERVIEW_SIZE tiles with the final image and
// each view, row by row from the top-left tile (the names of the tiles are given by Renderer::get_gbuffer_overview_tile_name)
const int FIRST_GBUFFER_MODE = 5;
const int GBUFFER_OVERVIEW_MODE = 11;
const int GBUFFER_OVERVIEW_SIZE = 3;
const int GBUFFER_VIEW_COUNT = 6;			// position, normal, albedo, specular, shininess, and depth
// color of the pixels without a surface in the views of the G-buffer, of the empty tiles, and of the lines between the tiles
const vec3 NO_SURFACE_COLOR = vec3(0.0);
const vec3 EMPTY_TILE_COLOR = vec3(0.12);
const vec3 TILE_LINE_COLOR = vec3(0.5);
// highest shininess of the shininess view (white), which shows log2(1 + shininess) / log2(1 + MAX_VIEW_SHININESS)
const float MAX_VIEW_SHININESS = 2047.0;
// the Render Path view: the final image in grey, tinted by the path that drew each pixel (through the G-buffer, forward, or
// nothing but the sky or the clear color), with a little of the grey kept in the dark parts so that the shapes stay visible;
// diagonal lines of another color, TRANSPARENT_LINE_WIDTH pixels wide in each TRANSPARENT_LINE_PERIOD, mark the transparent
// objects, which are drawn forward too, and leave the color of what is behind them between the lines (a mix would hide it)
const int RENDER_PATH_MODE = 12;
const vec3 DEFERRED_PATH_COLOR = vec3(0.2, 0.9, 0.3);
const vec3 FORWARD_PATH_COLOR = vec3(1.0, 0.55, 0.1);
const vec3 NO_SURFACE_PATH_COLOR = vec3(0.3, 0.5, 1.0);
const vec3 TRANSPARENT_PATH_COLOR = vec3(1.0, 0.2, 0.9);
const float TRANSPARENT_LINE_PERIOD = 16.0;
const float TRANSPARENT_LINE_WIDTH = 4.0;
const float RENDER_PATH_MIN_BRIGHTNESS = 0.3;
const int PATH_DIFFERENCE_MODE = 13;
// the Shadow Map view: the brightness of the farthest objects from the light, below white, which is where there are none
const int SHADOW_MAP_MODE = 14;
const float MAX_SHADOW_MAP_BRIGHTNESS = 0.8;

// Returns the color of a view of the G-buffer (0: position, 1: normal, 2: albedo, 3: specular, 4: shininess, 5: depth) at the
// given texture coordinates
vec3 gbuffer_view(int view, vec2 uv);

// Returns the color of the G-buffer overview at the given texture coordinates of the scene viewport
vec3 gbuffer_overview(vec2 uv);

// Returns the color of the Render Path view at the given texture coordinates of the scene viewport
vec3 render_path_view(vec2 uv);

// Returns the color of the Forward and Deferred Difference view at the given texture coordinates of the scene viewport
vec3 path_difference_view(vec2 uv);

// Returns the color of the Shadow Map view at the given texture coordinates of the scene viewport
vec3 shadow_map_view(vec2 uv);

// Creates a grid overlay on the UV coordinates with the screen size and specified parameters
vec3 grid(vec2 uv, int grid_line_count, float grid_line_thickness, vec3 grid_bg_color, vec3 grid_line_color);

// Helper to decode id from raw encoded RGB (must mirror picking.frag.glsl)
uint decode_id(vec3 c);

// Creates a pseudo-random color in [0,1] from an integer id by hashing it (must mirror picking.frag.glsl)
vec3 hash_id(uint id);

// Boosts the brightness of dark colors using a gamma correction
vec3 boost(vec3 c);

// Outputs the outline mask value at the given UV coordinates (1.0 = inside object silhouette, 0.0 = outside)
float sample_mask(vec2 uv);

// Returns the distance from the camera, along its direction, of a depth of the depth textures (from 0 at the near plane to 1 at
// the far plane, which is not linear in the distance)
float linear_depth(float depth);

// Returns true if the selected object, at the given depth, is in front of the scene at the given depth, so that the outline is
// drawn there (and not over what hides the object)
bool is_in_front(float selected_depth, float scene_depth);

void main()
{
	vec4 base_color;

	if (u_screen_debug_params.debug_mode == 0)
	{ // normal rendering: sample the screen texture
		base_color		= texture(u_screen_texture, v_tex_coords);
		base_color.a	= 1.0; // ensure alpha is 1.0 to prevent transparency issues
	}
	else if (u_screen_debug_params.debug_mode == 1)
	{ // inverted color rendering: sample the screen texture and invert the color
		vec4 color	= texture(u_screen_texture, v_tex_coords);
		base_color	= vec4(1.0 - color.rgb, 1.0);
	}
	else if (u_screen_debug_params.debug_mode == 2)
	{ // picking color rendering: sample the screen texture and decode the id to a unique color per object
		vec3 raw	= texture(u_screen_texture, v_tex_coords).rgb; // raw encoded id color from picking pass
		uint id		= decode_id(raw); // decode the id (0 = no object)
		if (id == 0)
		{ 
			// if no object, render black
			base_color = vec4(0.0, 0.0, 0.0, 1.0);
		}
		else
		{ 
			// if object, render a boosted color based on the hashed id to get a unique but consistent
			// color for each object
			vec3 hashed = boost(hash_id(id)); // boost to make dark colors more visible
			base_color	= vec4(hashed, 1.0);
		}
	}
	else if (u_screen_debug_params.debug_mode == 3)
	{ // solid color rendering: use the solid color specified in the debug mode parameters
		base_color = vec4(u_screen_debug_params.solid_color, 1.0);
	}
	else if (u_screen_debug_params.debug_mode == 4)
	{ // grid overlay rendering: create a grid overlay on the UV coordinates with the specified parameters
		int count		= max(u_screen_debug_params.grid_line_count, 1); // at least 1 line
		float thickness = max(u_screen_debug_params.grid_line_thickness, 1.0f); // at least 1 px thickness
		// compute the grid color based on the texture coords as UV coords and other parameters
		vec3 color		= grid(v_tex_coords, count, thickness, 
							   u_screen_debug_params.grid_bg_color, u_screen_debug_params.grid_line_color);
		base_color		= vec4(color, 1.0);
	}
	else if (u_screen_debug_params.debug_mode >= FIRST_GBUFFER_MODE &&
			 u_screen_debug_params.debug_mode < FIRST_GBUFFER_MODE + GBUFFER_VIEW_COUNT)
	{ // a view of the G-buffer: one of its attachments, or its depth
		base_color = vec4(gbuffer_view(u_screen_debug_params.debug_mode - FIRST_GBUFFER_MODE, v_tex_coords), 1.0);
	}
	else if (u_screen_debug_params.debug_mode == GBUFFER_OVERVIEW_MODE)
	{ // the G-buffer overview: the final image and every view of the G-buffer, side by side
		base_color = vec4(gbuffer_overview(v_tex_coords), 1.0);
	}
	else if (u_screen_debug_params.debug_mode == RENDER_PATH_MODE)
	{ // the final image tinted by the path that drew each pixel
		base_color = vec4(render_path_view(v_tex_coords), 1.0);
	}
	else if (u_screen_debug_params.debug_mode == PATH_DIFFERENCE_MODE)
	{ // the difference of the frame drawn forward and with deferred shading
		base_color = vec4(path_difference_view(v_tex_coords), 1.0);
	}
	else if (u_screen_debug_params.debug_mode == SHADOW_MAP_MODE)
	{ // the shadow map of a directional light
		base_color = vec4(shadow_map_view(v_tex_coords), 1.0);
	}
	else
	{ // unrecognized debug_mode: default to black solid color
		base_color = vec4(0.0, 0.0, 0.0, 1.0);
	}

	// if no outline is not present, invalid, or the debug mode does not support it
	// (i.e. all the modes except normal rendering and inverted colors), just output the base color as is
	if (u_has_outline == 0 || u_outline_thickness <= 0 || u_screen_debug_params.debug_mode >= 2)
		FragColor = base_color;

	// outline rendering: apply an outline effect based on the outline mask in the alpha channel
	float mask = sample_mask(v_tex_coords); // sample the outline mask at the current pixel

	// only draw outline on pixels outside the object silhouette (outside edge outline)
	if (mask > 0.0)
	{ // if inside the object silhouette: output the base color as is and return early
		FragColor = base_color;
		return;
	}

	// compute the outline by checking the surrounding pixels within the outline thickness radius
	vec2 texel = 1.0 / u_screen_size;	// size of one texel in UV coordinates
	int radius = u_outline_thickness;	// outline radius in pixels

	// check the surrounding pixels in a square area of (2 * radius + 1) x ( 2 * radius + 1)
	bool edge = false; // flag to indicate if an edge pixel is found in the surrounding area
	for (int dy = -radius; dy <= radius && !edge; ++dy)
	{ // break the outer loop if an edge pixel is found
		for (int dx = -radius; dx <= radius; ++dx)
		{ // check each pixel in the square area
			vec2 offset = vec2(float(dx), float(dy)) * texel; // offset in UV coordinates
			if (sample_mask(v_tex_coords + offset) > 0.0) // sample the outline mask at the offset position
			{ // if any surrounding pixel is inside the object silhouette, mark as edge
				edge = true;
				break; // break the inner loop, since we only need one edge pixel
			}
		}
	}

	// output the depth-aware outline color if an edge pixel was found, otherwise output the base color
	if (edge)
	{ // depth-aware: only draw outline if selected surface is in front of current pixel's scene depth
		if (u_has_depth_textures == 1)
		{ // if depth textures are available, perform depth-aware outline rendering
			// sample the scene depth at the current pixel
			float scene_depth		= texture(u_scene_depth_texture, v_tex_coords).r;
			// find representative depth of selected object near the edge,
			// sampling again in a small neighborhood around the pixel 
			// and picking the minimum (closest) depth, where the outline mask > 0
			float selected_depth	= 1.0; // initialize to far plane depth (1.0 in [0,1] depth range)
			// search in a smaller radius to avoid bleeding of the outline depth
			for (int dy = -radius; dy <= radius; ++dy)
			{ // loop over y offsets
				for (int dx = -radius; dx <= radius; ++dx)
				{ // loop over x offsets
					vec2 offset			= vec2(float(dx), float(dy)) * texel; // offset in UV coordinates
					// sample the outline mask at the offset pos to check if inside the object silhouette
					float outline_mask	= sample_mask(v_tex_coords + offset);
					if (outline_mask > 0.0)
					{ // if inside the object silhouette, sample the selected object depth texture
						float depth		= texture(u_outline_depth_texture, v_tex_coords + offset).r;
						selected_depth	= min(selected_depth, depth); // keep the minimum (closest) depth
					}
				}
			}
			// draw outline only if selected surface is in front of the scene, otherwise draw the base color
			if (is_in_front(selected_depth, scene_depth))
				FragColor = vec4(u_outline_color, 1.0);
			else
				FragColor = base_color;
		}
		else // fallback if depth textures are unavailable
			FragColor = vec4(u_outline_color, 1.0);
	}
	else
		FragColor = base_color;
}

vec3 grid(vec2 uv, int grid_line_count, float grid_line_thickness, vec3 grid_bg_color, vec3 grid_line_color)
{
	// convert UV coordinates to pixels using the screen size
	vec2 pixel_coords	= uv * u_screen_size;

	// calculate the cell size in pixels (non-integer values are allowed)
	float cell_width	= u_screen_size.x / float(grid_line_count);
	float cell_height	= u_screen_size.y / float(grid_line_count);
	// calculate the position within the cell in pixels
	float cell_pos_x	= mod(pixel_coords.x, cell_width);
	float cell_pos_y	= mod(pixel_coords.y, cell_height);

	// compute the distance to the nearest vertical/horizontal grid line
	float dist_to_vert_line = min(cell_pos_x, cell_width - cell_pos_x);
	float dist_to_hor_line	= min(cell_pos_y, cell_height - cell_pos_y);
	float dist_to_line		= min(dist_to_vert_line, dist_to_hor_line);

	// ensure at least 0.5 pixel half-thickness (i.e. 1 pixel full thickness)
	float half_thickness	= max(grid_line_thickness * 0.5, 0.5);

	// anti-alias the grid lines based on the derivative of the pixel coordinates
	float as_smoothness = 1.0;
	float mask			= 1.0 - smoothstep(half_thickness - as_smoothness,
						half_thickness + as_smoothness, dist_to_line);

	// mix the background color and the line color based on the mask (ensure the mask is between 0 and 1)
	return mix(grid_bg_color, grid_line_color, clamp(mask, 0.0, 1.0));
}

uint decode_id(vec3 c)
{
	uint r = uint(round(c.r * 255.0));
	uint g = uint(round(c.g * 255.0));
	uint b = uint(round(c.b * 255.0));
	return r | (g << 8) | (b << 16);
}

vec3 hash_id(uint id)
{
	uint hash = id;
	hash	^= hash >> 16;
	hash	*= 0x7feb352dU;
	hash	^= hash >> 15;
	hash	*= 0x846ca68bU;
	hash	^= hash >> 16;
	uint r	= (hash      ) & 0xFFu;
	uint g	= (hash >>  8) & 0xFFu;
	uint b	= (hash >> 16) & 0xFFu;
	return vec3(r, g, b) / 255.0;
}

vec3 boost(vec3 c)
{
	return pow(c, vec3(0.8)); // 0.8 gamma = brighten dark colors
}

vec3 gbuffer_view(int view, vec2 uv)
{
	// the depths of the drawn objects, which the depth and the blue of the position are scaled to, and the range of the x and y of
	// the position (the farthest depth)
	float nearest	= u_gbuffer_visible_depths.x;
	float farthest	= max(u_gbuffer_visible_depths.y, nearest + 1e-4);
	float range		= farthest;

	// the depth is written wherever a surface is, and is 1 (the far plane) elsewhere: near is dark, far is light
	if (view == 5)
	{
		float distance = linear_depth(texture(u_gbuffer_depth, uv).r);
		return vec3(clamp((distance - nearest) / (farthest - nearest), 0.0, 1.0));
	}

	// the other views show nothing where no surface was written (the w of the position is 1 where one was)
	vec4 position = texture(u_gbuffer_position, uv);
	if (position.w < 0.5)
		return NO_SURFACE_COLOR;

	if (view == 0) // red: left to right, green: bottom to top, blue: near to far (the camera looks down -z)
		return clamp(vec3(0.5 + 0.5 * position.xy / range, (-position.z - nearest) / (farthest - nearest)), 0.0, 1.0);
	if (view == 1) // the normal, from -1..1 to 0..1 (red: right, green: up, blue: towards the camera)
		return normalize(texture(u_gbuffer_normal, uv).xyz) * 0.5 + 0.5;
	if (view == 2)
		return texture(u_gbuffer_albedo, uv).rgb;
	if (view == 3)
		return texture(u_gbuffer_specular, uv).rgb;
	if (view == 4) // grey on a logarithmic scale, so that the usual values (from 2 to a few hundreds) can be told apart
		return vec3(clamp(log2(1.0 + texture(u_gbuffer_specular, uv).a) / log2(1.0 + MAX_VIEW_SHININESS), 0.0, 1.0));
	return NO_SURFACE_COLOR;
}

vec3 gbuffer_overview(vec2 uv)
{
	// the tile of the pixel (its row counted from the top) and the coordinates within it
	vec2 grid		= uv * float(GBUFFER_OVERVIEW_SIZE);
	int column		= min(int(grid.x), GBUFFER_OVERVIEW_SIZE - 1);
	int row_from_bottom	= min(int(grid.y), GBUFFER_OVERVIEW_SIZE - 1);
	int row			= GBUFFER_OVERVIEW_SIZE - 1 - row_from_bottom;
	vec2 tile_uv	= grid - vec2(float(column), float(row_from_bottom));

	// a line of one pixel between the tiles: on the left edge of every column but the first, and on the top edge of every row
	// but the first (OpenGL counts the pixels from the bottom)
	vec2 tile_size	= u_screen_size / float(GBUFFER_OVERVIEW_SIZE);
	vec2 to_edge	= tile_uv * tile_size;
	if ((column > 0 && to_edge.x < 1.0) || (row > 0 && to_edge.y >= tile_size.y - 1.0))
		return TILE_LINE_COLOR;

	// the final image first, then each view of the G-buffer, and empty tiles after them
	int tile = row * GBUFFER_OVERVIEW_SIZE + column;
	if (tile == 0)
		return texture(u_screen_texture, tile_uv).rgb;
	if (tile <= GBUFFER_VIEW_COUNT)
		return gbuffer_view(tile - 1, tile_uv);
	return EMPTY_TILE_COLOR;
}

vec3 render_path_view(vec2 uv)
{
	// the depth of the frame and the depth of the G-buffer, which holds the surfaces of the objects that it can draw (copied into
	// the frame with deferred shading, or drawn after the frame without it): a surface drawn through the G-buffer has the same
	// depth in both (within the precision of the depth textures), a forward object in front of it a smaller depth in the frame,
	// and the sky or the clear color the far plane
	float scene_depth	= texture(u_scene_depth_texture, uv).r;
	float gbuffer_depth	= texture(u_gbuffer_depth, uv).r;
	vec3 tint			= DEFERRED_PATH_COLOR;
	if (scene_depth >= 1.0)
		tint = NO_SURFACE_PATH_COLOR;
	else if (scene_depth + MIN_DEPTH_STEPS * DEPTH_STEP < gbuffer_depth)
		tint = FORWARD_PATH_COLOR;

	// transparent objects write no depth, so the tint is the one of what is behind them: diagonal lines mark them over it
	if (u_has_transparent_coverage && texture(u_transparent_coverage, uv).r < 0.5 &&
		mod(gl_FragCoord.x + gl_FragCoord.y, TRANSPARENT_LINE_PERIOD) < TRANSPARENT_LINE_WIDTH)
		tint = TRANSPARENT_PATH_COLOR;

	// the brightness of the final image (as perceived), which shades the tint
	float brightness = dot(texture(u_screen_texture, uv).rgb, vec3(0.299, 0.587, 0.114));
	return tint * mix(RENDER_PATH_MIN_BRIGHTNESS, 1.0, clamp(brightness, 0.0, 1.0));
}

vec3 path_difference_view(vec2 uv)
{
	// the difference of each channel between the frame drawn with deferred shading and the frame drawn forward, multiplied (a
	// difference of 1 of 255 becomes u_difference_amplification of 255): black where the two are equal
	vec3 deferred	= texture(u_screen_texture, uv).rgb;
	vec3 forward	= texture(u_comparison_texture, uv).rgb;
	return clamp(abs(deferred - forward) * u_difference_amplification, 0.0, 1.0);
}

vec3 shadow_map_view(vec2 uv)
{
	// the map is a square: the largest one that fits in the scene viewport, in its center
	float side	= min(u_screen_size.x, u_screen_size.y);
	vec2 map_uv	= 0.5 + (uv - 0.5) * u_screen_size / side;
	if (u_shadow_map_layer < 0 || any(lessThan(map_uv, vec2(0.0))) || any(greaterThanEqual(map_uv, vec2(1.0))))
		return EMPTY_TILE_COLOR;

	// the depth grows evenly with the distance along the light (the projection of the map has no perspective)
	float depth = texture(u_shadow_maps, vec3(map_uv, float(u_shadow_map_layer))).r;
	return depth < 1.0 ? vec3(depth * MAX_SHADOW_MAP_BRIGHTNESS) : vec3(1.0);
}

float sample_mask(vec2 uv)
{
	return texture(u_outline_mask_texture, uv).r;
}

float linear_depth(float depth)
{
	float ndc_z = depth * 2.0 - 1.0; // the depth in normalized device coordinates (from -1 to 1)
	return 2.0 * u_near_plane * u_far_plane / (u_far_plane + u_near_plane - ndc_z * (u_far_plane - u_near_plane));
}

bool is_in_front(float selected_depth, float scene_depth)
{
	// nothing was drawn there, or only the sky (which is drawn at the far plane): the object is in front of it, however close it
	// is to the far plane (a fixed bias in depth would hide the outline of an object near the far plane, where the depth is
	// close to 1 even for objects far apart)
	if (scene_depth >= 1.0)
		return true;

	// the two depths must differ by more than the precision of the depth textures
	if (selected_depth + MIN_DEPTH_STEPS * DEPTH_STEP >= scene_depth)
		return false;

	// the distances are compared, so that the bias is the same fraction of the distance at any depth
	return linear_depth(selected_depth) * (1.0 + u_outline_relative_bias) < linear_depth(scene_depth);
}
