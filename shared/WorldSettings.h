/*=====================================================================
WorldSettings.h
---------------
Copyright Glare Technologies Limited 2023 -
=====================================================================*/
#pragma once


#include "DependencyURL.h"
#include "TimeStamp.h"
#include "ParticleParams.h"
#include <vec3.h>
#include <vec2.h>
#include <OutStream.h>
#include <InStream.h>
#include <DatabaseKey.h>
#include <string>
#include <vector>
#include <set>
class RandomAccessInStream;
class RandomAccessOutStream;


struct TerrainSpecSection
{
	bool operator == (const TerrainSpecSection& other) const;

	int x, y; // section coordinates.  (0,0) is section centered on world origin.

	URLString heightmap_URL;
	URLString mask_map_URL;
	URLString tree_mask_map_URL;
};

struct TerrainSpec
{
	bool operator == (const TerrainSpec& other) const;

	std::vector<TerrainSpecSection> section_specs;

	URLString detail_col_map_URLs[4];
	URLString detail_height_map_URLs[4];
	URLString detail_normal_map_URLs[4]; // Same convention as WorldMaterial normal maps.  Currently only slot 3 (beach sand) is used.

	float terrain_section_width_m;
	float terrain_height_scale; // Multiplier applied to raw heightmap values. Default value is 1.
	float water_z;
	float default_terrain_z;

	static const uint32 WATER_ENABLED_FLAG = 1;
	uint32 flags;
};


struct FogWorldSettings
{
	FogWorldSettings();

	// Fog sigma_t is A exp(-B z)
	float layer_0_A;
	float layer_0_scale_height; // = 1 / B
	float layer_1_A;
	float layer_1_scale_height; // = 1 / B

	void writeToStream(RandomAccessOutStream& stream) const;
};
void readFogWorldSettingsFromStream(RandomAccessInStream& stream, FogWorldSettings& fog_settings_out);


/*=====================================================================
WorldSettings
-------------
Settings that apply to a whole world, for example the terrain heightmaps and colour maps.
=====================================================================*/
class WorldSettings
{
public:
	WorldSettings();
	~WorldSettings();

	GLARE_ALIGNED_16_NEW_DELETE

	void clear();

	// NOTE: not setting use_sRGB etc. in DependencyURLs, as this getDependencyURLSet method is just used on the server currently, which doesn't need those.
	void getDependencyURLSet(std::set<DependencyURL>& URLs_out);

	void writeToStream(OutStream& stream) const;

	void copyNetworkStateFrom(const WorldSettings& other);

	TerrainSpec terrain_spec;

	float sun_theta;
	float sun_phi;

	FogWorldSettings fog_settings;

	float water_turbidity; // [0, 1].  0 = clear ocean, 1 = coastal.  Controls water absorption and scattering.  Not part of TerrainSpec so that changing it doesn't reload the terrain.

	uint32 flags;

	static const uint32 USE_SPAWN_POINT_FLAG = 1;
	static const uint32 PRECIPITATION_ENABLED_FLAG = 2;
	static const uint32 SNOW_COVER_FLAG = 4; // Draw snow lying on upwards-facing surfaces, and don't draw grass.  Independent of precipitation.

	Vec3d spawn_point; // Default starting position for visitors.  Used if USE_SPAWN_POINT_FLAG is set in flags.

	// Rain, snow etc.  Used if PRECIPITATION_ENABLED_FLAG is set in flags.  Each client shows it with an emitter that follows its camera.
	// velocity is in world space.  num_particles can be up to MAX_NUM_PRECIPITATION_PARTICLES.
	// emit_radius is the half-width of the cube around the camera that the particles fill: they wrap around inside it as the camera moves.
	ParticleParams precipitation_particle_params;
	static const int MAX_NUM_PRECIPITATION_PARTICLES = 200000;

	DatabaseKey database_key;
	bool db_dirty; // If true, there is a change that has not been saved to the DB.

private:
	GLARE_DISABLE_COPY(WorldSettings)
};


void readWorldSettingsFromStream(InStream& stream, WorldSettings& settings);
