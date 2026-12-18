/*=====================================================================
TerrainScattering.h
-------------------
Copyright Glare Technologies Limited 2023 -
=====================================================================*/
#pragma once


#include "OpenGLEngine.h"
#include "PhysicsObject.h"
#include <graphics/NonZeroMipMap.h>
#include <graphics/ImageMapUInt1.h>
#include "../utils/RefCounted.h"
#include "../utils/Reference.h"
#include "../utils/Array2D.h"
#include "../utils/StackAllocator.h"
#include "../maths/Matrix4f.h"
#include "../maths/vec3.h"
#include "../maths/vec2.h"
class OpenGLEngine;
class OpenGLShader;
class OpenGLMeshRenderData;
class VertexBufferAllocator;
class PhysicsWorld;
class BiomeManager;
class TerrainSystem;
class PBO;
struct __GLsync;
typedef struct __GLsync *GLsync;


/*=====================================================================
TerrainScattering
-----------------
Code for scattering trees, grass and other vegetation over a terrain.

There are a bunch of grids containing chunks:

Grid of LargeTreeChunk: Each LargeTreeChunk contains a list of tree positions in that chunk, plus an imposter GLObject that contains multiple tree imposter quads.

Grid of SmallTreeObjectChunk: Each SmallTreeObjectChunk contains a list of individual tree GLObjects and physics objects.

grid_scatters: 
A vector of GridScatters, each of which contains a grid of GridScatterChunks, each of which contain a single grass imposter GLObject 
that contains multiple grass clump imposter quads.
Each GridScatter has a different density and chunk width.
=====================================================================*/
class TerrainScattering : public RefCounted
{
public:
	GLARE_ALIGNED_16_NEW_DELETE

	TerrainScattering();
	~TerrainScattering();

	void init(const std::string& base_dir_path, TerrainSystem* terrain_system, OpenGLEngine* opengl_engine, PhysicsWorld* physics_world, BiomeManager* biome_manager, const Vec3d& campos, glare::StackAllocator& bump_allocator, bool low_memory_mode);

	void shutdown();

	void rebuild();

	void invalidateVegetationMap(const js::AABBox& aabb_ws);

	void updateCampos(const Vec3d& campos, glare::StackAllocator& bump_allocator);

	std::string getDiagnostics() const;

	
	// Needs to be same as PrecomputedPoint in build_imposters_compute_shader.glsl
	struct PrecomputedPoint
	{
		Vec2f uv;
		float scale_factor;
		float rot;
	};

	struct VegetationLocationInfo
	{
		Vec4f pos;
		float scale;
	};

	// Contains a list of tree positions in that chunk, plus an imposter GLObject that contains multiple tree imposter quads.
	struct LargeTreeChunk
	{
		LargeTreeChunk() : valid(true) {} 

		js::Vector<VegetationLocationInfo, 16> locations;
		GLObjectRef imposters_gl_ob;
		bool valid;
	};


	// Contains a list of individual tree GLObjects and physics objects.
	struct SmallTreeObjectChunk
	{
		SmallTreeObjectChunk() : valid(true) {}

		js::Vector<GLObjectRef, 16> gl_obs;
		js::Vector<PhysicsObjectRef, 16> physics_obs;
		bool valid;
	};


	struct GrassChunk
	{
		GLObjectRef grass_gl_ob;
	};

	struct NearGrassChunk
	{
		GLObjectRef grass_gl_ob;
	};


	struct GridScatterChunk
	{
		GridScatterChunk() : valid(true) {}

		GLObjectRef imposters_gl_ob;
		bool valid;
	};
	struct GridScatter : public RefCounted
	{
		GridScatter()
		:	last_centre(0, 0), any_chunk_invalidated(false), use_wind_vert_shader(false)
		{}

		Array2D<GridScatterChunk> chunks;
		Vec2i last_centre;
		bool any_chunk_invalidated; // Are there one or more chunks that have been invalidated?
		float chunk_width;
		int grid_res;

		bool use_wind_vert_shader;

		float begin_fade_in_distance;
		float end_fade_in_distance;
		float begin_fade_out_distance;
		float end_fade_out_distance;
		OpenGLTextureRef imposter_texture;
		OpenGLTextureRef imposter_normal_map;

		float density;
		float base_scale;
		float imposter_width_over_height;

		js::Vector<PrecomputedPoint, 16> precomputed_points;

		Reference<SSBO> precomputed_points_ssbo;
	};



private:
	void updateCamposForGridScatter(const Vec3d& campos, glare::StackAllocator& bump_allocator, GridScatter& grid_scatter);
	void makeTreeChunk(int chunk_x_index, int chunk_y_index, glare::StackAllocator& bump_allocator, LargeTreeChunk& chunk);
	//void makeGrassChunk(int chunk_x_index, int chunk_y_index, glare::BumpAllocator& bump_allocator, GrassChunk& chunk);
	//void makeNearGrassChunk(int chunk_x_index, int chunk_y_index, glare::BumpAllocator& bump_allocator, NearGrassChunk& chunk);
	void makeGridScatterChunk(int chunk_x_index, int chunk_y_index, glare::StackAllocator& bump_allocator, GridScatter& grid_scatter, GridScatterChunk& chunk);
	void updateGridScatterChunkWithComputeShader(int chunk_x_index, int chunk_y_index, GridScatter& grid_scatter, GridScatterChunk& chunk);

	void buildPrecomputedPoints(float chunk_w_m, float density, glare::StackAllocator& bump_allocator, js::Vector<PrecomputedPoint, 16>& precomputed_points);
	GLObjectRef buildVegLocationsAndImposterGLOb(int chunk_x_index, int chunk_y_index, float chunk_w_m, float density, float base_scale, float imposter_width_over_height, glare::StackAllocator& bump_allocator, js::Vector<PrecomputedPoint, 16>* precomputed_points, js::Vector<VegetationLocationInfo, 16>& locations_out);
	GLObjectRef makeUninitialisedImposterGLOb(glare::StackAllocator& bump_allocator, const js::Vector<PrecomputedPoint, 16>& precomputed_points);

	void buildVegLocationInfo(int chunk_x_index, int chunk_y_index, float chunk_w_m, float density, float base_scale, glare::StackAllocator& bump_allocator, js::Vector<VegetationLocationInfo, 16>& locations_out);
	//void buildVegLocationInfoWithPrecomputedPoints(int chunk_x_index, int chunk_y_index, float chunk_w_m, float density, float base_scale, glare::BumpAllocator& bump_allocator, js::Vector<PrecomputedPoint, 16>& points, js::Vector<VegetationLocationInfo, 16>& locations_out);
	void rebuildDetailMaskMapSection(int section_x, int section_y);
	struct DetailMaskMapSection;
	void startDetailMaskReadback(DetailMaskMapSection& section);
	bool tryFinishDetailMaskReadback(DetailMaskMapSection& section);
	void discardDetailMaskReadback(DetailMaskMapSection& section);
	void invalidateAllChunks();
	void invalidateLargeTreeChunks(int start_x, int start_y, int end_x, int end_y);
	void invalidateTreeObChunksForLargeTreeChunks(int start_x, int start_y, int end_x, int end_y);
	void invalidateTreesUsingDetailMaskSection(int section_x, int section_y);
	void invalidateGridScatterChunksUsingDetailMaskSection(int section_x, int section_y);
	static void invalidateGridScatterChunks(GridScatter& grid_scatter, int start_x, int start_y, int end_x, int end_y);

	GLARE_DISABLE_COPY(TerrainScattering);

	TerrainSystem* terrain_system;
	OpenGLEngine* opengl_engine;
	PhysicsWorld* physics_world;
	BiomeManager* biome_manager;
	
	// Grid of LargeTreeChunk: Each LargeTreeChunk contains a list of tree positions in that chunk, plus an imposter GLObject that contains multiple tree imposter quads.
	Array2D<LargeTreeChunk> large_tree_chunks;
	int last_centre_x, last_centre_y;
	bool any_large_tree_chunk_invalidated; // Are there one or more large tree chunks that have been invalidated?

	int num_imposter_obs_inserted;
	
	// Grid of SmallTreeObjectChunk: Each SmallTreeObjectChunk contains a list of individual tree GLObjects and physics objects.
	Array2D<SmallTreeObjectChunk> tree_ob_chunks;
	Vec2i last_ob_centre_i;
	bool any_tree_ob_chunk_invalidated; // Are there one or more tree object chunks that have been invalidated?

	//Array2D<GrassChunk> grass_chunks;
	//Vec2i last_grass_centre;

	//Array2D<NearGrassChunk> near_grass_chunks;
	//Vec2i last_near_grass_centre;


	// Used for grass
	std::vector<Reference<GridScatter>> grid_scatters;

	//js::Vector<VegetationLocationInfo, 16> temp_locations;

	//Reference<OpenGLMeshRenderData> grass_clump_meshdata;

	Reference<OpenGLTexture> grass_texture;
	Reference<OpenGLTexture> grass_normal_map;


	Reference<OpenGLProgram> build_imposters_prog;
	int terrain_height_map_location;
	int terrain_mask_tex_location;
	int terrain_fbm_tex_location;
	int terrain_detail_mask_tex_location;

	Reference<SSBO> chunk_info_ssbo;

	GLuint timer_query_ids[2];

	struct DetailMaskMapSection
	{
		DetailMaskMapSection();
		~DetailMaskMapSection();

		Reference<OpenGLTexture> mask_map_gl_tex;
		ImageMapUInt1 detail_mask_map;
		bool gl_tex_valid; // Has mask_map_gl_tex been rendered for the current scene?

		NonZeroMipMap non_zero_mip_map;

		// detail_mask_map and non_zero_mip_map are read back from mask_map_gl_tex asynchronously, so they lag behind it.
		bool needs_readback; // mask_map_gl_tex has been rendered, but a readback of it has not been started yet (waiting for a free PBO).
		bool cpu_map_valid; // Do detail_mask_map and non_zero_mip_map hold the results of a completed readback?  (or is_empty is set)
		bool is_empty; // Does the CPU-side map have no objects in it, so is all zero?  If so detail_mask_map and non_zero_mip_map are not used.
		// When a section is found to be empty, rendering and readback are skipped, and mask_map_gl_tex is freed.
		Reference<PBO> readback_pbo; // Non-null while a readback is in flight.
		GLsync readback_fence;
		uint64 readback_frame_num; // Value of frame_num when the readback was started.
	};

	static const int DETAIL_MASK_MAP_SECTION_RES = 8;
	DetailMaskMapSection detail_mask_map_sections[DETAIL_MASK_MAP_SECTION_RES*DETAIL_MASK_MAP_SECTION_RES];


	OpenGLTextureRef default_detail_mask_tex;

	ImageMapUInt8Ref temp_detail_mask_map; // Used for reading back PBOs when they can't be mem-mapped.

	std::vector<Reference<PBO>> free_readback_pbos; // Pool of PBOs for detail mask map readbacks that are not currently in use.

	uint64 frame_num; // Incremented every updateCampos() call.
};
