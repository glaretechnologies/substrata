/*=====================================================================
WorldObject.h
-------------
Copyright Glare Technologies Limited 2016 -
=====================================================================*/
#pragma once


#include "DependencyURL.h"
#include "WorldMaterial.h"
#include "../shared/UID.h"
#include "../shared/UserID.h"
#include <utils/TimeStamp.h>
#include <utils/ThreadSafeRefCounted.h>
#include <utils/Reference.h>
#include <utils/Vector.h>
#include <utils/SharedImmutableArray.h>
#include <utils/AllocatorVector.h>
#include <utils/DatabaseKey.h>
#include <utils/STLArenaAllocator.h>
#include <maths/vec3.h>
#include <maths/Quat.h>
#include <physics/jscol_aabbox.h>
#include <indigo/DiscreteDistribution.h>
#if GUI_CLIENT
#include <opengl/OpenGLTextureKey.h>
//#include "../gui_client/MeshManager.h"
//#include <graphics/ImageMap.h>
#endif
#include <string>
#include <vector>
#include <set>
#include <new>
struct GLObject;
struct GLLight;
class PhysicsObject;
class RandomAccessInStream;
class RandomAccessOutStream;
namespace glare { class AudioSource; }
namespace glare { class FastPoolAllocator; }
namespace glare { class ArenaAllocator; }
namespace Scripting { class VehicleScript; }
class ResourceManager;
class WinterShaderEvaluator;
class SubstrataLuaScript;
class ObjectMoveToController;
class ObjectEventHandlers;
class Matrix4f;
class RayMesh;
namespace Indigo { class SceneNodeModel; }
namespace js { class AABBox; }
class WebViewData;
class BrowserVidPlayer;
struct AnimatedTexObData;
struct MeshData;
struct PhysicsShapeData;
class GLUITextView;
class UInt8ComponentValueTraits;
template <class V, class ComponentValueTraits> class ImageMap;
namespace pugi { class xml_node; }
class SharedParticleParams;


class Voxel
{
public:
	Voxel(const Vec3<int>& pos_, int mat_index_) : pos(pos_), mat_index(mat_index_) {}
	Voxel() {}

	bool operator == (const Voxel& other) const { return pos == other.pos && mat_index == other.mat_index; }
	bool operator != (const Voxel& other) const { return pos != other.pos || mat_index != other.mat_index; }

	Vec3<int> pos;
	int mat_index; // Index into materials
};


class VoxelGroup
{
public:
	// Iterate over voxels and get voxel position bounds
	js::AABBox getAABB() const;

	glare::AllocatorVector<Voxel, 16> voxels;
};


class WorldObject;
void doDestroyOb(WorldObject* ob);

// Template specialisation of destroyAndFreeOb for WorldObject.  This is called when being freed by a Reference.
// We will use this to free from the WorldState PoolMap if the object was allocated from there.
template <>
inline void destroyAndFreeOb<WorldObject>(WorldObject* ob)
{
	doDestroyOb(ob);
}


//namespace glare {
//	template <class A, class B, class C> class PoolMap;
//}
struct UIDHasher;


struct ObScatteringInfo : public ThreadSafeRefCounted
{
	js::AABBox aabb_ws;
	Reference<RayMesh> raymesh; // for list of triangles
	DiscreteDistribution uniform_dist; // Used for sampling a point on the object surface uniformly wrt. surface area.
	float total_surface_area; // Total surface area of mesh
};


#if 0
struct InstanceInfo
{
	~InstanceInfo();

	GLARE_ALIGNED_16_NEW_DELETE

#if GUI_CLIENT
	// Instances are drawn with OpenGL instancing, so don't need their own opengl object.
	Reference<PhysicsObject> physics_object;

	int instance_index;
	int num_instances; // number of instances of the prototype object that this is object is an instance of.

	Reference<WinterShaderEvaluator> script_evaluator;

	WorldObject* prototype_object; // This is the object this instance is an instance of.

	Vec3d pos;
	Vec3f axis;
	float angle;
	Vec3f scale;
	Vec4f translation; // As computed by a script.  Translation from current position in pos.
#endif
};
#endif


/*=====================================================================
WorldObject
-----------

=====================================================================*/
class WorldObject // : public ThreadSafeRefCounted
{
public:
	WorldObject() noexcept;
	~WorldObject();

	GLARE_ALIGNED_16_NEW_DELETE

	// For placement new in PoolMap:
#if __cplusplus >= 201703L
	void* operator new  (size_t size, std::align_val_t alignment, void* ptr) { return ptr; }
	void* operator new  (size_t size, void* ptr) { return ptr; }
#else
	void* operator new  (size_t size, void* ptr) { return ptr; }
#endif

	struct GetLODModelURLOptions
	{
		GetLODModelURLOptions(bool get_optimised_mesh_, int opt_mesh_version_) : get_optimised_mesh(get_optimised_mesh_), opt_mesh_version(opt_mesh_version_), allocator(nullptr) {}
		bool get_optimised_mesh;
		int opt_mesh_version;
		glare::ArenaAllocator* allocator;
	};

	static URLString getLODModelURLForLevel(const URLString& base_model_url, int model_min_lod_level, int level, const GetLODModelURLOptions& options);
	// Identifies _lod1 etc. suffix.  Returns -1 for URLs without a _lodN suffix: such a URL is the model at the minimum LOD level of the object using it,
	// which is -1 or 0 depending on the object's MIN_MODEL_LOD_LEVEL_IS_NEGATIVE_1 flag.  Resolve with myMax(level, ob->minModelLODLevel()).
	static int getLODLevelForURL(const URLString& URL);
	static URLString getLODLightmapURLForLevel(const URLString& base_lightmap_url, int level, glare::ArenaAllocator* allocator);
#if GUI_CLIENT
	static OpenGLTextureKey getLODLightmapPathForLevel(const OpenGLTextureKey& base_lightmap_path, int level);
#endif
	static URLString makeOptimisedMeshURL(const URLString& base_model_url, int model_min_lod_level, int lod_level, bool get_optimised_mesh, int opt_mesh_version, glare::ArenaAllocator* allocator = nullptr);

	inline int getLODLevel(const Vec3d& campos) const;
	inline int getLODLevel(const Vec4f& campos) const;
	inline float getBiasedProjectedLength(const Vec3d& campos) const; // Just for diagnostics
	inline float getMaxDistForLODLevel(int level);
	inline int getLODLevel(float cam_to_ob_d2) const;

	// Sometimes we are not interested in all dependencies, such as lightmaps.  So make returning those optional.
	struct GetDependencyOptions
	{
		GetDependencyOptions() : include_lightmaps(true), tex_format_prefs(/*use_basis=*/true, /*use_bc13_ktx2=*/false), get_optimised_mesh(false), opt_mesh_version(-1), allocator(nullptr) {}
		bool include_lightmaps;
		TextureFormatPreferences tex_format_prefs;
		bool get_optimised_mesh;
		int opt_mesh_version;
		glare::ArenaAllocator* allocator;
	};
	void appendDependencyURLs(int ob_lod_level, const GetDependencyOptions& options, DependencyURLVector& URLs_out) const;
	void appendDependencyURLsForAllLODLevels(const GetDependencyOptions& options, DependencyURLVector& URLs_out) const;
	void appendDependencyURLsBaseLevel(const GetDependencyOptions& options, DependencyURLVector& URLs_out) const;

	

	void getDependencyURLSet(int ob_lod_level, const GetDependencyOptions& options, DependencyURLSet& URLS_out) const;
	void getDependencyURLSetForAllLODLevels(const GetDependencyOptions& options, DependencyURLSet& URLS_out) const;
	void getDependencyURLSetBaseLevel(const GetDependencyOptions& options, DependencyURLSet& URLS_out) const;

	void convertLocalPathsToURLS(ResourceManager& resource_manager);

	void getInterpolatedTransform(double cur_time, Vec3d& pos_out, Quatf& rot_out) const;
	void setTransformAndHistory(const Vec3d& pos, const Vec3f& axis, float angle);
	void setPosAndHistory(const Vec3d& pos);
	inline bool isCollidable() const;
	inline void setCollidable(bool c);
	inline bool isDynamic() const;
	inline void setDynamic(bool c);
	inline bool isSensor() const;
	inline void setIsSensor(bool c);
	inline bool isEphemeralScriptCreated() const;

	// Sets the bits in CLIENT_SETTABLE_FLAGS from client_flags, and leaves all other bits unchanged.
	inline void setAllowedFlagsFromClient(uint32 client_flags);

	enum PhysicsShapeType
	{
		PhysicsShapeType_auto, // Automatically choose a good collision shape type for the object.  Currently always picks tri-mesh. (apart from dynamic objects which use convex-hull)
		PhysicsShapeType_tri_mesh,
		PhysicsShapeType_convex_hull,
		PhysicsShapeType_box // object-space axis-aligned bounding box.
	};

	inline PhysicsShapeType getPhysicsShapeType() const;
	inline void setPhysicsShapeType(PhysicsShapeType t);


	size_t getTotalMemUsage() const;

	static int getLightMapSideResForAABBWS(const js::AABBox& aabb_ws);

	static Reference<glare::SharedImmutableArray<uint8> > compressVoxelGroup(const VoxelGroup& group);
	static void decompressVoxelGroup(const uint8* compressed_data, size_t compressed_data_len, glare::Allocator* mem_allocator, VoxelGroup& group_out);
	void compressVoxels();
	void decompressVoxels();
	void clearDecompressedVoxels();

	//VoxelGroup& getDecompressedVoxelGroup() { return voxel_group; }
	const VoxelGroup& getDecompressedVoxelGroup() const { return voxel_group; }
	      glare::AllocatorVector<Voxel, 16>& getDecompressedVoxels()       { return voxel_group.voxels; }
	const glare::AllocatorVector<Voxel, 16>& getDecompressedVoxels() const { return voxel_group.voxels; }

	      Reference<glare::SharedImmutableArray<uint8> > getCompressedVoxels()       { return compressed_voxels; }
	const Reference<glare::SharedImmutableArray<uint8> > getCompressedVoxels() const { return compressed_voxels; }

	void setCompressedVoxels(Reference<glare::SharedImmutableArray<uint8> > v);


	void writeToStream(RandomAccessOutStream& stream) const;
	void writeToNetworkStream(RandomAccessOutStream& stream) const; // Write without version

	// restrict_changes: restrict changes to stuff clients are allowed to change.  Clients are not allowed to change creator_id etc.
	void copyNetworkStateFrom(const WorldObject& other, bool restrict_changes);

	std::string serialiseToXML(int tab_depth) const;
	static Reference<WorldObject> loadFromXMLElem(const std::string& object_file_path, bool convert_rel_paths_to_abs_disk_paths, pugi::xml_node elem); // object_file_path is used for converting relative paths to absolute.

	std::string serialiseToJSON() const; // Serialise to a compact JSON object (mirrors serialiseToXML).

	void setAABBOS(const js::AABBox& aabb_os); // Sets object-space AABB, also calls transformChanged().
	void zeroAABBOS();
	inline const js::AABBox& getAABBOS() const { return aabb_os; }
	inline       js::AABBox  getAABBWS() const;

	inline const Vec4f getCentroidWS() const { return centroid_ws; }

	inline const Matrix4f obToWorldMatrix() const;
	inline const Matrix4f worldToObMatrix() const;

	inline float getAABBWSLongestLength() const { assert(aabb_ws_longest_len >= 0); return aabb_ws_longest_len; }	// == getAABBWS().longestLength()
	inline float getBiasedAABBLength() const    { assert(biased_aabb_len >= 0);     return biased_aabb_len; }		// == getAABBWS().longestLength() * lod_bias_factor.  lod_bias_factor can be something like 2 for voxel objects to push out the transition distances a bit.

	void transformChanged(); // Rebuild centroid_ws, aabb_ws_longest_len, biased_aabb_len
	inline void doTransformChanged(const Matrix4f& ob_to_world, const Vec4f& use_scale); // Rebuild centroid_ws, aabb_ws_longest_len, biased_aabb_len
	inline void doTransformChangedIgnoreRotation(const Vec4f& position, const Vec4f& use_scale); // Rebuild centroid_ws, aabb_ws_longest_len, biased_aabb_len

	inline static size_t maxNumMaterials() { return 2048; } // There's an object in the cryptovoxels world with 1398 materials.

	// Gets Lua event_handlers.  If event_handlers is null, sets to a new ObjectEventHandlers object first. 
	Reference<ObjectEventHandlers> getOrCreateEventHandlers();

	inline int minModelLODLevel() const { return BitUtils::isBitSet(flags, MIN_MODEL_LOD_LEVEL_IS_NEGATIVE_1) ? -1 : 0; }

	enum ObjectType
	{
		ObjectType_Generic = 0,
		ObjectType_Hypercard = 1,
		ObjectType_VoxelGroup = 2,
		ObjectType_Spotlight = 3,
		ObjectType_WebView = 4,
		ObjectType_Video = 5, // A YouTube or Twitch video, or mp4 video, with video-specific UI.
		ObjectType_Text = 6, // Text displayed on a quad.  Displays the text in the content member variable.
		ObjectType_Portal = 7, // A portal to another Substrata world or another location in the current world.
		ObjectType_Seat = 8, // A seat that users can sit on
		ObjectType_GearItem = 9, // An in-world pickup representing a GearItem (NFT) that can be picked up into a user's gear inventory.
		// For ObjectType_GearItem, target_url holds the gear item name, content holds the description, and type_data.gear_item_data.gear_item_id holds the GearItem UID.
		ObjectType_Splat = 10, // A Gaussian splat cloud.  model_url points at a .sog file, which decodes to GaussianSplatData rather than a BatchedMesh.
		// ObjectType_Splat objects have no materials, always have max_model_lod_level 0, and are rendered by GaussianSplatRenderer, not via opengl_engine_ob (which is null for them).
		ObjectType_Group = 11,
		ObjectType_ParticleEmitter = 12 // Emits particles (smoke, fire etc.)
	};
	static const uint64 NUM_OBJECT_TYPES = 13;

	static std::string objectTypeString(ObjectType t);
	static ObjectType objectTypeForString(const string_view ob_type_string);

	bool isPortal() const   { return object_type == ObjectType_Portal; }
	bool isGearItem() const { return object_type == ObjectType_GearItem; }
	bool isSplat() const    { return object_type == ObjectType_Splat; }

	const std::string& getGearItemName() const { return target_url; }


	static js::AABBox getHypercardAABBos();
	static js::AABBox getSpotlightAABBos();
	static js::AABBox getWebViewAABBos();
	static js::AABBox getVideoAABBos();
	static js::AABBox getTextAABBos();
	static js::AABBox getPortalAABBos();
	static js::AABBox getSeatAABBos();

	static void test();

public:
	// Group centroid_ws, current_lod_level, biased_aabb_len and in_proximity together in first cache line (64 B) to make MainWindow::checkForLODChanges() fast.
	Vec4f centroid_ws; // Object-space AABB centroid transformed to world space.
private:
	float aabb_ws_longest_len;	// == getAABBWS().longestLength()
	float biased_aabb_len;		// == getAABBWS().longestLength() * lod_bias_factor.  lod_bias_factor can be something like 2 for voxel objects to push out the transition distances a bit.
public:
	int current_lod_level; // LOD level as a function of distance from camera etc.. Kept up to date.
	bool in_proximity; // Is the object currently in load proximity to camera?
	bool in_script_proximity; // Is the object currently in script proximity to camera?  For onUserMovedNearToObject and onUserMovedAwayFromObject events.
	bool in_audio_proximity;
	bool exclude_from_lod_chunk_mesh; // Equal to BitUtils::isBitSet(ob->flags, WorldObject::EXCLUDE_FROM_LOD_CHUNK_MESH), but placed in first object cache line.
private:
	js::AABBox aabb_os; // Object-space AABB
public:
	UID uid;
	ObjectType object_type;

	static const size_t MAX_URL_SIZE                      = 1000;
	static const size_t MAX_SCRIPT_SIZE                   = 100000;
	static const size_t MAX_CONTENT_SIZE                  = 10000;

	// For objects with mesh models with >= this number of triangles, the model will have minimum LOD level -1, meaning that there is an extra LOD model generated at lod 0.
	static const size_t MIN_MODEL_LOD_LEVEL_NEG_1_TRI_THRESHOLD = 50000;
	

	URLString model_url;          // Max length MAX_URL_SIZE
	std::vector<WorldMaterialRef> materials;
	URLString lightmap_url;       // Max length MAX_URL_SIZE
	std::string script;           // Winter or Luau or XML script.  Max length MAX_SCRIPT_SIZE
	std::string content;          // For ObjectType_Hypercard, ObjectType_Text.  Max length MAX_CONTENT_SIZE
	std::string target_url;       // For ObjectType_Portal, determines portal destination.  For ObjectType_WebView, determines the URL being viewed.
	// For other object types, makes them open a web-page or teleport to a substrata URL when used.  Max length MAX_URL_SIZE

	Vec3d pos;
	Vec3f axis;
	float angle;
	Vec3f scale;

	static const uint32 COLLIDABLE_FLAG                         = 1 << 0; // Is this object solid from the point of view of the physics engine?
	static const uint32 LIGHTMAP_NEEDS_COMPUTING_FLAG           = 1 << 1; // Does the lightmap for this object need to be built or rebuilt?
	static const uint32 HIGH_QUAL_LIGHTMAP_NEEDS_COMPUTING_FLAG = 1 << 2; // Does a high-quality lightmap for this object need to be built or rebuilt?
	static const uint32 DYNAMIC_FLAG                            = 1 << 3; // Is this object a dynamic object (moving object) from the point of view of the physics engine?
	static const uint32 SUMMONED_FLAG                           = 1 << 4; // Is this object a vehicle object that was summoned by a user?
	static const uint32 VIDEO_AUTOPLAY                          = 1 << 5; // For video objects, should the video auto-play?
	static const uint32 VIDEO_LOOP                              = 1 << 6; // For video objects, should the video loop?
	static const uint32 VIDEO_MUTED                             = 1 << 7; // For video objects, should the video be initially muted?
	static const uint32 IS_SENSOR_FLAG                          = 1 << 8; // Is this a physics sensor?
	static const uint32 EXCLUDE_FROM_LOD_CHUNK_MESH             = 1 << 9; // Should this object be excluded from LOD Chunk meshes? (for e.g. moving objects)
	static const uint32 AUDIO_AUTOPLAY                          = 1 << 10; // For objects that play audio, should the audio auto-play?
	static const uint32 AUDIO_LOOP                              = 1 << 11; // For objects that play audio, should the audio loop?
	static const uint32 CREATED_VIA_MCP                         = 1 << 12; // Was this object created via the Model Context Protocol (MCP) API?
	static const uint32 MIN_MODEL_LOD_LEVEL_IS_NEGATIVE_1       = 1 << 13; // Is the minimum model lod level for this object -1, instead of 0?
	// bits 14 and 15 store the physics shape type.  See WorldObject::getPhysicsShapeType()
	static const uint32 EPHEMERAL_SCRIPT_CREATED                = 1 << 16; // Was this object created by the createObject Lua function call?


	// The flags that clients are allowed to set or clear.  The server keeps its own values of all other bits.  See setAllowedFlagsFromClient().
	// When adding a new flag that clients should be able to change, add it here.
	static const uint32 CLIENT_SETTABLE_FLAGS =
		COLLIDABLE_FLAG |
		LIGHTMAP_NEEDS_COMPUTING_FLAG |
		HIGH_QUAL_LIGHTMAP_NEEDS_COMPUTING_FLAG |
		DYNAMIC_FLAG |
		SUMMONED_FLAG |
		VIDEO_AUTOPLAY |
		VIDEO_LOOP |
		VIDEO_MUTED |
		IS_SENSOR_FLAG |
		EXCLUDE_FROM_LOD_CHUNK_MESH |
		AUDIO_AUTOPLAY |
		AUDIO_LOOP |
		CREATED_VIA_MCP | // Set by LuaBuildScript on the client.
		MIN_MODEL_LOD_LEVEL_IS_NEGATIVE_1 |
		(3u << 14); // Physics shape type (bits 14 and 15)


	uint32 flags;

	TimeStamp created_time;
	TimeStamp last_modified_time;
	UserID creator_id;

	std::string creator_name; // This is 'denormalised' data that is not saved on disk, but set on load from disk or creation.  It is transferred across the network though.

	UID group_id; // UID of the group that this object is a member of, invalidUID() if not a member of any group.

	int max_model_lod_level; // maximum LOD level for model.  0 for models that don't have lower LOD versions.

	float mass; // For physics engine: Mass of object in kg.
	float friction; // "Friction of the body (dimensionless number, usually between 0 and 1, 0 = no friction, 1 = friction force equals force that presses the two bodies together)"
	float restitution; // "Restitution of body (dimensionless number, usually between 0 and 1, 0 = completely inelastic collision response, 1 = completely elastic collision response)"
	Vec3f centre_of_mass_offset_os;


	// sub-range of the indices from the LOD chunk geometry that correspond to this object.
	// batch 0 is opaque triangles, batch 1 is transparent triangles.
	uint32 chunk_batch0_start; // start index
	uint32 chunk_batch0_end; // end index
	uint32 chunk_batch1_start;
	uint32 chunk_batch1_end;

	// Some data that differs based on the object type (generic, spotlight etc.)
	struct SpotLightTypeData
	{
		float cone_start_angle;
		float cone_end_angle;
	};

	struct SeatTypeData
	{
		float upper_leg_angle; // Angle of upper legs (thighs) in radians
		float lower_leg_angle; // Angle of lower legs (shins) in radians
		float upper_arm_angle; // Upper arm angle in radians
		float lower_arm_angle; // Lower arm angle in radians
	};

	struct GearItemTypeData
	{
		uint64 gear_item_id; // UID of the backing GearItem record.
	};

	union TypeData
	{
		SpotLightTypeData spotlight_data;
		SeatTypeData seat_data;
		GearItemTypeData gear_item_data;

		TypeData() noexcept : spotlight_data() {}  // Explicitly initialize the trivial member to allow union default construction
	} type_data;


	uint32 physics_owner_id;
	double last_physics_ownership_change_global_time; // Last change or renewal time.

#if GUI_CLIENT
	Reference<glare::AudioSource> audio_source;
#endif
	URLString audio_source_url;      // Max length MAX_URL_SIZE
	float audio_volume;

	enum State
	{
		State_JustCreated = 0,
		State_InitialSend,
		State_Alive,
		State_Dead
	};

	State state;
	// Bits for from_remote_dirty and from_local_dirty.
	static const uint32 TRANSFORM_DIRTY				= 1;   // Transformation has been changed
	static const uint32 PHYSICS_TRANSFORM_DIRTY		= 2;   // Physics transformation (including velocities) has been changed.  Locally this means by the physics engine.
	static const uint32 SUMMONED_DIRTY				= 4;   // Object has been summoned, changing transformation.
	static const uint32 OTHER_DIRTY					= 8;   // Something else has been changed
	static const uint32 LIGHTMAP_URL_DIRTY			= 16;  // Lightmap URL has been changed
	static const uint32 MODEL_URL_DIRTY				= 32;  // Model URL has been changed
	static const uint32 CONTENT_DIRTY				= 64;  // Content has been changed
	static const uint32 FLAGS_DIRTY					= 128; // Flags have been changed
	static const uint32 PHYSICS_OWNERSHIP_DIRTY		= 256; // Physics ownership has been changed
	static const uint32 LINEAR_VEL_DIRTY			= 512; // Linear velocity has been set (by a script)

	// These are set along with inserting the object into the world's dirty-from-remote or dirty-from-local object set, with the world state mutex held.
	uint32 from_remote_dirty; // Things changed remotely.  Bitwise-or of *_DIRTY values above.
	uint32 from_local_dirty;  // Things changed locally.  Only TRANSFORM_DIRTY, OTHER_DIRTY and PHYSICS_TRANSFORM_DIRTY are used.

	bool was_just_created; // True if object was created from a State_JustCreated message, false if from a State_InitialSend message.

	uint32 last_transform_update_avatar_uid; // Avatar UID of last client that sent the last ObjectTransformUpdate or ObjectPhysicsTransformUpdate for this message.
	double last_transform_client_time;

	static const uint32 AUDIO_SOURCE_URL_CHANGED	= 1; // Set when audio_source_url is changed
	static const uint32 SCRIPT_CHANGED				= 2; // Set when script is changed
	static const uint32 CONTENT_CHANGED				= 4; // Set when script is changed
	static const uint32 MODEL_URL_CHANGED			= 8;
	static const uint32 DYNAMIC_CHANGED				= 16;
	static const uint32 PHYSICS_VALUE_CHANGED		= 32;
	static const uint32 PHYSICS_OWNER_CHANGED		= 64;
	uint32 changed_flags;

	bool using_placeholder_model;

	bool in_db_dirty_world_objects; // Is this object in ServerWorldState::db_dirty_world_objects?

	bool in_dirty_from_remote_set; // Is this object in ServerWorldState::dirty_from_remote_objects?

	Vec4f translation; // As computed by a script.  Translation from current position in pos.

	DatabaseKey database_key;

#if GUI_CLIENT
	//js::Vector<InstanceInfo> instances;

	Reference<GLObject> opengl_engine_ob;
	Reference<GLLight> opengl_light;
	Reference<PhysicsObject> physics_object;

	// For ObjectType_Splat objects: the GaussianSplatRenderer::Handle for this object's cloud, or 0
	// (GaussianSplatRenderer::invalid_handle) if no cloud is currently registered for it.  Splat objects are drawn as part of
	// the renderer's single shared world GLObject, so opengl_engine_ob stays null for them.
	// Declared as uint64 rather than GaussianSplatRenderer::Handle to avoid pulling the opengl headers into this shared header.
	uint64 splat_handle;

	// For ObjectType_ParticleEmitter objects: the ParticleRenderer::Handle for this object's emitter, or 0 (ParticleRenderer::invalid_handle) if none.
	// Declared as uint64 rather than ParticleRenderer::Handle to avoid pulling the opengl headers into this shared header.
	uint64 particle_emitter_handle;
	int particle_emitter_num_particles; // The num_particles the emitter was added with.  ParticleRenderer can't change it on an existing emitter, so the emitter is re-added when it changes.

	Reference<GLObject> edit_aabb; // Visualisation of the object bounding box, for editing, for decal objects etc.

	Reference<GLObject> diagnostics_gl_ob; // For diagnostics visualisation
	Reference<GLObject> diagnostics_unsmoothed_gl_ob; // For diagnostics visualisation

	Reference<GLUITextView> diagnostic_text_view; // For diagnostics visualisation


	Reference<MeshData> mesh_manager_data; // Hang on to a reference to the mesh data, so when object-uses of it are removed, it can be removed from the MeshManager with meshDataBecameUnused().
	Reference<PhysicsShapeData> mesh_manager_shape_data; // Likewise for the physics mesh data.

	enum AudioState
	{
		AudioState_NotLoaded,
		AudioState_Loading, // The audio resource is downloading, or a LoadAudioTask has been constructed and is queued and/or executing.
		AudioState_Loaded,
		AudioState_ErrorWhileLoading
	};
	AudioState audio_state;

	Reference<ImageMap<uint8, UInt8ComponentValueTraits> > hypercard_map;

#if INDIGO_SUPPORT
	Reference<Indigo::SceneNodeModel> indigo_model_node;
#endif

	bool is_selected;

	//Vec3d last_pos; // Used by proximity loader

	bool lightmap_baking; // Is lightmap baking in progress for this object?

	bool use_materialise_effect_on_load; // When the opengl object is loaded, enable materialise effect on the materials.
	float materialise_effect_start_time;

	Reference<WinterShaderEvaluator> script_evaluator; // Winter script evaluator

	Reference<Scripting::VehicleScript> vehicle_script;

	//js::Vector<Matrix4f, 16> instance_matrices;

	int loading_or_loaded_model_lod_level; // The LOD level we have started (or finished) loading the model for this object at.  Can be different than loading_or_loaded_lod_level due to max_model_lod_level clamping.
	int loading_or_loaded_lod_level; // Lod level for textures etc.. 
	// Both these lod levels will be reset to -10 if the model is unloaded due to being out of camera proximity, so that the model can be reloaded.

	bool is_path_controlled; // Is this object controlled by a path controller script?  If so, we want to set the OpenGL transform from the physics engine.

	bool linear_vel_pending; // linear_vel was set by an ObjectLinearVelChanged message before the physics object existed.  It is applied when the physics object is created.

	Reference<WebViewData> web_view_data;
	Reference<BrowserVidPlayer> browser_vid_player;
	Reference<AnimatedTexObData> animated_tex_data;


	//Reference<ObScatteringInfo> scattering_info;


	// For objects that are path controlled:
	int waypoint_index;
	float dist_along_segment;

	double last_touch_event_time;
#endif // GUI_CLIENT

	float max_load_dist2;
	
	/*
		Snapshots for client-side interpolation purposes.
		next_snapshot_i: index (before modulo) to write next snapshot in.  (e.g. written index is next_snapshot_i % HISTORY_BUF_SIZE)
		pos_snapshots[(next_snapshot_i - 1) % HISTORY_BUF_SIZE] is the last received update, received at time last_snapshot_time.
		pos_snapshots[(next_snapshot_i - 2) % HISTORY_BUF_SIZE] is the update received before that, will be considerd to be received at last_snapshot_time - update_send_period.
	*/
	static const int HISTORY_BUF_SIZE = 4;
	uint32 next_snapshot_i;
	uint32 next_insertable_snapshot_i; // Next insertable physics snapshot index.

	struct Snapshot
	{
		Vec4f pos;
		Quatf rotation;
		Vec4f linear_vel;
		Vec4f angular_vel;
		double client_time; // global time on client when it took this snapshot.
		double local_time; // Clock::getTimeSinceInit() when this snapshot was received locally.
	};

	Snapshot snapshots[HISTORY_BUF_SIZE];

	bool snapshots_are_physics_snapshots; // Physics snapshots have different semantics than basic transform snapshots.
	double transmission_time_offset;

	Vec4f linear_vel; // Just for storing before sending out in a ObjectPhysicsTransformUpdate message.
	Vec4f angular_vel;

	Reference<SubstrataLuaScript> sub_lua_script;

	Reference<ObjectEventHandlers> event_handlers;

#if GUI_CLIENT
	Reference<ObjectMoveToController> move_to_controller;
#endif

#if SERVER
	double die_time; // For ephemeral objects, the server.getCurrentGlobalTime() at which time they should be deleted.  Ephemeral state, not serialised.

	// For ephemeral objects created with an onDestroyed callback, the UID of the object whose script called createObject().  That script holds the callback,
	// see SubstrataLuaScript::on_destroyed_callbacks.  Invalid otherwise, and reset once the callback has been called.  Ephemeral state, not serialised.
	UID creating_script_ob_uid;
#endif

private:
	VoxelGroup voxel_group;
	Reference<glare::SharedImmutableArray<uint8> > compressed_voxels;
public:
	uint64 compressed_voxels_hash;

	Reference<SharedParticleParams> particle_params; // Data for ObjectType_ParticleEmitter objects.  Kept as a separate object so as not to waste space for other object types.

	glare::FastPoolAllocator* allocator; // Non-null if this object was allocated from the allocator
	int allocation_index;

	// From ThreadSafeRefCounted.  Manually define this stuff here, so refcount can be defined not at the start of the structure, which wastes space due to alignment issues.
	inline glare::atomic_int decRefCount() const { return refcount.decrement(); }
	inline void incRefCount() const { refcount.increment(); }
	inline glare::atomic_int getRefCount() const { return refcount; }
	mutable glare::AtomicInt refcount;
};


typedef Reference<WorldObject> WorldObjectRef;


bool WorldObject::isCollidable() const
{
	return (flags & COLLIDABLE_FLAG) != 0;
}


void WorldObject::setCollidable(bool c)
{
	if(c)
		flags |= COLLIDABLE_FLAG;
	else
		flags &= ~COLLIDABLE_FLAG;
}


bool WorldObject::isDynamic() const
{
	return (flags & DYNAMIC_FLAG) != 0;
}


void WorldObject::setDynamic(bool c)
{
	if(c)
		flags |= DYNAMIC_FLAG;
	else
		flags &= ~DYNAMIC_FLAG;
}


bool WorldObject::isSensor() const
{
	return (flags & IS_SENSOR_FLAG) != 0;
}


void WorldObject::setIsSensor(bool c)
{
	if(c)
		flags |= IS_SENSOR_FLAG;
	else
		flags &= ~IS_SENSOR_FLAG;
}


inline bool WorldObject::isEphemeralScriptCreated() const
{
	return (flags & EPHEMERAL_SCRIPT_CREATED) != 0;
}


void WorldObject::setAllowedFlagsFromClient(uint32 client_flags)
{
	// client_flags is restricted to only those in CLIENT_SETTABLE_FLAGS, then combined with 
	// the existing bits set in flags that aren't in CLIENT_SETTABLE_FLAGS.
	flags = (flags & ~CLIENT_SETTABLE_FLAGS) | (client_flags & CLIENT_SETTABLE_FLAGS);
}


WorldObject::PhysicsShapeType WorldObject::getPhysicsShapeType() const
{
	return static_cast<PhysicsShapeType>((flags >> 14) & 3); // Physics shape type is stored in bits 14 and 15 of flags.
}


void WorldObject::setPhysicsShapeType(PhysicsShapeType t)
{
	flags = (flags & ~(3u << 14)) | (((uint32)t & 3u) << 14);  // Physics shape type is stored in bits 14 and 15 of flags.
}


void readWorldObjectFromStream(RandomAccessInStream& stream, WorldObject& ob);
void readWorldObjectFromNetworkStreamGivenUID(RandomAccessInStream& stream, WorldObject& ob); // UID will have been read already


const Matrix4f obToWorldMatrix(const WorldObject& ob);
const Matrix4f obToWorldMatrix(const Vec3d& pos, const Vec3f& axis, float angle, const Vec3f& scale);
const Matrix4f worldToObMatrix(const WorldObject& ob);
const Vec3f useScaleForWorldOb(const Vec3f& scale); // Don't use a zero scale component, because it makes the ob-to-world matrix uninvertible, which breaks various things, including picking and normals.

// Throws glare::Exception if transform not OK, for example if any components are infinite or NaN. 
void checkTransformOK(const WorldObject* ob);
void checkTransformOK(const Vec3d& pos, const Vec3f& axis, float angle, const Vec3f& scale);


const Matrix4f WorldObject::obToWorldMatrix() const { return ::obToWorldMatrix(*this); }
const Matrix4f WorldObject::worldToObMatrix() const { return ::worldToObMatrix(*this); }


struct WorldObjectRefHash
{
	size_t operator() (const WorldObjectRef& ob) const
	{
		return (size_t)ob.ptr() >> 3; // Assuming 8-byte aligned, get rid of lower zero bits.
	}
};


int WorldObject::getLODLevel(const Vec3d& campos) const
{
	return getLODLevel(campos.toVec4fPoint());
}


int WorldObject::getLODLevel(const Vec4f& campos) const
{
	// proj_len = aabb_ws.longestLength() / ||campos - pos||
	assert(biased_aabb_len >= 0); // Check biased_aabb_len has been computed (should be >= 0 if so, it's set to -1 in constructor).
	assert(this->centroid_ws[3] == 1.f);

	const float recip_dist = (campos - this->centroid_ws).fastApproxRecipLength();
	const float proj_len = biased_aabb_len * recip_dist;

	if(proj_len > 0.4f)
		return -1;
	else if(proj_len > 0.16f)
		return 0;
	else if(proj_len > 0.03f)
		return 1;
	else
		return 2;
}


float WorldObject::getBiasedProjectedLength(const Vec3d& campos) const
{
	const float recip_dist = (campos.toVec4fPoint() - this->centroid_ws).fastApproxRecipLength();
	return biased_aabb_len * recip_dist;
}


/*
proj_len = aabb_ws.longestLength() / dist_to_cam

lod level 2 if proj_len <= 0.03 

= aabb_ws.longestLength() / dist_to_cam <= 0.03

= aabb_ws.longestLength() <= 0.03 * dist_to_cam

= aabb_ws.longestLength() / 0.03 <= dist_to_cam
*/
float WorldObject::getMaxDistForLODLevel(int level)
{
	const float eps_factor = 1.001f; // Make distance slightly larger to account for fastApproxRecipLength() usage in getLODLevel().
	if(level == -1)
		return biased_aabb_len * (eps_factor / 0.4f);
	else if(level == 0)
		return biased_aabb_len * (eps_factor  / 0.16f);
	else if(level == 1)
		return biased_aabb_len * (eps_factor  / 0.03f);
	else
		return std::numeric_limits<float>::max();
}


int WorldObject::getLODLevel(float cam_to_ob_d2) const
{
	assert(biased_aabb_len >= 0); // Check biased_aabb_len has been computed (should be >= 0 if so, it's set to -1 in constructor).

	const float recip_dist = _mm_cvtss_f32(_mm_rsqrt_ss(_mm_set_ss(cam_to_ob_d2)));
	//assert(epsEqual(recip_dist, 1 / sqrt(cam_to_ob_d2)));

	const float proj_len = biased_aabb_len * recip_dist;

	if(proj_len > 0.4f)
		return -1;
	else if(proj_len > 0.16f)
		return 0;
	else if(proj_len > 0.03f)
		return 1;
	else
		return 2;
}


js::AABBox WorldObject::getAABBWS() const
{
	return this->aabb_os.transformedAABBFast(this->obToWorldMatrix());
}


void WorldObject::doTransformChanged(const Matrix4f& ob_to_world, const Vec4f& use_scale) // Rebuild centroid_ws, aabb_ws_longest_len, biased_aabb_len
{
	this->centroid_ws = ob_to_world * aabb_os.centroid();

	// Translations and rotations don't change the longest AABB side length, just scaling.
	this->aabb_ws_longest_len = horizontalMax(((aabb_os.max_ - aabb_os.min_) * use_scale).v);

	this->biased_aabb_len = this->aabb_ws_longest_len;

	// For voxel objects, push out the transition distances a bit.
	if(object_type == ObjectType_VoxelGroup)
		this->biased_aabb_len *= 2;

	if(BitUtils::isBitSet(flags, SUMMONED_FLAG))
		this->biased_aabb_len *= 4;
}


// Rebuild centroid_ws, aabb_ws_longest_len, biased_aabb_len, ignoring rotation part of object-to-world transformation.
// See evalObjectScript() in Scripting.cpp
void WorldObject::doTransformChangedIgnoreRotation(const Vec4f& use_position, const Vec4f& use_scale) 
{
	assert(use_scale[3] == 0);
	assert(use_position[3] == 1);
	this->centroid_ws = aabb_os.centroid() * use_scale + use_position;

	this->aabb_ws_longest_len = horizontalMax(((aabb_os.max_ - aabb_os.min_) * use_scale).v);

	this->biased_aabb_len = this->aabb_ws_longest_len;

	// For voxel objects, push out the transition distances a bit.
	if(object_type == ObjectType_VoxelGroup)
		this->biased_aabb_len *= 2;

	if(BitUtils::isBitSet(flags, SUMMONED_FLAG))
		this->biased_aabb_len *= 4;
}
