
in vec3 position_in;
in vec3 normal_in;
in vec2 texture_coords_0_in;

out vec3 pos_os;
out vec3 pos_cs;
out vec2 texture_coords;

#if OB_DATA_GPU_RESIDENT

	// The data for all objects is in an SSBO, and per_ob_data_index, which is set for each object drawn, selects the data for this object.
	SSBO_LAYOUT(PER_OB_VERT_DATA_SSBO_BINDING_POINT_INDEX) readonly buffer PerObjectVertUniforms
	{
		PerObjectVertUniformsStruct per_object_data_array[];
	};
	uniform int per_ob_data_index;
	#define per_object_data per_object_data_array[per_ob_data_index]

#else // else if !OB_DATA_GPU_RESIDENT:

	UBO_LAYOUT(PER_OBJECT_VERT_UBO_BINDING_POINT_INDEX) uniform PerObjectVertUniforms
	{
		PerObjectVertUniformsStruct per_object_data;
	};

#endif


void main()
{
	vec4 pos_ws_vec4 = per_object_data.model_matrix * vec4(position_in, 1.0);
	vec4 pos_cs_vec4 = view_matrix * pos_ws_vec4;
	gl_Position = proj_matrix * pos_cs_vec4;

	pos_cs = pos_cs_vec4.xyz;
	pos_os = position_in;

	texture_coords = texture_coords_0_in;
}
