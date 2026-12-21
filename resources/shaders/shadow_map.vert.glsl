#version 450 core
layout(location = 0) in vec3 aPos;
// per-instance attribute, only used with instanced rendering: the model matrix (which takes the locations 3 to 6)
layout(location = 3) in mat4 aInstanceModel;

// Shadow maps of the directional lights (the "Shadow Map Shader"): the renderer draws the objects that cast shadows into the map
// of a light, whatever their materials are, since only their depths matter

uniform mat4 u_shadow_matrix;	// from world space to the clip space of the map (see Shadow_Projection)
uniform mat4 u_model;
uniform bool u_instanced;		// whether the model matrix comes from the per-instance attribute or from u_model

void main()
{
	mat4 model	= u_instanced ? aInstanceModel : u_model;
	gl_Position	= u_shadow_matrix * model * vec4(aPos, 1.0);
}
