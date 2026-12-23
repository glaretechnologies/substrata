/*=====================================================================
GUIClient.cpp
-------------
Copyright Glare Technologies Limited 2024 -
=====================================================================*/


#include "GUIClient.h"
#include <settings/SettingsStore.h>
#include "ClientThread.h"
#include "LuaBuildScript.h"
#include "CreateObjectTracker.h"
#include "ModelLoading.h"
#include "MeshBuilding.h"
#include "ThreadMessages.h"
#include "TerrainSystem.h"
#include "TerrainDecalManager.h"
#include "SnowTrackMap.h"
#include "LoadScriptTask.h"
#include "UploadResourceThread.h"
#include "DownloadResourcesThread.h"
#include "NetDownloadResourcesThread.h"
#include "ObjectPathController.h"
#include "ObjectMoveToController.h"
#include "AvatarGraphics.h"
#include "WinterShaderEvaluator.h"
#include "ClientUDPHandlerThread.h"
#include "URLWhitelist.h"
#include "URLParser.h"
#include "LoadModelTask.h"
#include "BuildScatteringInfoTask.h"
#include "LoadTextureTask.h"
#include "LoadAudioTask.h"
#include "../audio/MicReadThread.h"
#include "MakeHypercardTextureTask.h"
#include "SaveResourcesDBThread.h"
#include "GarbageDeleterThread.h"
#include "BiomeManager.h"
#include "WebViewData.h"
#include "BrowserVidPlayer.h"
#include "AnimatedTextureManager.h"
#include "ParticleManager.h"
#include "Scripting.h"
#include "HoverCarPhysics.h"
#include "BikePhysics.h"
#include "SnowboardPhysics.h"
#include "CarPhysics.h"
#include "BoatPhysics.h"
#include "JoltUtils.h"
#include "MiniMap.h"
#include "LuaScriptUI.h"
#include "LuaScriptParticles.h"
#include "ScriptMessageUI.h"
#include "PhotoModeUI.h"
#include "ImGUIDrawing.h"
#include "BuilderAIUI.h"
#include "KeyHelpUI.h"
#include "../shared/VehiclesShared.h"
#include "../shared/ProtocolStructs.h"
#include "../shared/URLUtils.h"
#include "GearInventoryUI.h"
#include "CEF.h"
#include <limits>
#if !defined(EMSCRIPTEN)
#include "../networking/TLSSocket.h"
#endif
#include "../shared/Protocol.h"
#include "../shared/Version.h"
#include "../shared/LODGeneration.h"
#include "../shared/ImageDecoding.h"
#include "../shared/MessageUtils.h"
#include "../shared/FileTypes.h"
#include "../shared/SubstrataLuaScript.h"
#include "../shared/SubstrataLuaVM.h"
#include "../shared/ObjectEventHandlers.h"
#include "../shared/WorldStateLock.h"
#include "../server/User.h"
#include "../shared/WorldSettings.h"
#include "../maths/Quat.h"
#include "../maths/GeometrySampling.h"
#include "../utils/Clock.h"
#include "../utils/Timer.h"
#include "../utils/PlatformUtils.h"
#include "../utils/ConPrint.h"
#include "../utils/Exception.h"
#include "../utils/TaskManager.h"
#include "../utils/SocketBufferOutStream.h"
#include "../utils/StringUtils.h"
#include "../utils/ContainerUtils.h"
#include "../utils/FileUtils.h"
#include "../utils/FileChecksum.h"
#include "../utils/AtomicInt.h"
#include "../utils/Parser.h"
#include "../utils/OpenSSL.h"
#include "../utils/CryptoRNG.h"
#include "../utils/FileInStream.h"
#include "../utils/IncludeXXHash.h"
#include "../utils/FastPoolAllocator.h"
#include "../utils/RuntimeCheck.h"
#include "../utils/IndigoXMLDoc.h"
#include "../utils/StackStringBuilder.h"
#include <utils/IncludeHalf.h>
#include "../utils/MemAlloc.h"
#include "../utils/UTF8Utils.h"
#include "../networking/Networking.h"
#include "../networking/URL.h"
#include "../graphics/ImageMap.h"
#include "../graphics/jpegdecoder.h"
#include "../graphics/SRGBUtils.h"
#include "../graphics/BasisDecoder.h"
#include "../graphics/FormatDecoderSubVox.h"
#include "../dll/include/IndigoMesh.h"
#include "../indigo/TextureServer.h"
#include <video/VideoReader.h>
#include <opengl/OpenGLShader.h>
#include <opengl/MeshPrimitiveBuilding.h>
#include <opengl/OpenGLUploadThread.h>
#include <opengl/PBOPool.h>
#include <opengl/VBOPool.h>
#include <opengl/OpenGLMeshRenderData.h>
#include <opengl/SSAODebugging.h>
#include <opengl/TransformGizmo.h>
#include <opengl/GaussianSplatRenderer.h>
#include <opengl/ParticleRenderer.h>
#include <graphics/SOGDecoder.h>
#include "../audio/AudioFileReader.h"
#include <Escaping.h>
#if !defined(EMSCRIPTEN)
#include <VirtualMachine.h>
#include <tls.h>
#endif
#include <Jolt/Physics/PhysicsSystem.h>
#include <tracy/Tracy.hpp>
#include "superluminal/PerformanceAPI.h"
#if BUGSPLAT_SUPPORT
#include <BugSplat.h>
#endif
#include <clocale>
#if defined(EMSCRIPTEN)
#include <emscripten/emscripten.h>
#include <unistd.h>
#include <malloc.h>
#endif
#include <zstd.h>


static const Colour4f DEFAULT_OUTLINE_COLOUR   = Colour4f::fromHTMLHexString("0ff7fb"); // light blue
static const Colour4f PICKED_UP_OUTLINE_COLOUR = Colour4f::fromHTMLHexString("69fa2d"); // light green
static const Colour4f PARCEL_OUTLINE_COLOUR    = Colour4f::fromHTMLHexString("f09a13"); // orange

static const float DECAL_EDGE_AABB_WIDTH = 0.02f;

static const bool LOD_CHUNK_SUPPORT = true;
static const float chunk_w = 128.f;
static const float recip_chunk_w = 1.f / chunk_w;

static const URLString DEFAULT_AVATAR_MODEL_URL = "xbot.bmesh"; // This file should be in the resources directory in the distribution.

static const float FOOTPRINT_HALF_WIDTH = 0.045f; // Metres
static const float FOOTPRINT_DEPTH      = 0.05f;  // How far feet sink into snow, in metres.
static const float MAX_FOOTSTEP_SOUND_DIST = 50.f; // Footstep sounds of other avatars further away than this, in metres, are not played.

static const float MIN_SPOTLIGHT_CONE_ANGLE = 0.087266f;

static std::vector<AvatarRef> test_avatars;
static std::vector<double> test_avatar_phases;


// Chunk distance threshold.  Objects in LOD chunks closer than this (xy distance from the camera to the closest point in the chunk) are shown individually, further chunks are shown as the combined LOD chunk mesh.
static float chunkLoadDist(bool low_mem_mode)
{
	return low_mem_mode ? 30.f : 85.f;
}


GUIClient::GUIClient(const std::string& base_dir_path_, const std::string& appdata_path_, const ArgumentParser& args, bool is_probably_touch_device_, bool low_memory_mode_)
:	base_dir_path(base_dir_path_),
	appdata_path(appdata_path_),
	parsed_args(args),
	connection_state(ServerConnectionState_NotConnected),
	received_world_settings_since_connect_or_world_change(false),
	freeze_time(false),
	world_settings_locally_dirty(false),
	logged_in_user_id(UserID::invalidUserID()),
	logged_in_user_flags(0),
	shown_object_modification_error_msg(false),
	num_frames_since_fps_timer_reset(0),
	last_fps(0),
	last_physics_sim_time(0),
	voxel_edit_marker_in_engine(false),
	voxel_edit_face_marker_in_engine(false),
	selected_obs(/*empty key=*/WorldObjectRef()),
	selected_ob_picked_up(false),
	process_model_loaded_next(true),
	load_distance(0),
	load_distance2(0),
	client_tls_config(NULL),
	last_foostep_side(0),
	last_animated_tex_time(0),
	last_model_and_tex_loading_time(0),
	force_new_undo_edit(false),
#if EMSCRIPTEN
	// Start with <= 2 threads so all startup threads fit in PTHREAD_POOL_SIZE=9; SDLClient ramps this up in non-low-mem mode once the main loop is running.
	model_and_texture_loader_task_manager("model and texture loader task manager", /*num threads=*/myClamp<uint32>(PlatformUtils::getNumLogicalProcessors() / 2, 1, 2)),
#else
	model_and_texture_loader_task_manager("model and texture loader task manager", /*num threads=*/myMax<size_t>(PlatformUtils::getNumLogicalProcessors() / 2, 1)),
#endif
	mesh_manager(low_memory_mode_),
	//task_manager(NULL), // Currently just used for LODGeneration::generateLODTexturesForMaterialsIfNotPresent().
	url_parcel_uid(-1),
	go_to_world_spawn_pos(false),
	running_destructor(false),
	biome_manager(NULL),
	scratch_packet(SocketBufferOutStream::DontUseNetworkByteOrder),
	frame_num(0),
	next_lod_changes_begin_i(0),
	terrain_mask_painting_enabled(false),
	last_vehicle_renewal_msg_time(-1),
	stack_allocator(/*size (B)=*/low_memory_mode_ ? (4 * 1024 * 1024) : (22 * 1024 * 1024)), // Used for the Jolt physics temp allocator also (falls back to alignedMalloc on overflow).
	arena_allocator(/*size (B)=*/4 * 1024 * 1024), // Used for WorldObject::appendDependencyURLs() etc.
	server_protocol_version(0),
	server_capabilities(0),
	settings(NULL),
	ui_interface(NULL),
	server_using_lod_chunks(false),
	server_has_basis_textures(false),
	server_has_bc13_ktx2_textures(false),
	override_sun_angles(false),
	override_sun_theta(0),
	override_sun_phi(0),
	tex_format_prefs(/*use_basis=*/false, /*use_bc13_ktx2=*/false),
	server_has_basisu_terrain_detail_maps(false),
	server_has_optimised_meshes(false),
	server_opt_mesh_version(-1),
	last_cursor_movement_was_from_mouse(true),
	last_input_was_touch(false),
	is_probably_touch_device(is_probably_touch_device_),
	sent_perform_gesture_without_stop_gesture(false),
	low_memory_mode(low_memory_mode_),
	min_object_lod_level(low_memory_mode_ ? 0 : -1),
	lod_chunk_dist_threshold2             (Maths::square(chunkLoadDist(low_memory_mode_)          )),
	lod_chunk_dist_threshold2_chunk_coords(Maths::square(chunkLoadDist(low_memory_mode_) / chunk_w)),
	use_lightmaps(!low_memory_mode_),
	cur_loading_model_lod_level(-1),
	ui_hidden(false),
	video_w(0),
	video_h(0),
	stop_video_recording_requested(false),
	saving_video(false),
	video_encode_task_manager(nullptr),
	only_load_most_important_obs(false),
	last_ping_send_time(-1000),
	gear_item_update_sender(/*send period=*/2.0),
	draw_chunks(true),
	last_create_object_token(std::numeric_limits<uint64>::max()),
	select_created_begin_token(0),
	select_created_end_token(0),
	num_created_obs_selected(0)
{
	ZoneScoped; // Tracy profiler

	resources_dir_path = base_dir_path + "/data/resources";

	scripted_ob_proximity_checker.gui_client = this;

	create_object_tracker = new CreateObjectTracker();

	imgui_drawing = new ImGUIDrawing(this);

	SubstrataLuaVM::SubstrataLuaVMArgs lua_vm_args;
	lua_vm_args.gui_client = this;
	lua_vm_args.player_physics = &this->player_physics;
	lua_vm = new SubstrataLuaVM(lua_vm_args);

	SHIFT_down = false;
	CTRL_down = false;
	W_down = false;
	A_down = false;
	S_down = false;
	D_down = false;
	space_down = false;
	C_down = false;
	left_down = false;
	right_down = false;
	up_down = false;
	down_down = false;
	B_down = false;

	texture_server = new TextureServer(/*use_canonical_path_keys=*/false); // Just used for caching textures for GUIClient::setMaterialFlagsForObject()

	model_and_texture_loader_task_manager.setThreadPriorities(MyThread::Priority_Lowest);
	
	this->world_ob_pool_allocator = new glare::FastPoolAllocator(/*ob alloc size=*/sizeof(WorldObject), /*alignment=*/64, /*block capacity=*/1024);
	this->world_ob_pool_allocator->name = "world_ob_pool_allocator";

	this->texture_loaded_msg_allocator = new glare::FastPoolAllocator(/*ob alloc size=*/sizeof(TextureLoadedThreadMessage), /*alignment=*/64, /*block capacity=*/64);
	this->texture_loaded_msg_allocator->name = "texture_loaded_msg_allocator";

	proximity_loader.callbacks = this;

	cam_controller.setMouseSensitivity(-1.0);

	try
	{
#if EMSCRIPTEN
		const uint64 rnd_buf = (uint64)(emscripten_random() * (float)std::numeric_limits<uint64>::max());
		this->rng = PCG32(1, rnd_buf); 
#else
		uint64 rnd_buf;
		CryptoRNG::getRandomBytes((uint8*)&rnd_buf, sizeof(uint64));
		this->rng = PCG32(1, rnd_buf);
#endif
	}
	catch(glare::Exception& e)
	{
		conPrint(e.what());
	}

	biome_manager = new BiomeManager();

	this->animated_texture_manager = new AnimatedTextureManager();

	this->object_scripts_evaluator = new Scripting::ObjectScriptsEvaluator();
}


void GUIClient::staticInit(const std::string& base_dir_path)
{
	ZoneScoped; // Tracy profiler

	// Set the C standard lib locale back to c, so e.g. printf works as normal, and uses '.' as the decimal separator.
	std::setlocale(LC_ALL, "C");

	Clock::init();
	Networking::init();
#if !defined(EMSCRIPTEN)
	Winter::VirtualMachine::init();
	TLSSocket::initTLS(base_dir_path);
#endif
	PlatformUtils::ignoreUnixSignals();
	BasisDecoder::init();
	LuaVM::staticInit();
}


void GUIClient::staticShutdown()
{
	ZoneScoped; // Tracy profiler

#if !defined(EMSCRIPTEN)
	OpenSSL::shutdown();
	Winter::VirtualMachine::shutdown();
#endif
	Networking::shutdown();
}


// Initialise everything needed for the initial ClientThread launch.
void GUIClient::preConnectInitialise(const std::string& cache_dir_, const Reference<SettingsStore>& settings_store_, UIInterface* ui_interface_, glare::TaskManager* high_priority_task_manager_, Reference<glare::Allocator> worker_allocator_)
{
	ZoneScoped; // Tracy profiler

	conPrint("Substrata version " + cyberspace_version);

	cache_dir = cache_dir_;
	settings = settings_store_;
	ui_interface = ui_interface_;
	high_priority_task_manager = high_priority_task_manager_;
	worker_allocator = worker_allocator_;

	PhysicsWorld::init(); // init Jolt stuff

	// Clamp maximum load distance to 2000 (it may be larger if user set it to a large value while the spinner max was 10000).
	// Large load distances have issues with many newCellInProximity calls being made from ProximityLoader, resulting in many QueryObjects messages
	// being sent to the server.
	const float dist = myClamp((float)settings->getDoubleValue(/*MainOptionsDialog::objectLoadDistanceKey()*/"ob_load_distance", /*default val=*/defaultObjectLoadDistance(low_memory_mode)),
		/*min=*/minObjectLoadDistance(), /*max=*/maxObjectLoadDistance());
	proximity_loader.initialise(dist);
	this->load_distance = dist;
	this->load_distance2 = dist*dist;


#if !defined(EMSCRIPTEN)
	// Create and init TLS client config
	client_tls_config = tls_config_new();
	if(!client_tls_config)
		throw glare::Exception("Failed to initialise TLS (tls_config_new failed)");

	// Load the trusted root certificates used to verify servers.
	TLSSocket::setClientConfigCAData(client_tls_config);
#endif
}


// These animations will be included in both the web and native distributions.
static const char* movement_anim_names[] = {
	"Idle",
	"Walking",
	"Walking Backward",
	"Running",
	"Running Backward",
	"Floating",
	"Flying",
	"Left Turn",
	"Right Turn",
};


// Initialises various things not needed for the initial ClientThread launch.
// Called after the initial connectToServer() has completed.
void GUIClient::postConnectInitialise()
{
	ZoneScoped; // Tracy profiler

	const std::string resources_dir = cache_dir + "/resources";
	FileUtils::createDirIfDoesNotExist(resources_dir);

	print("resources_dir: " + resources_dir);

	// The user may have changed the resources dir (by changing the custom cache directory) since last time we ran.
	// In this case, we want to check if each resource is actually present on disk in the current resources dir.
	const std::string last_resources_dir = settings->getStringValue("last_resources_dir", "");
	const bool resources_dir_changed = last_resources_dir != resources_dir;
	const bool use_temp_resources = parsed_args.isArgPresent("--use_temp_resources_db");
	const std::string db_path = appdata_path + (use_temp_resources ? "/resources_db_temp2" : "/resources_db2");
	resource_manager = ResourceManager::openClientDatabase(resources_dir, db_path, appdata_path + "/resources_db", use_temp_resources, resources_dir_changed);

#if !defined(EMSCRIPTEN)
	if(resource_manager->isDatabaseWriter())
	{
		// Only the persistent writer can change which cache directory the database describes.
		if(resources_dir_changed && !use_temp_resources)
			settings->setStringValue("last_resources_dir", resources_dir);
		save_resources_db_thread_manager.addThread(new SaveResourcesDBThread(resource_manager));
	}

	// We don't use GarbageDeleterThread with Emscripten.
	garbage_deleter_thread_manager.addThread(new GarbageDeleterThread());
#endif


	// Add default avatar mesh as an external resource.
	if(resource_manager->getExistingResourceForURL(DEFAULT_AVATAR_MODEL_URL).isNull())
		resource_manager->addExternalResource(/*URL=*/DEFAULT_AVATAR_MODEL_URL, /*local (abs) path=*/resources_dir_path + "/" + toStdString(DEFAULT_AVATAR_MODEL_URL));


	// Add built-in animations as external resources
	for(size_t i=0; i<staticArrayNumElems(movement_anim_names); ++i)
		resource_manager->addExternalResource(/*URL=*/URLString(movement_anim_names[i]) + ".subanim", /*local (abs) path=*/resources_dir_path + "/animations/" + std::string(movement_anim_names[i]) + ".subanim");


	// Add capsule mesh resource (used for audio objects)
	const URLString capsule_model_URL = "Capsule_obj_7611321750126528672.bmesh";
	if(!resource_manager->isFileForURLPresent(capsule_model_URL))
	{
		const std::string capsule_local_model_path = resources_dir_path + "/" + toStdString(capsule_model_URL);
		resource_manager->addExternalResource(/*URL=*/capsule_model_URL, /*local (abs) path=*/capsule_local_model_path);
	}

	// Init audio engine immediately if we are not on the web.  Web browsers need to wait for an input gesture is completed before trying to play sounds.
#ifndef EMSCRIPTEN
	initAudioEngine();
#endif

	checkCreateResourceDownloadThreads();

	url_whitelist.loadDefaultWhitelist();
}


class WindNoiseLoaded : public ThreadMessage
{
public:
	WindNoiseLoaded(glare::SoundFileRef sound_) : ThreadMessage(Msg_WindNoiseLoaded), sound(sound_) {}
	glare::SoundFileRef sound;
};


class LoadWindNoiseTask : public glare::Task
{
public:
	virtual void run(size_t /*thread_index*/)
	{
		glare::SoundFileRef sound = glare::AudioFileReader::readAudioFile(resources_dir_path + "/sounds/wind_noise_48000_hz_mono.mp3");
		result_msg_queue->enqueue(new WindNoiseLoaded(sound));
	}
	std::string resources_dir_path;
	ThreadSafeQueue<Reference<ThreadMessage> >* result_msg_queue;
};


void GUIClient::initAudioEngine()
{
	try
	{
		audio_engine.init();


		// Load a wind sound and create a non-spatial audio source, to use for a rushing effect when the player moves fast.
		// Do off main thread since it takes about 8ms to load on my 5900x.
		Reference<LoadWindNoiseTask> t = new LoadWindNoiseTask();
		t->resources_dir_path = resources_dir_path;
		t->result_msg_queue = &this->msg_queue;
		model_and_texture_loader_task_manager.addTask(t);
	}
	catch(glare::Exception& e) 
	{
		logMessage("Audio engine could not be initialised: " + e.what());
	}
}


static void assignLoadedOpenGLTexturesToAvatarMats(Avatar* av, const TextureFormatPreferences& tex_format_prefs, OpenGLEngine& opengl_engine, ResourceManager& resource_manager, AnimatedTextureManager& animated_texture_manager, glare::ArenaAllocator* allocator);
static void assignLoadedOpenGLTexturesToGearItemMats(GearItem* item, EquippedGearGraphics* equipped_gear, const TextureFormatPreferences& tex_format_prefs, OpenGLEngine& opengl_engine, ResourceManager& resource_manager, AnimatedTextureManager& animated_texture_manager, glare::ArenaAllocator* allocator);


void GUIClient::afterGLInitInitialise(double device_pixel_ratio, Reference<OpenGLEngine> opengl_engine_, 
	const TextRendererFontFaceSizeSetRef& fonts, const TextRendererFontFaceSizeSetRef& emoji_fonts)
{
	ZoneScoped; // Tracy profiler

	opengl_engine = opengl_engine_;
	updateTextureFormatPreferences(); // Now we know if the GPU supports S3TC.


	this->only_load_most_important_obs = settings->getBoolValue(/*MainOptionsDialog::onlyLoadMostImportantObsKey=*/"only_load_most_important_obs", /*default value=*/onlyLoadMostImportantObjectsDefaultValue());

	applyFOVSetting();


	opengl_engine->setReloadShadersCallback(this);

	// Add a default array texture.  Will be used for the chunk array texture before the proper one is loaded.
	std::vector<uint8> tex_data(4*4*3, 200);
	default_array_tex = new OpenGLTexture(4, 4, opengl_engine.ptr(),
		tex_data, OpenGLTextureFormat::Format_SRGB_Uint8, OpenGLTexture::Filtering_Nearest,
		OpenGLTexture::Wrapping_Repeat, false, -1, /* num array images=*/1);


	this->processing_placeholder_texture = opengl_engine->getTexture(base_dir_path + "/data/resources/processing.basis");


	animated_texture_manager->init(opengl_engine.ptr());


	gl_ui = new GLUI();
	gl_ui->create(opengl_engine, (float)device_pixel_ratio, fonts, emoji_fonts, &this->stack_allocator);

	gesture_ui.create(/*gui_client_=*/this, gl_ui);

	ob_info_ui.create(/*gui_client_=*/this, gl_ui);

	misc_info_ui.create(/*gui_client_=*/this, gl_ui);
	
	hud_ui.create(/*gui_client_=*/this, gl_ui);

	chat_ui.create(/*gui_client_=*/this, gl_ui);

	key_help_ui = new KeyHelpUI(gl_ui);

	lua_script_ui = new LuaScriptUI(this, gl_ui);
	lua_script_ui->loadHiddenLists(server_hostname); // The initial connectToServer() call is before this, so load the hidden lists for that server now.

	lua_script_particles = new LuaScriptParticles(this);

	script_message_ui = new ScriptMessageUI(gl_ui);

	// Chat UI should be drawn above the movement button if present.
	const float bottom_left_y = misc_info_ui.movement_button ? misc_info_ui.movement_button->getRect().getMax().y : -gl_ui->getViewportMinMaxY();
	chat_ui.setDrawAreaBottomLeftY(bottom_left_y);


	// For non-Emscripten, init this stuff now.  For Emscripten, since this data is loaded from the webserver, wait until we are connecting and hence know the server hostname.
#if !EMSCRIPTEN
	this->async_texture_loader = new AsyncTextureLoader(/*local_path_prefix=*/base_dir_path + "/data", opengl_engine.ptr());

	opengl_engine->startAsyncLoadingData(this->async_texture_loader.ptr());

	// For emscripten, wait until we connect to server.
	terrain_decal_manager = new TerrainDecalManager(this->base_dir_path, /*async_tex_loader=*/async_texture_loader.ptr(), opengl_engine.ptr());

	particle_manager = new ParticleManager(this->base_dir_path, /*async_tex_loader=*/async_texture_loader.ptr(), opengl_engine.ptr(), physics_world.ptr(), terrain_decal_manager.ptr());
#endif


	const float sun_phi = 1.f;
	const float sun_theta = Maths::pi<float>() / 4;
	opengl_engine->setEnvMapTransform(Matrix3f::rotationAroundZAxis(sun_phi));

	/*
	Set env material
	*/
	{
		OpenGLMaterial env_mat;
		env_mat.tex_matrix = Matrix2f(-1 / Maths::get2Pi<float>(), 0, 0, 1 / Maths::pi<float>());

		opengl_engine->setEnvMat(env_mat);
	}

	opengl_engine->setSunDir(normalise(Vec4f(std::cos(sun_phi) * sin(sun_theta), std::sin(sun_phi) * sin(sun_theta), cos(sun_theta), 0)));


	// Make an arrow marking the axes at the origin
#if BUILD_TESTS
	const Vec4f arrow_origin(0, 0, 0.05f, 1);
	{
		GLObjectRef arrow = opengl_engine->makeArrowObject(arrow_origin, arrow_origin + Vec4f(1, 0, 0, 0), Colour4f(0.6, 0.2, 0.2, 1.f), 1.f);
		opengl_engine->addObject(arrow);
	}
	{
		GLObjectRef arrow = opengl_engine->makeArrowObject(arrow_origin, arrow_origin + Vec4f(0, 1, 0, 0), Colour4f(0.2, 0.6, 0.2, 1.f), 1.f);
		opengl_engine->addObject(arrow);
	}
	{
		GLObjectRef arrow = opengl_engine->makeArrowObject(arrow_origin, arrow_origin + Vec4f(0, 0, 1, 0), Colour4f(0.2, 0.2, 0.6, 1.f), 1.f);
		opengl_engine->addObject(arrow);
	}
#endif


	// Build ground plane graphics and physics data
	ground_quad_mesh_opengl_data = MeshPrimitiveBuilding::makeQuadMesh(*opengl_engine->vert_buf_allocator, Vec4f(1,0,0,0), Vec4f(0,1,0,0), /*res=*/16);
	const double ground_quad_w = 2000.0;
	ground_quad_shape = PhysicsWorld::createGroundQuadShape(ground_quad_w);


	// Make hypercard physics mesh
	{
		Indigo::MeshRef mesh = new Indigo::Mesh();
		{
			mesh->addVertex(Indigo::Vec3f(0,0,0));
			mesh->addVertex(Indigo::Vec3f(0,0,1));
			mesh->addVertex(Indigo::Vec3f(1,0,1));
			mesh->addVertex(Indigo::Vec3f(1,0,0));
			const unsigned int vertex_indices[]   = {0, 1, 2};
			mesh->addTriangle(vertex_indices, vertex_indices, 0);
			const unsigned int vertex_indices_2[] = {0, 2, 3};
			mesh->addTriangle(vertex_indices_2, vertex_indices_2, 0);
		}
		mesh->endOfModel();

		hypercard_quad_shape = PhysicsWorld::createJoltShapeForIndigoMesh(*mesh, PhysicsObject::ShapeType_box);
	}

	hypercard_quad_opengl_mesh = MeshPrimitiveBuilding::makeQuadMesh(*opengl_engine->vert_buf_allocator, Vec4f(1, 0, 0, 0), Vec4f(0, 0, 1, 0), /*vert_res=*/2);

	{
		Indigo::MeshRef mesh = new Indigo::Mesh();
		{
			mesh->addVertex(Indigo::Vec3f(0,0,0));
			mesh->addVertex(Indigo::Vec3f(1,0,0));
			mesh->addVertex(Indigo::Vec3f(1,1,0));
			mesh->addVertex(Indigo::Vec3f(0,1,0));
			const unsigned int vertex_indices[]   = {0, 1, 2};
			mesh->addTriangle(vertex_indices, vertex_indices, 0);
			const unsigned int vertex_indices_2[] = {0, 2, 3};
			mesh->addTriangle(vertex_indices_2, vertex_indices_2, 0);
		}
		mesh->endOfModel();

		text_quad_shape = PhysicsWorld::createJoltShapeForIndigoMesh(*mesh, PhysicsObject::ShapeType_box);
	}

	// Make spotlight meshes
	{
		MeshBuilding::MeshBuildingResults results = MeshBuilding::makeSpotlightMeshes(base_dir_path, *opengl_engine->vert_buf_allocator);
		spotlight_opengl_mesh = results.opengl_mesh_data;
		spotlight_shape = results.physics_shape;
	}

	// Make seat meshes (squashed cube)
	{
		MeshBuilding::MeshBuildingResults results = MeshBuilding::makeSeatMesh(*opengl_engine->vert_buf_allocator);
		seat_opengl_mesh = results.opengl_mesh_data;
		seat_shape = results.physics_shape;
	}

	// Make particle emitter marker meshes
	{
		MeshBuilding::MeshBuildingResults results = MeshBuilding::makeParticleEmitterMarkerMesh(*opengl_engine->vert_buf_allocator);
		particle_emitter_marker_opengl_mesh = results.opengl_mesh_data;
		particle_emitter_marker_shape = results.physics_shape;
	}

	// Make portal meshes
	{
		MeshBuilding::MeshBuildingResults results = MeshBuilding::makePortalMeshes(base_dir_path, *opengl_engine->vert_buf_allocator);
		portal_opengl_mesh = results.opengl_mesh_data;
		portal_shape = results.physics_shape;
	}

	// Make image cube meshes
	{
		MeshBuilding::MeshBuildingResults results = MeshBuilding::makeImageCube(*opengl_engine->vert_buf_allocator);
		image_cube_opengl_mesh = results.opengl_mesh_data;
		image_cube_shape = results.physics_shape;

		parcel_cube_shape = PhysicsWorld::createJoltShapeForIndigoMesh(*results.indigo_mesh, PhysicsObject::ShapeType_tri_mesh);
	}

	// Make unit-cube raymesh (used for placeholder model)
	unit_cube_shape = image_cube_shape;


	// Create single-voxel mesh for fast special-case adding of single voxel models, which are used a lot.
	{
		const js::Vector<bool, 16> mat_transparent(1, false);
		const bool need_lightmap_uvs = true;
		VoxelGroup voxel_group;
		voxel_group.voxels.push_back(Voxel(Vec3i(0,0,0), /*mat index=*/0));

		PhysicsShape single_voxel_shape;
		Reference<OpenGLMeshRenderData> single_voxel_mesh_opengl_data = ModelLoading::makeModelForVoxelGroup(voxel_group, /*subsample_factor=*/1, /*ob_to_world_matrix=*/Matrix4f::identity(), /*vert_buf_allocator=*/opengl_engine->vert_buf_allocator.ptr(), 
			/*do_opengl_stuff=*/true, need_lightmap_uvs, mat_transparent, PhysicsObject::ShapeType_box, worker_allocator.ptr(), /*physics shape out=*/single_voxel_shape);

		single_voxel_meshdata = new MeshData(/*url=*/"single voxel meshdata", single_voxel_mesh_opengl_data, &mesh_manager);

		single_voxel_shapedata = new PhysicsShapeData(/*url=*/"single voxel shapedata", PhysicsObject::ShapeType_box, single_voxel_shape, &mesh_manager);
	}


	makeShaders();


	// Make object-placement beam model
	{
		ob_placement_beam = opengl_engine->allocateObject();
		ob_placement_beam->ob_to_world_matrix = Matrix4f::identity();
		ob_placement_beam->mesh_data = opengl_engine->getCylinderMesh();

		OpenGLMaterial material;
		material.albedo_linear_rgb = toLinearSRGB(Colour3f(0.3f, 0.8f, 0.3f));
		material.transparent = true;
		material.alpha = 0.9f;

		ob_placement_beam->setSingleMaterial(material);

		// Make object-placement beam hit marker out of a sphere.
		ob_placement_marker = opengl_engine->allocateObject();
		ob_placement_marker->ob_to_world_matrix = Matrix4f::identity();
		ob_placement_marker->mesh_data = opengl_engine->getSphereMeshData();

		ob_placement_marker->setSingleMaterial(material);
	}

	{
		// Make ob_denied_move_marker
		ob_denied_move_marker = opengl_engine->allocateObject();
		ob_denied_move_marker->ob_to_world_matrix = Matrix4f::identity();
		ob_denied_move_marker->mesh_data = opengl_engine->getSphereMeshData();

		OpenGLMaterial material;
		material.albedo_linear_rgb = toLinearSRGB(Colour3f(0.8f, 0.2f, 0.2f));
		material.transparent = true;
		material.alpha = 0.9f;

		ob_denied_move_marker->setSingleMaterial(material);
	}

	// Make voxel_edit_marker model
	{
		voxel_edit_marker = opengl_engine->allocateObject();
		voxel_edit_marker->ob_to_world_matrix = Matrix4f::identity();
		voxel_edit_marker->mesh_data = opengl_engine->getCubeMeshData();

		OpenGLMaterial material;
		material.albedo_linear_rgb = toLinearSRGB(Colour3f(0.3f, 0.8f, 0.3f));
		material.transparent = true;
		material.alpha = 0.3f;

		voxel_edit_marker->setSingleMaterial(material);
	}

	// Make voxel_edit_face_marker model
	{
		voxel_edit_face_marker = opengl_engine->allocateObject();
		voxel_edit_face_marker->ob_to_world_matrix = Matrix4f::identity();
		voxel_edit_face_marker->mesh_data = opengl_engine->getUnitQuadMeshData();

		OpenGLMaterial material;
		material.albedo_linear_rgb = toLinearSRGB(Colour3f(0.3f, 0.8f, 0.3f));
		voxel_edit_face_marker->setSingleMaterial(material);
	}

	
	// TEMP: make an avatar for testing of animation retargeting etc.
#if 0
	if(false) // test_avatars.empty() && extracted_anim_data_loaded)
	{
		//const std::string path = "C:\\Users\\nick\\Downloads\\jokerwithchainPOV.vrm";
		//const std::string path = "D:\\models\\readyplayerme_nick_tpose.glb";
		//const std::string path = "D:\\models\\generic dude avatar.glb";
		const std::string path = resources_dir_path + "/" + toStdString(DEFAULT_AVATAR_MODEL_URL);
		MemMappedFile model_file(path);
		ArrayRef<uint8> model_buffer((const uint8*)model_file.fileData(), model_file.fileSize());

		js::Vector<bool> create_tris_for_mat;

		PhysicsShape physics_shape;
		Reference<OpenGLMeshRenderData> mesh_data = ModelLoading::makeGLMeshDataAndBatchedMeshForModelPath(path, model_buffer,
			opengl_engine->vert_buf_allocator.ptr(), false, /*build_physics_ob=*/true, /*build_dynamic_physics_ob=*/false, create_tris_for_mat, /*allocator=*/nullptr, physics_shape);

		const int N = 1500;
		test_avatars.resize(N);
		for(size_t q=0; q<test_avatars.size(); ++q)
		{
			AvatarRef test_avatar = new Avatar();
			test_avatars[q] = test_avatar;
			test_avatar->pos = Vec3d(3,0,2);
			test_avatar->rotation = Vec3f(1,0,0);

			const float EYE_HEIGHT = 1.67f;
			const Matrix4f to_z_up(Vec4f(1,0,0,0), Vec4f(0, 0, 1, 0), Vec4f(0, -1, 0, 0), Vec4f(0,0,0,1));
			test_avatar->avatar_settings.pre_ob_to_world_matrix = Matrix4f::translationMatrix(0, 0, -EYE_HEIGHT) * to_z_up;

			const Matrix4f ob_to_world_matrix = obToWorldMatrix(*test_avatar);


			test_avatar->graphics.skinned_gl_ob = ModelLoading::makeGLObjectForMeshDataAndMaterials(*opengl_engine, mesh_data, /*ob_lod_level=*/0, 
				test_avatar->avatar_settings.materials, /*lightmap_url=*/URLString(), /*tex_format_prefs=*/TextureFormatPreferences(/*use_basis=*/true, /*use_bc13_ktx2=*/false), *resource_manager, &arena_allocator, ob_to_world_matrix);

				
			// Load animation data
			{
				
				AnimationData extracted_anim_data;
				extracted_anim_data.readFromStream(file);

				test_avatar->graphics.skinned_gl_ob->mesh_data->animation_data.loadAndRetargetAnim(extracted_anim_data);
			}

			test_avatar->graphics.build();

			for(size_t z=0; z<test_avatar->graphics.skinned_gl_ob->materials.size(); ++z)
				test_avatar->graphics.skinned_gl_ob->materials[z].alpha = 0.5f;
			opengl_engine->objectMaterialsUpdated(*test_avatar->graphics.skinned_gl_ob);

			// for(size_t i=0; i<test_avatar->graphics.skinned_gl_ob->mesh_data->animation_data.nodes.size(); ++i)
			// {
			// 	conPrint("node " + toString(i) + ": " + test_avatar->graphics.skinned_gl_ob->mesh_data->animation_data.nodes[i].name);
			// }

			assignLoadedOpenGLTexturesToAvatarMats(test_avatar.ptr(), /*tex_format_prefs=*/this->tex_format_prefs, *opengl_engine, *resource_manager, *animated_texture_manager, &arena_allocator);

			opengl_engine->addObject(test_avatar->graphics.skinned_gl_ob);
		}
	}
#endif

	// TEMP: Load a GLB object directly into the graphics engine for testing.
	if(false)
	{
		ModelLoading::MakeGLObjectResults results;
		ModelLoading::makeGLObjectForModelFile(*opengl_engine, *opengl_engine->vert_buf_allocator, /*allocator=*/nullptr, 
			//"D:\\models\\readyplayerme_avatar_animation_18.glb", 
			"D:\\models\\BMWCONCEPTBIKE\\bike no armature.glb",
			//"N:\\glare-core\\trunk\\testfiles\\gltf\\BoxAnimated.glb", 
			/*do_opengl_stuff=*/true,
			results);

		results.gl_ob->ob_to_world_matrix = Matrix4f::rotationMatrix(Vec4f(1,0,0,0), Maths::pi_2<float>()) * Matrix4f::uniformScaleMatrix(1);
		opengl_engine->addObject(results.gl_ob);
	}

	// The preferred way to do uploads to the GPU is on a dedicated thread.  Using a dedicated thread avoids the many potential (and actual) stalls in various OpenGL calls on the main thread, even with async uploads.
	// Currently I have only implemented this on Windows.  It may be possible on some other platforms as well.
	bool allow_gl_upload_thread = true;
	try
	{
		const std::string val = PlatformUtils::getEnvironmentVariable("SUBSTRATA_ALLOW_GL_UPLOAD_THREAD");
		if(toLowerCase(val) == "false")
		{
			logMessage("!!!!! Disallowing OpenGLUploadThread usage due to SUBSTRATA_ALLOW_GL_UPLOAD_THREAD env var being set to false !!!!!");
			allow_gl_upload_thread = false;
		}
	}
	catch(glare::Exception& )
	{}

	if(ui_interface->supportsSharedGLContexts() && allow_gl_upload_thread)
	{
		opengl_upload_thread = new OpenGLUploadThread();
		opengl_upload_thread->gl_context = ui_interface->makeNewSharedGLContext();
		opengl_upload_thread->make_gl_context_current_func = [&](void* gl_context) { ui_interface->makeGLContextCurrent(gl_context); };
		opengl_upload_thread->opengl_engine = opengl_engine.ptr();
		opengl_upload_thread->out_msg_queue = &this->msg_queue;

		opengl_worker_thread_manager.addThread(opengl_upload_thread);
	}
	else
	{
		bool allow_async_GPU_uploads = true;
		try
		{
			const std::string val = PlatformUtils::getEnvironmentVariable("SUBSTRATA_ALLOW_ASYNC_GPU_UPLOADS");
			if(toLowerCase(val) == "false")
			{
				logMessage("!!!!! Disallowing async GPU upload usage due to SUBSTRATA_ALLOW_ASYNC_GPU_UPLOADS env var being set to false !!!!!");
				allow_async_GPU_uploads = false;
			}
		}
		catch(glare::Exception& )
		{}

		// If we can't create a dedicated upload thread, use async uploads with VBO/PBO pools, except on Mac on which async stuff is broken (of course).
#if !defined(__APPLE__)
		if(allow_async_GPU_uploads)
		{
			pbo_pool       = new PBOPool(low_memory_mode);
			vbo_pool       = new VBOPool(GL_ARRAY_BUFFER, low_memory_mode);
			index_vbo_pool = new VBOPool(GL_ELEMENT_ARRAY_BUFFER, low_memory_mode); // WebGL requires index data and vertex data to be kept separate
		}
#endif
	}

	checkCreateManagersAndMinimapAndBuilderAIUI();
}


GUIClient::~GUIClient()
{
	// Kill various threads before we start destroying members of GUIClient they may depend on.
	// Need to kill DownloadResourcesThread before we destroy the download_queue, which it references, for example.
	/*if(task_manager)
	{
		delete task_manager;
		task_manager = NULL;
	}*/

	shutdown();

	if(wind_audio_source)
		audio_engine.removeSource(wind_audio_source);
	wind_audio_source = NULL;

	player_physics.shutdown();

#if !defined(EMSCRIPTEN)
	if(this->client_tls_config)
		tls_config_free(this->client_tls_config);
#endif
}



void GUIClient::makeShaders()
{
	std::string use_shader_dir = base_dir_path + "/data/shaders";
#if BUILD_TESTS && defined(SUBSTRATA_DEV_TRUNK_DIR)
	// For development, load shaders straight from the repo dir.  Set with the SUBSTRATA_SHADER_TRUNK_DIR CMake cache var.
	use_shader_dir = std::string(SUBSTRATA_DEV_TRUNK_DIR) + "/shaders";
#endif
	const std::string version_directive         = opengl_engine->getVersionDirective();
	const std::string preprocessor_defines_vert = opengl_engine->getPreprocessorDefinesWithCommonVertStructs();
	const std::string preprocessor_defines      = opengl_engine->getPreprocessorDefines();

	// Make shader for parcels
	{
		parcel_shader_prog = new OpenGLProgram(
			"parcel hologram prog",
			new OpenGLShader(use_shader_dir + "/parcel_vert_shader.glsl", version_directive, preprocessor_defines_vert, GL_VERTEX_SHADER),
			new OpenGLShader(use_shader_dir + "/parcel_frag_shader.glsl", version_directive, preprocessor_defines,      GL_FRAGMENT_SHADER),
			opengl_engine->getAndIncrNextProgramIndex(),
			/*wait for build to complete=*/!opengl_engine->parallel_shader_compile_support
		);
		// Let any glare::Exception thrown fall through to below.

		// If the program is still building, OpenGLEngine::finishBuildingProg() will bind the common vert uniform blocks when it has finished.
		parcel_shader_prog->uses_vert_uniform_buf_obs = true;
		opengl_engine->addProgram(parcel_shader_prog);
		if(parcel_shader_prog->isBuilt())
			opengl_engine->bindCommonVertUniformBlocksToProgram(parcel_shader_prog);
	}
	
	// Make shader for portal
	{
		portal_shader_prog = new OpenGLProgram(
			"portal prog",
			new OpenGLShader(use_shader_dir + "/portal_vert_shader.glsl", version_directive, preprocessor_defines_vert, GL_VERTEX_SHADER),
			new OpenGLShader(use_shader_dir + "/portal_frag_shader.glsl", version_directive, preprocessor_defines     , GL_FRAGMENT_SHADER),
			opengl_engine->getAndIncrNextProgramIndex(),
			/*wait for build to complete=*/true
		);
		//portal_shader_prog->appendUserUniformInfo(UserUniformInfo::UniformType_Vec3, "campos_os");
		opengl_engine->addProgram(portal_shader_prog);

		opengl_engine->getUniformLocations(portal_shader_prog);
		opengl_engine->setStandardTextureUnitUniformsForProgram(*portal_shader_prog);
		// Let any glare::Exception thrown fall through to below.

		portal_shader_prog->uses_vert_uniform_buf_obs = true;
		opengl_engine->bindCommonVertUniformBlocksToProgram(portal_shader_prog);
	}
}


void GUIClient::shutdown()
{
	// Destroy/close all OpenGL stuff, because once glWidget is destroyed, the OpenGL context is destroyed, so we can't free stuff properly.

	this->msg_queue.clear();

	load_item_queue.clear();


	model_and_texture_loader_task_manager.cancelAndWaitForTasksToComplete();

	// End any recording in progress, so the VideoEncodeTask finalises the video file and finishes.  Then wait for it.
	video_recorder.stopRecording(/*stop time=*/Clock::getTimeSinceInit());
	delete video_encode_task_manager;
	video_encode_task_manager = nullptr;

	opengl_worker_thread_manager.killThreadsBlocking();

	model_loaded_messages_to_process.clear();
	texture_loaded_messages_to_process.clear();
	splat_loaded_messages_to_process.clear();
	async_model_loaded_messages_to_process.clear();
	async_texture_loaded_messages_to_process.clear();


	// Clear web_view_obs - will close QWebEngineViews
	for(auto entry : web_view_obs)
	{
		entry->web_view_data = NULL;
	}
	web_view_obs.clear();

	// Clear browser_vid_player_obs
	for(auto entry : browser_vid_player_obs)
	{
		entry->browser_vid_player = NULL;
	}
	browser_vid_player_obs.clear();

	// Clear obs_with_animated_tex - will close video readers
	for(auto entry : obs_with_animated_tex)
	{
		entry->animated_tex_data = NULL;
	}
	obs_with_animated_tex.clear();

	for(size_t i=0; i<test_avatars.size(); ++i)
		test_avatars[i]->graphics.destroy(*opengl_engine, *physics_world, /*destroy gear models=*/true); // Remove any OpenGL object for it


	disconnectFromServerAndClearAllObjects();

	splat_data_cache.clear();
	
	if(biome_manager)
	{
		delete biome_manager;
		biome_manager = nullptr;
	}

	// Remove the notifications from the UI
	for(auto it = notifications.begin(); it != notifications.end(); ++it)
		gl_ui->removeWidget(it->text_view); 
	notifications.clear();

	checkRemoveAndDeleteWidget(gl_ui, video_recording_indicator);

	script_message_ui = nullptr;

	default_array_tex = nullptr;
	processing_placeholder_texture = nullptr;

	misc_info_ui.destroy();

	ob_info_ui.destroy();

	gesture_ui.destroy();
	
	hud_ui.destroy();

	chat_ui.destroy();

	key_help_ui = nullptr;

	builder_ai_ui = nullptr;

	photo_mode_ui = nullptr;

	gear_inventory_ui = nullptr;

	minimap = nullptr;

	lua_script_ui = nullptr;

	lua_script_particles = nullptr; // Removes any remaining emitters, so must be done while opengl_engine is still alive.

	removePrecipitationEmitter(); // Likewise must be done while opengl_engine is still alive.

	if(gl_ui.nonNull())
	{
		gl_ui->destroy();
		gl_ui = NULL;
	}


	ground_quad_mesh_opengl_data = NULL;
	hypercard_quad_opengl_mesh = NULL;
	image_cube_opengl_mesh = NULL;
	spotlight_opengl_mesh = NULL;
	seat_opengl_mesh = NULL;
	particle_emitter_marker_opengl_mesh = nullptr;
	particle_emitter_marker_shape = PhysicsShape();
	portal_opengl_mesh = NULL;
	portal_shape = PhysicsShape();
	cur_loading_mesh_data = NULL;
	single_voxel_meshdata = NULL;
	single_voxel_shapedata = NULL;

	ob_placement_beam = NULL;
	ob_placement_marker = NULL;
	voxel_edit_marker = NULL;
	voxel_edit_face_marker = NULL;
	ob_denied_move_marker = NULL;
	ob_denied_move_markers.clear();
	aabb_os_vis_gl_ob = NULL;
	aabb_ws_vis_gl_ob = NULL;
	selected_ob_vis_gl_obs.clear();
	transform_gizmo = NULL;
	player_phys_debug_spheres.clear();
	wheel_gl_objects.clear();
	car_body_gl_object = NULL;
	mouseover_selected_gl_ob = NULL;

	
	client_thread_manager.killThreadsBlocking();
	client_udp_handler_thread_manager.killThreadsBlocking();
	mic_read_thread_manager.killThreadsBlocking();
	resource_upload_thread_manager.killThreadsBlocking();
	resource_download_thread_manager.killThreadsBlocking();
	net_resource_download_thread_manager.killThreadsBlocking();
	save_resources_db_thread_manager.killThreadsBlocking();
#if !EMSCRIPTEN
	garbage_deleter_thread_manager.killThreadsBlocking();
#endif
	

	model_and_texture_loader_task_manager.cancelAndWaitForTasksToComplete();

	this->msg_queue.clear();

	opengl_worker_thread_manager.killThreadsBlocking();
	if(opengl_upload_thread)
	{
		// Make sure the allocators are destroyed after opengl_upload_thread as opengl_upload_thread has a message queue that might have messages from these allocators.
		Reference<glare::FastPoolAllocator> upload_texture_msg_allocator       = opengl_upload_thread->upload_texture_msg_allocator;
		Reference<glare::FastPoolAllocator> animated_texture_updated_allocator = opengl_upload_thread->animated_texture_updated_allocator;
		opengl_upload_thread = NULL;
	}

	pbo_pool = NULL;
	vbo_pool = NULL;
	index_vbo_pool = NULL;
	pbo_async_tex_loader.clear();
	async_geom_loader.clear();
	async_index_geom_loader.clear();


	mesh_manager.clear(); // Mesh manager has references to cached/unused meshes, so need to zero out the references before we shut down the OpenGL engine.

	animated_texture_manager = NULL;

	this->opengl_engine = NULL;

	texture_server = NULL;
}


void GUIClient::startDownloadingResource(const URLString& url, const Vec4f& centroid_ws, float aabb_ws_longest_len, const DownloadingResourceInfo& resource_info)
{
	ZoneScoped; // Tracy profiler
	assert(url.get_allocator().arena_allocator == nullptr);
	assert(resource_info.used_by_other || resource_info.used_by_terrain || !resource_info.using_objects.using_object_uids.empty());

	//conPrint("-------------------GUIClient::startDownloadingResource()-------------------\nURL: " + url);
	//if(shouldStreamResourceViaHTTP(url))
	//	return;

	ResourceRef resource = resource_manager->getOrCreateResourceForURL(url);
	if(resource->getState() != Resource::State_NotPresent) // If it is getting downloaded, or is downloaded:
	{
		//conPrint("Already present or being downloaded, skipping...");
		return;
	}

	if(resource_manager->isInDownloadFailedURLs(url))
	{
		//conPrint("startDownloadingResource(): Skipping download due to having failed: " + url);
		return;
	}

	try
	{
		if(this->URL_to_downloading_info.count(url) == 0)
		{
			this->URL_to_downloading_info[url] = resource_info;
		}
		else
		{
			// Merge
			DownloadingResourceInfo& existing_info = this->URL_to_downloading_info[url];
			existing_info.used_by_terrain   = existing_info.used_by_terrain   || resource_info.used_by_terrain;
			existing_info.used_by_other     = existing_info.used_by_other     || resource_info.used_by_other;

			if(!resource_info.using_objects.using_object_uids.empty())
				existing_info.using_objects.using_object_uids.push_back(resource_info.using_objects.using_object_uids[0]);
		}

		if(hasPrefix(url, "http://") || hasPrefix(url, "https://"))
		{
			this->net_resource_download_thread_manager.enqueueMessage(new DownloadResourceMessage(url));
			num_net_resources_downloading++;
		}
		else
		{
			// conPrint("Queued resource to download...");
			this->download_queue.enqueueOrUpdateItem(url, centroid_ws, /*size factor=*/DownloadQueueItem::sizeFactorForAABBWS(aabb_ws_longest_len));
		}
	}
	catch(glare::Exception& e)
	{
		conPrint("Failed to parse URL '" + toStdString(url) + "': " + e.what());
	}
}


bool GUIClient::checkAddTextureToProcessingSet(const OpenGLTextureKey& path)
{
	auto res = textures_processing.insert(path);
	return res.second; // Was texture inserted? (will be false if already present in set)
}


bool GUIClient::checkAddModelToProcessingSet(const URLString& url, PhysicsObject::ShapeType physics_shape_type)
{
	ModelProcessingKey key(url, physics_shape_type);
	auto res = models_processing.insert(key);
	return res.second; // Was model inserted? (will be false if already present in set)
}


static void enqueueMessageToSend(ClientThread& client_thread, SocketBufferOutStream& packet)
{
	MessageUtils::updatePacketLengthField(packet);

	client_thread.enqueueDataToSend(packet.buf);
}


void GUIClient::sendChatMessage(const std::string& message)
{
	//conPrint("GUIClient::sendChatMessage()");

	if(this->connection_state == ServerConnectionState_NotConnected)
	{
		showErrorNotification("Can't send a chat message when not connected to server.");
	}
	else
	{
		// Make message packet and enqueue to send
		MessageUtils::initPacket(scratch_packet, Protocol::ChatMessageID);
		scratch_packet.writeStringLengthFirst(message);

		enqueueMessageToSend(*client_thread, scratch_packet);
	}
}


void GUIClient::requestServerScriptOutputForObject(UID ob_uid)
{
	// Servers older than protocol version 59 don't know GetScriptOutputForObject, and disconnect clients that send unknown messages.
	if(client_thread.nonNull() && (this->connection_state != ServerConnectionState_NotConnected) && (this->server_protocol_version >= 59))
	{
		MessageUtils::initPacket(scratch_packet, Protocol::GetScriptOutputForObject);
		writeToStream(ob_uid, scratch_packet);

		enqueueMessageToSend(*client_thread, scratch_packet);
	}
}


bool GUIClient::checkAddAudioToProcessingSet(const AudioProcessingKey& key)
{
	auto res = audio_processing.insert(key);
	return res.second; // Was audio inserted? (will be false if already present in set)
}


bool GUIClient::checkAddScriptToProcessingSet(const std::string& script_content) // returns true if was not in processed set (and hence this call added it), false if it was.
{
	auto res = script_content_processing.insert(script_content);
	return res.second; // Was inserted? (will be false if already present in set)
}


// Is non-empty and has a supported image extension.
// Mp4 files will be handled with other code, not loaded in a LoadTextureTask, so we want to return false for mp4 extensions.
static inline bool isValidImageTextureURL(const string_view URL)
{
	return !URL.empty() && ImageDecoding::hasSupportedImageExtension(URL);
}


static inline bool isValidLightMapURL(OpenGLEngine& opengl_engine, const string_view URL)
{
	if(URL.empty())
		return false;
	else
	{
		if(ImageDecoding::hasSupportedImageExtension(URL))
		{
			// KTX and KTX2 files used for lightmaps use bc6h compression, which mac and some web platforms don't support.  So don't try and load them if we don't support BC6H.
			if(opengl_engine.texture_compression_BC6H_support)
				return true;
			else
			{
				const string_view extension = getExtensionStringView(URL);
				return (extension != "ktx") && (extension != "ktx2"); 
			}
		}
		else
			return false;
	}
}


// Called when server_has_basis_textures and server_has_bc13_ktx2_textures are set (on connection), and when opengl_engine is set.
void GUIClient::updateTextureFormatPreferences()
{
	// _bc13.ktx2 textures are BC1/BC3 (DXT1/DXT5), so need S3TC support on the GPU (always present on desktop GPUs, may be missing in WebGL on mobile devices).
	const bool gpu_supports_bc13 = opengl_engine && opengl_engine->texture_compression_s3tc_support;
	this->tex_format_prefs = TextureFormatPreferences(/*use_basis=*/this->server_has_basis_textures, /*use_bc13_ktx2=*/this->server_has_bc13_ktx2_textures && gpu_supports_bc13);
}


// Start loading texture, if present
void GUIClient::startLoadingTextureIfPresent(const URLString& tex_url, const Vec4f& centroid_ws, float aabb_ws_longest_len, float max_task_dist, float importance_factor, 
	const TextureParams& tex_params)
{
	if(isValidImageTextureURL(tex_url))
	{
		ResourceRef resource = resource_manager->getExistingResourceForURL(tex_url);
		if(resource.nonNull() && (resource->getState() == Resource::State_Present)) // If the texture is present on disk:
		{
			const OpenGLTextureKey local_abs_tex_path = OpenGLTextureKey(resource_manager->getLocalAbsPathForResource(*resource));

			startLoadingTextureForLocalPath(local_abs_tex_path, resource, centroid_ws, aabb_ws_longest_len, max_task_dist, importance_factor, tex_params);
		}
	}
}


void GUIClient::startLoadingTextureForLocalPath(const OpenGLTextureKey& local_abs_tex_path, const ResourceRef& resource, const Vec4f& centroid_ws, float aabb_ws_longest_len, float max_task_dist, float importance_factor, 
		const TextureParams& tex_params)
{
	//assert(resource_manager->getExistingResourceForURL(tex_url).nonNull() && resource_manager->getExistingResourceForURL(tex_url)->getState() == Resource::State_Present);
	if(!opengl_engine->isOpenGLTextureInsertedForKey(local_abs_tex_path)) // If texture is not uploaded to GPU already:
	{
		const bool just_added = checkAddTextureToProcessingSet(local_abs_tex_path); // If not being loaded already:
		const LoadItemQueueKey queue_key(resource->URL, LoadItemQueueKey::Type_Texture);
		if(just_added)
		{
			// conPrint("Adding LoadTextureTask for texture '" + local_abs_tex_path + "'...");
			const bool used_by_terrain = this->terrain_system.nonNull() && this->terrain_system->isTextureUsedByTerrain(local_abs_tex_path);

			Reference<LoadTextureTask> task = new LoadTextureTask(opengl_engine, resource_manager, &this->msg_queue, local_abs_tex_path, resource, tex_params, used_by_terrain, worker_allocator, texture_loaded_msg_allocator,
				opengl_upload_thread, getMaxTextureDim());

			load_item_queue.enqueueItem(
				queue_key,
				centroid_ws, 
				aabb_ws_longest_len, 
				task,
				max_task_dist, 
				importance_factor
			);
		}
		else
		{
			load_item_queue.checkUpdateItemPosition(queue_key, centroid_ws, aabb_ws_longest_len, importance_factor);
		}
	}
}


// max_dist_for_ob_lod_level: maximum distance from camera at which the object will still be at ob_lod_level.
// max_dist_for_ob_lod_level_clamped_0: maximum distance from camera at which the object will still be at max(0, ob_lod_level).   [e.g. treats level -1 as 0]
void GUIClient::startLoadingTextureForObjectOrAvatar(const UID& ob_uid, const UID& avatar_uid, const Vec4f& centroid_ws, float aabb_ws_longest_len, float max_dist_for_ob_lod_level, float max_dist_for_ob_lod_level_clamped_0, float importance_factor, const WorldMaterial& world_mat, int ob_lod_level, 
	const URLString& texture_url, bool tex_has_alpha, bool use_sRGB, bool allow_compression)
{
	glare::ArenaFrame frame(arena_allocator);
	const WorldMaterial::GetURLOptions get_url_options(this->tex_format_prefs, /*arena allocator=*/&arena_allocator);

	const URLString temp_lod_tex_url = world_mat.getLODTextureURLForLevel(get_url_options, texture_url, ob_lod_level, tex_has_alpha);

	// If the material has minimum LOD level = 0, and the current object LOD level is -1, then we want to use the max distance for LOD level 0, not for -1.
	float use_max_dist_for_ob_lod_level;
	if((ob_lod_level == -1) && (world_mat.minLODLevel() == 0))
		use_max_dist_for_ob_lod_level = max_dist_for_ob_lod_level_clamped_0;
	else
		use_max_dist_for_ob_lod_level = max_dist_for_ob_lod_level;


	const URLString lod_tex_url(temp_lod_tex_url, glare::STLArenaAllocator<char>()); // Make copy with no allocator.

	if(ob_uid.valid())
		this->loading_texture_URL_to_world_ob_UID_map[lod_tex_url].insert(ob_uid);
	else if(avatar_uid.valid())
		this->loading_texture_URL_to_avatar_UID_map[lod_tex_url].insert(avatar_uid);


	TextureParams tex_params;
	tex_params.use_sRGB = use_sRGB;
	tex_params.allow_compression = allow_compression;
	startLoadingTextureIfPresent(lod_tex_url, centroid_ws, aabb_ws_longest_len, use_max_dist_for_ob_lod_level, importance_factor, tex_params);
}


void GUIClient::startLoadingTexturesForObject(const WorldObject& ob, int ob_lod_level, float max_dist_for_ob_lod_level, float max_dist_for_ob_lod_level_clamped_0)
{
	// Process model materials - start loading any textures that are present on disk, and not already loaded and processed:
	for(size_t i=0; i<ob.materials.size(); ++i)
	{
		const WorldMaterial* mat = ob.materials[i].ptr();
		startLoadingMaterialTexturesForObOrAvatar(mat, ob.uid, /*avatar uid=*/UID::invalidUID(), ob.getCentroidWS(), ob.getAABBWSLongestLength(), max_dist_for_ob_lod_level, max_dist_for_ob_lod_level_clamped_0, /*importance factor=*/1.f, ob_lod_level);
	}

	// Start loading lightmap
	if(this->use_lightmaps && isValidLightMapURL(*opengl_engine, ob.lightmap_url))
	{
		glare::ArenaFrame frame(arena_allocator);
		const URLString temp_lod_tex_url = WorldObject::getLODLightmapURLForLevel(ob.lightmap_url, ob_lod_level, &arena_allocator);

		ResourceRef resource = resource_manager->getExistingResourceForURL(temp_lod_tex_url);
		if(resource.nonNull() && (resource->getState() == Resource::State_Present)) // If the texture is present on disk:
		{
			const OpenGLTextureKey tex_path = OpenGLTextureKey(resource_manager->getLocalAbsPathForResource(*resource));

			if(!opengl_engine->isOpenGLTextureInsertedForKey(tex_path)) // If texture is not uploaded to GPU already:
			{
				const URLString lod_tex_url(temp_lod_tex_url, glare::STLArenaAllocator<char>()); // Make copy with no allocator.

				const bool just_added = checkAddTextureToProcessingSet(tex_path); // If not being loaded already:
				if(just_added)
				{
					TextureParams tex_params;
					// For lightmaps, don't use mipmaps, for a couple of reasons:
					// If we use trilinear filtering, we get leaking of colours past geometry edges at lower mip levels.
					// Also we don't have code to generate mipmaps for floating point data currently, and hence have to rely on the OpenGL driver which can be slow.
					// This code is also in startDownloadingResourcesForObject().
					tex_params.filtering = OpenGLTexture::Filtering_Bilinear;
					tex_params.use_mipmaps = false;
					const LoadItemQueueKey queue_key(lod_tex_url, LoadItemQueueKey::Type_Texture);
					load_item_queue.enqueueItem(queue_key, ob, 
						new LoadTextureTask(opengl_engine, resource_manager, &this->msg_queue, tex_path, resource, tex_params, /*is_terrain_map=*/false, worker_allocator, texture_loaded_msg_allocator, opengl_upload_thread, getMaxTextureDim()), 
						max_dist_for_ob_lod_level_clamped_0); // Lightmaps don't have LOD level -1 so used max dist for LOD level >= 0.
				}
				// Lightmaps are only used by a single object, so there should be no other uses of the lightmap, so don't need to call load_item_queue.checkUpdateItemPosition()

				this->loading_texture_URL_to_world_ob_UID_map[lod_tex_url].insert(ob.uid);
			}
		}
	}
}


void GUIClient::startLoadingTexturesForAvatar(const Avatar& av, int ob_lod_level, float max_dist_for_ob_lod_level)
{
	// Prioritise loading our avatar first.
	const float our_avatar_importance_factor = av.our_avatar ? 1.0e4f : 1.f;

	// Process model materials - start loading any textures that are present on disk, and not already loaded and processed:
	for(size_t i=0; i<av.avatar_settings.materials.size(); ++i)
	{
		startLoadingMaterialTexturesForObOrAvatar(av.avatar_settings.materials[i].ptr(), /*ob uid=*/UID::invalidUID(), av.uid, av.pos.toVec4fPoint(), /*aabb_ws_longest_len=*/1.8f, max_dist_for_ob_lod_level, max_dist_for_ob_lod_level, our_avatar_importance_factor, ob_lod_level);
	}

	// Process gear item materials
	for(size_t z=0; z<av.equipped_gear.items.size(); ++z)
	{
		GearItem* item = av.equipped_gear.items[z].ptr();
		for(size_t i=0; i<item->materials.size(); ++i)
			startLoadingMaterialTexturesForObOrAvatar(item->materials[i].ptr(), /*ob uid=*/UID::invalidUID(), av.uid, av.pos.toVec4fPoint(), /*aabb_ws_longest_len=*/1.8f, max_dist_for_ob_lod_level, max_dist_for_ob_lod_level, our_avatar_importance_factor, ob_lod_level);
	}
}


void GUIClient::startLoadingMaterialTexturesForObOrAvatar(const WorldMaterial* mat, UID ob_uid, UID av_uid, Vec4f pos, float aabb_ws_longest_len, float max_dist_for_ob_lod_level, float max_dist_for_ob_lod_level_clamped_0, float importance_factor, int ob_lod_level)
{
	if(!mat->colour_texture_url.empty())
		startLoadingTextureForObjectOrAvatar(ob_uid, av_uid, pos, aabb_ws_longest_len, max_dist_for_ob_lod_level, max_dist_for_ob_lod_level_clamped_0, importance_factor, *mat, ob_lod_level, mat->colour_texture_url, mat->colourTexHasAlpha(), /*use_sRGB=*/true, /*allow compression=*/true);
	if(!mat->emission_texture_url.empty())
		startLoadingTextureForObjectOrAvatar(ob_uid, av_uid, pos, aabb_ws_longest_len, max_dist_for_ob_lod_level, max_dist_for_ob_lod_level_clamped_0, importance_factor, *mat, ob_lod_level, mat->emission_texture_url, /*has_alpha=*/false, /*use_sRGB=*/true, /*allow compression=*/true);
	if(!mat->roughness.texture_url.empty())
		startLoadingTextureForObjectOrAvatar(ob_uid, av_uid, pos, aabb_ws_longest_len, max_dist_for_ob_lod_level, max_dist_for_ob_lod_level_clamped_0, importance_factor, *mat, ob_lod_level, mat->roughness.texture_url, /*has_alpha=*/false, /*use_sRGB=*/false, /*allow compression=*/true);
	if(!mat->normal_map_url.empty())
		startLoadingTextureForObjectOrAvatar(ob_uid, av_uid, pos, aabb_ws_longest_len, max_dist_for_ob_lod_level, max_dist_for_ob_lod_level_clamped_0, importance_factor, *mat, ob_lod_level, mat->normal_map_url, /*has_alpha=*/false, /*use_sRGB=*/false, /*allow compression=*/false);
}


static void removeAnimatedTextureUse(GLObject& ob, AnimatedTextureManager& animated_texture_manager)
{
	const size_t materials_size = ob.materials.size();
	for(size_t z=0; z<materials_size; ++z)
	{
		OpenGLMaterial& mat = ob.materials[z];

		if(mat.albedo_texture && mat.albedo_texture->hasMultiFrameTextureData())
			animated_texture_manager.removeTextureUse(mat.albedo_texture, &ob, z);

		if(mat.emission_texture && mat.emission_texture->hasMultiFrameTextureData())
			animated_texture_manager.removeTextureUse(mat.emission_texture, &ob, z);

		if(mat.normal_map && mat.normal_map->hasMultiFrameTextureData())
			animated_texture_manager.removeTextureUse(mat.normal_map, &ob, z);

		if(mat.metallic_roughness_texture && mat.metallic_roughness_texture->hasMultiFrameTextureData())
			animated_texture_manager.removeTextureUse(mat.metallic_roughness_texture, &ob, z);
	}
}


void GUIClient::removeAndDeleteGLObjectsForOb(WorldObject& ob)
{
	if(ob.opengl_engine_ob)
	{
		removeAnimatedTextureUse(*ob.opengl_engine_ob, *animated_texture_manager);
		opengl_engine->removeObject(ob.opengl_engine_ob);
	}

	if(ob.opengl_light)
		opengl_engine->removeLight(ob.opengl_light);

	// Splat objects aren't drawn via opengl_engine_ob (which stays null for them), but by the engine's splat renderer,
	// so they are removed by handle instead.
	if(ob.splat_handle != GaussianSplatRenderer::invalid_handle)
	{
		opengl_engine->getSplatRenderer().removeObject(ob.splat_handle);
		ob.splat_handle = GaussianSplatRenderer::invalid_handle;
	}

	removeParticleEmitterForObject(ob);

	ob.opengl_engine_ob = NULL;

	ob.mesh_manager_data = NULL;

	ob.loading_or_loaded_model_lod_level = -10;
	ob.loading_or_loaded_lod_level = -10;
	ob.using_placeholder_model = false;
}


void GUIClient::removeAndDeleteGLAndPhysicsObjectsForOb(WorldObject& ob)
{
	removeAndDeleteGLObjectsForOb(ob);

	destroyVehiclePhysicsControllingObject(&ob); // Destroy any vehicle controller controlling this object, as vehicle controllers have pointers to physics bodies, which we can't leave dangling.

	checkRemoveObAndSetRefToNull(physics_world, ob.physics_object);

	ob.mesh_manager_shape_data = NULL;

	if(this->seat_sitting_on == &ob)
		this->seat_sitting_on = nullptr;

	// TOOD: removeObScriptingInfo(&ob);
}


/*
60 m is roughly the distance at which a source with volume factor 1 becomes inaudible, with a reasonable system volume level.

intensity I = A^2 / r^2

suppose we have some volume amplitude scale s.

I_s = (s A / r_s)^2
I_s = s^2 (A / r_s)^2

Solving for same intensity for unscaled and scaled source: (I = I_s)
A^2 / r^2 = s^2 A^2 / r_s^2

1 /r^2 = s^2 / r_s^2
r_s^2 / r^2 = s^2

r_s / r = s

*/
static inline float maxAudioDistForSourceVolFactor(float volume_factor)
{
	return 60.f * volume_factor;
}


// Returns false if the resource is already being loaded, or is already loaded into e.g. the opengl engine.
// Also returns false if it's audio that is past the max audio distance etc.
bool GUIClient::isResourceCurrentlyNeededForObjectGivenIsDependency(const URLString& url, const WorldObject* ob) const
{
	ZoneScoped; // Tracy profiler

	// conPrint("isResourceCurrentlyNeededForObjectGivenIsDependency: url: " + url);

	const string_view extension = getExtensionStringView(url);

	if(ImageDecoding::isSupportedImageExtension(extension))
	{
		// If it's already loaded into the opengl engine, don't download it.
		ResourceRef resource = resource_manager->getOrCreateResourceForURL(url); // NOTE: don't want to add resource here ideally.
		const std::string local_path = resource_manager->getLocalAbsPathForResource(*resource);

		const OpenGLTextureKey key(local_path);

		// If we are already processing this file, don't download it.
		if(textures_processing.count(key) > 0)
			return false;

		if(opengl_engine->isOpenGLTextureInsertedForKey(key))
			return false;
	}
	else if(StringUtils::equalCaseInsensitive(extension, "sog"))
	{
		// Splat clouds are cached in splat_data_cache rather than mesh_manager, and are never dynamic.
		if(models_processing.count(ModelProcessingKey(url, PhysicsObject::ShapeType_tri_mesh)) > 0)
			return false;
		if(splat_data_cache.count(url) > 0)
			return false;
	}
	else
	{
		if(ModelLoading::isSupportedModelExtension(extension))
		{
			const PhysicsObject::ShapeType shape_type = getShapeTypeWantedForOb(*ob); // Work out what kind of physics shape to build.

			if(models_processing.count(ModelProcessingKey(url, shape_type)) > 0)
				return false;
			if(mesh_manager.getMeshData(url))
				return false;
		}
		else
		{
			if(FileTypes::isSupportedAudioFileExtension(extension))
			{
				if(audio_processing.count(AudioProcessingKey(url, /*mem_map_file=*/false)) > 0 || audio_processing.count(AudioProcessingKey(url, /*mem_map_file=*/true)) > 0)
					return false;

				const double ob_dist = ob->pos.getDist(cam_controller.getPosition());
				const bool in_range = ob_dist < maxAudioDistForSourceVolFactor(ob->audio_volume);
				if(!in_range)
				{
					// conPrint("'" + url + "' is not in range.");
					return false;
				}
			}
			else
			{
				if(FileTypes::isSupportedVideoFileExtension(extension))
				{
					const double ob_dist = ob->pos.getDist(cam_controller.getPosition());
					const double max_play_dist = AnimatedTexData::maxVidPlayDist();
					const bool in_range = ob_dist < max_play_dist;
					if(!in_range)
						return false;
				}
				else
				{
					// Else not any kind of valid extension.
					return false;
				}
			}
		}
	}

	// conPrint("isResourceCurrentlyNeededForObjectGivenIsDependency: returning true for url: " + url);
	return true;
}


// Does the resource with the given URL need to be loaded by this object?
// True iff the resource is used by the object, and it's not already loaded or being loaded.
// Called handling ResourceDownloadedMessage
bool GUIClient::isResourceCurrentlyNeededForObject(const URLString& url, const WorldObject* ob) const
{
	// conPrint("isResourceCurrentlyNeededForObject(): " + url + ", ob: " + ob->uid.toString());
	if(!ob->in_proximity)
	{
		// conPrint("!ob->in_proximity");
		return false;
	}

	const int ob_lod_level = ob->current_lod_level;
	if(ob_lod_level < -1)
	{
		// conPrint("ob_lod_level < -1: " + toString(ob->current_lod_level));
		return false;
	}

	glare::ArenaFrame frame(arena_allocator);
	glare::STLArenaAllocator<DependencyURL> stl_arena_allocator(&arena_allocator);

	WorldObject::GetDependencyOptions options;
	options.tex_format_prefs = this->tex_format_prefs;
	options.include_lightmaps = this->use_lightmaps;
	options.get_optimised_mesh = this->server_has_optimised_meshes;
	options.opt_mesh_version = this->server_opt_mesh_version;
	options.allocator = &arena_allocator;

	DependencyURLSet dependency_URLs(std::less<DependencyURL>(), stl_arena_allocator);
	ob->getDependencyURLSet(ob_lod_level, options, dependency_URLs);

	if(dependency_URLs.count(DependencyURL(url)) == 0) // TODO: handle sRGB stuff. Current DependencyURL operator < doesn't take into account sRGB etc.
		return false;
	/*bool found = false;
	for(auto it=dependency_URLs.begin(); it != dependency_URLs.end(); ++it)
		if(it->URL == url)
		{
			found = true;
			break;
		}
	if(!found)
	{
		// conPrint("not a dependency.");
		return false;
	}*/

	return isResourceCurrentlyNeededForObjectGivenIsDependency(url, ob);
}


// Does the resource with the given URL need to be loaded?
// Called handling ResourceDownloadedMessage and by EmscriptenResourceDownloader
bool GUIClient::isDownloadingResourceCurrentlyNeeded(const URLString& URL) const
{
	auto res = URL_to_downloading_info.find(URL);
	if(res != URL_to_downloading_info.end())
	{
		const DownloadingResourceInfo& info = res->second;
		if(info.used_by_other || info.used_by_terrain)
			return true;

		// See if the resource is needed by a WorldObject:
		Lock lock(this->world_state->mutex);
		for(size_t i=0; i<info.using_objects.using_object_uids.size(); ++i)
		{
			// Lookup WorldObject for UID
			auto ob_res = world_state->objects.find(info.using_objects.using_object_uids[i]);
			if(ob_res != world_state->objects.end())
			{
				WorldObject* ob = ob_res.getValue().ptr();
				if(isResourceCurrentlyNeededForObject(URL, ob))
					return true;
			}
		}
	}

	return false;
}


void GUIClient::handleAnimationFilePickedFromEmscripten(const std::string& local_anim_path)
{
	gesture_ui.handleAnimationFilePickedFromEmscripten(local_anim_path);
}


// Handle finished downloading a ".subanim" file.
// For emscripten, load from 'loaded_buffer' memory buffer instead of from resource on disk.
void GUIClient::handleDownloadedAnimationResource(const std::string& local_path, const ResourceRef& resource, Reference<LoadedBuffer> loaded_buffer) 
{
	conPrint("GUIClient::handleDownloadedAnimationResource(): local_path: " + local_path);

	try
	{
		if(loaded_buffer)
			animation_manager.loadAnimFromBuffer(resource->URL, loaded_buffer); // Explicitly load into the animation manager from the in-mem buffer (loaded_buffer) instead of from disk/resource manager.

		// Iterate over avatars, perform gesture for any avatars that were waiting for the gesture anim to download.
		{
			Lock lock(this->world_state->mutex);

			for(auto it = this->world_state->avatars.begin(); it != this->world_state->avatars.end(); ++it)
			{
				Avatar* av = it->second.getPointer();
				if(av->pending_gesture_URL == resource->URL)
				{
					const double cur_time = Clock::getTimeSinceInit();
					av->performPendingGesture(cur_time, animation_manager, *resource_manager);
				}
			}
		}
	}
	catch(glare::Exception& e)
	{
		logAndConPrintMessage("Error while loading animation: " + e.what());
	}
}


// For every resource that the object uses (model, textures etc..), if the resource is not present locally, start downloading it, if we are not already downloading it.
void GUIClient::startDownloadingResourcesForObject(WorldObject* ob, int ob_lod_level)
{
	ZoneScoped; // Tracy profiler
	ZoneText(ob->uid.toString().c_str(), ob->uid.toString().size());

	// conPrint("startDownloadingResourcesForObject: ob_lod_level: " + toString(ob_lod_level));

	glare::ArenaFrame frame(arena_allocator);
	glare::STLArenaAllocator<DependencyURL> stl_arena_allocator(&arena_allocator);

	WorldObject::GetDependencyOptions options;
	options.tex_format_prefs = this->tex_format_prefs;
	options.include_lightmaps = this->use_lightmaps;
	options.get_optimised_mesh = this->server_has_optimised_meshes;
	options.opt_mesh_version = this->server_opt_mesh_version;
	options.allocator = &arena_allocator;

	DependencyURLSet dependency_URLs(std::less<DependencyURL>(), stl_arena_allocator);

	ob->getDependencyURLSet(ob_lod_level, options, dependency_URLs);

	for(auto it = dependency_URLs.begin(); it != dependency_URLs.end(); ++it)
	{
		const DependencyURL& url_info = *it;
		const URLString& url = url_info.URL;
		
		if(!resource_manager->isFileForURLPresent(url))
		{
			if(isResourceCurrentlyNeededForObjectGivenIsDependency(url, ob))
			{
				DownloadingResourceInfo info;
				info.texture_params.use_sRGB = url_info.use_sRGB;
				if(url_info.is_lightmap)
				{
					// conPrint("Resource '" + url + "' is a lightmap, setting use_mipmaps false etc.");
					// This code is also in startLoadingTexturesForObject()
					info.texture_params.filtering = OpenGLTexture::Filtering_Bilinear;
					info.texture_params.use_mipmaps = false;
				}

				const PhysicsObject::ShapeType shape_type = getShapeTypeWantedForOb(*ob); // Work out what kind of physics shape to build.

				info.physics_shape_type = shape_type;
				info.pos = ob->pos;
				info.size_factor = LoadItemQueueItem::sizeFactorForAABBWS(ob->getAABBWSLongestLength(), /*importance_factor=*/1.f);
				info.using_objects.using_object_uids.push_back(ob->uid);

				// Copy URL to one not allocated from arena.
				startDownloadingResource(URLString(url.begin(), url.end()), ob->getCentroidWS(), ob->getAABBWSLongestLength(), info);
			}
		}
	}
}


void GUIClient::startDownloadingResourcesForAvatar(Avatar* avatar, int ob_lod_level)
{
	glare::ArenaFrame frame(arena_allocator);
	glare::STLArenaAllocator<DependencyURL> stl_arena_allocator(&arena_allocator);

	Avatar::GetDependencyOptions options;
	options.get_optimised_mesh = this->server_has_optimised_meshes;
	options.tex_format_prefs = this->tex_format_prefs;
	options.opt_mesh_version = this->server_opt_mesh_version;

	DependencyURLSet dependency_URLs(std::less<DependencyURL>(), stl_arena_allocator);

	avatar->getDependencyURLSet(ob_lod_level, options, dependency_URLs);

	for(auto it = dependency_URLs.begin(); it != dependency_URLs.end(); ++it)
	{
		const DependencyURL& url_info = *it;
		const URLString& url = url_info.URL;

		const bool has_video_extension = FileTypes::hasSupportedVideoFileExtension(url);

		if(has_video_extension || ImageDecoding::hasSupportedImageExtension(url) || ModelLoading::hasSupportedModelExtension(url))
		{
			// Only download mp4s if the camera is near them in the world.
			bool in_range = true;
			if(has_video_extension)
			{
				const double ob_dist = avatar->pos.getDist(cam_controller.getPosition());
				const double max_play_dist = AnimatedTexData::maxVidPlayDist();
				in_range = ob_dist < max_play_dist;
			}

			if(in_range && !resource_manager->isFileForURLPresent(url))// && !stream)
			{
				const float our_avatar_importance_factor = avatar->our_avatar ? 1.0e4f : 1.f;

				DownloadingResourceInfo info;
				info.texture_params.use_sRGB = url_info.use_sRGB;
				info.physics_shape_type = PhysicsObject::ShapeType_tri_mesh; // Shouldn't be used
				info.pos = avatar->pos;
				info.size_factor = LoadItemQueueItem::sizeFactorForAABBWS(/*aabb_ws_longest_len=*/1.8f, our_avatar_importance_factor);
				info.used_by_other = true;

				// Copy URL to one not allocated from arena.
				startDownloadingResource(URLString(url.begin(), url.end()), avatar->pos.toVec4fPoint(), /*aabb_ws_longest_len=*/1.8f, info);
			}
		}
	}
}


// For when the desired texture LOD is not loaded, pick another texture LOD that is loaded (if it exists).
// Prefer lower LOD levels (more detail).
static Reference<OpenGLTexture> getBestTextureLOD(const WorldMaterial& world_mat, const OpenGLTextureKey& base_tex_path, bool tex_has_alpha, bool use_sRGB, const TextureFormatPreferences& tex_format_prefs, OpenGLEngine& opengl_engine, glare::ArenaAllocator* allocator)
{
	ZoneScoped; // Tracy profiler

	for(int lvl=world_mat.minLODLevel(); lvl<=2; ++lvl)
	{
		const WorldMaterial::GetURLOptions get_url_options(tex_format_prefs, allocator);
		const OpenGLTextureKey tex_lod_path = world_mat.getLODTexturePathForLevel(get_url_options, base_tex_path, lvl, tex_has_alpha);
		Reference<OpenGLTexture> tex = opengl_engine.getTextureIfLoaded(tex_lod_path);
		if(tex.nonNull())
			return tex;
	}

	return Reference<OpenGLTexture>();
}


static Reference<OpenGLTexture> getBestLightmapLOD(const OpenGLTextureKey& base_lightmap_path, OpenGLEngine& opengl_engine)
{
	for(int lvl=0; lvl<=2; ++lvl)
	{
		const OpenGLTextureKey tex_lod_path = WorldObject::getLODLightmapPathForLevel(base_lightmap_path, lvl);
		Reference<OpenGLTexture> tex = opengl_engine.getTextureIfLoaded(tex_lod_path);
		if(tex.nonNull())
			return tex;
	}

	return Reference<OpenGLTexture>();
}


// If not a mp4 texture - we won't have LOD levels for mp4 textures, just keep the texture vid playback writes to.
static inline bool isNonEmptyAndNotMp4(const string_view path)
{
	return !path.empty() && !::hasExtension(path, "mp4");
}


// Check the current OpenGL texture assigned to a material, and update the assignment if there is a better possible assignment.
// Assign a placeholder texture if the texture is being processed on the server.
void GUIClient::checkAssignBestOpenGLTexture(OpenGLTextureRef& opengl_texture, const WorldMaterial* world_mat, const URLString& texture_URL, const OpenGLTextureKey& desired_tex_path, GLObject* ob, size_t mat_index,
	glare::ArenaAllocator* allocator, bool tex_has_alpha, bool use_sRGB, bool& mat_changed_out)
{
	ZoneScoped; // Tracy profiler

	if(isNonEmptyAndNotMp4(desired_tex_path))
	{
		try
		{
			if(!opengl_texture || (opengl_texture->key != desired_tex_path)) // If the desired texture is not currently assigned:
			{
				OpenGLTextureRef new_tex = opengl_engine->getTextureIfLoaded(desired_tex_path); // Try and get desired texture

				// If the desired texture isn't loaded, try and use a different LOD level of the texture, that is actually loaded.
				if(!new_tex && world_mat)
				{
					glare::STLArenaAllocator<char> stl_allocator(allocator);
					OpenGLTextureKey base_tex_path(stl_allocator);
					resource_manager->getTexPathForURL(texture_URL, /*path out=*/base_tex_path);

					new_tex = getBestTextureLOD(*world_mat, base_tex_path, tex_has_alpha, /*use_sRGB=*/use_sRGB, tex_format_prefs, *opengl_engine, allocator); 
				}

				// If no LOD level of the texture is loaded, and the server didn't have the one we asked for, show the placeholder until it arrives.
				// The real texture replaces it once downloaded.  Keep a placeholder that is already showing while the texture downloads, rather than showing nothing.
				if(!new_tex)
				{
					if((opengl_texture == this->processing_placeholder_texture) || // If currently showing placeholder texture, keep showing it.
						(tex_paths_being_server_processed.count(desired_tex_path) > 0))
						new_tex = this->processing_placeholder_texture;
				}

				if(new_tex != opengl_texture) // If we have a new texture to assign to opengl_texture:
				{
					// If old texture was animated, remove use of the animated texture from the animated texture manager
					if(opengl_texture && opengl_texture->hasMultiFrameTextureData())
						animated_texture_manager->removeTextureUse(opengl_texture, ob, mat_index);

					opengl_texture = new_tex;

					mat_changed_out = true;

					// If new texture is animated, add use to animated texture manager
					if(opengl_texture && opengl_texture->hasMultiFrameTextureData())
						animated_texture_manager->checkAddTextureUse(opengl_texture, ob, mat_index);
				}
			}
		}
		catch(glare::Exception& e)
		{
			conPrint("error loading texture: " + e.what());
		}
	}
}


// Returns true if mat changed, false otherwise
bool GUIClient::doAssignLoadedOpenGLTexturesToMaterial(OpenGLMaterial& opengl_mat, const WorldMaterial* world_mat, GLObject* gl_ob, size_t mat_index, glare::ArenaAllocator* allocator)
{
	ZoneScoped; // Tracy profiler

	bool mat_changed = false;

	checkAssignBestOpenGLTexture(opengl_mat.albedo_texture, world_mat, world_mat ? world_mat->colour_texture_url : URLString(), opengl_mat.tex_path, gl_ob, mat_index, allocator,
		/*tex has alpha=*/world_mat ? world_mat->colourTexHasAlpha() : false, /*use sRBB=*/true, mat_changed);

	checkAssignBestOpenGLTexture(opengl_mat.emission_texture, world_mat, world_mat ? world_mat->emission_texture_url : URLString(), opengl_mat.emission_tex_path, gl_ob, mat_index, allocator, 
		/*tex has alpha=*/false, /*use sRBB=*/true, mat_changed);

	checkAssignBestOpenGLTexture(opengl_mat.metallic_roughness_texture, world_mat, world_mat ? world_mat->roughness.texture_url : URLString(), opengl_mat.metallic_roughness_tex_path, gl_ob, mat_index, allocator, 
		/*tex has alpha=*/false, /*use sRBB=*/false, mat_changed);

	checkAssignBestOpenGLTexture(opengl_mat.normal_map, world_mat, world_mat ? world_mat->normal_map_url : URLString(), opengl_mat.normal_map_path, gl_ob, mat_index, allocator, 
		/*tex has alpha=*/false, /*use_sRGB=*/false, mat_changed);

	return mat_changed;
}


// Update textures to correct LOD-level textures.
// Try and use the texture with the target LOD level first (given by e.g. opengl_mat.tex_path).
// If that texture is not currently loaded into the OpenGL Engine, then use another texture LOD that is loaded, as chosen in getBestTextureLOD().
void GUIClient::doAssignLoadedOpenGLTexturesToMats(WorldObject* ob, glare::ArenaAllocator* allocator)
{
	ZoneScoped; // Tracy profiler

	if(!ob->opengl_engine_ob)
		return;

	for(size_t z=0; z<ob->opengl_engine_ob->materials.size(); ++z)
	{
		OpenGLMaterial& opengl_mat = ob->opengl_engine_ob->materials[z];
		const WorldMaterial* world_mat = (z < ob->materials.size()) ? ob->materials[z].ptr() : NULL;

		bool mat_changed = doAssignLoadedOpenGLTexturesToMaterial(opengl_mat, world_mat, ob->opengl_engine_ob.ptr(), z, allocator);

		if(use_lightmaps && isValidLightMapURL(*opengl_engine, opengl_mat.lightmap_path))
		{
			try
			{
				if(!opengl_mat.lightmap_texture || (opengl_mat.lightmap_texture->key != opengl_mat.lightmap_path)) // If the desired texture it not loaded:
				{
					OpenGLTextureRef new_tex = opengl_engine->getTextureIfLoaded(opengl_mat.lightmap_path);
					if(!new_tex) // If this texture is not loaded into the OpenGL engine:
					{
						// Get local base tex path for lightmap URL
						glare::STLArenaAllocator<char> stl_allocator(allocator);
						OpenGLTextureKey base_tex_path(stl_allocator);
						resource_manager->getTexPathForURL(ob->lightmap_url, /*path out=*/base_tex_path);

						new_tex = getBestLightmapLOD(base_tex_path, *opengl_engine); // Try and use a different LOD level of the lightmap, that is actually loaded.
					}

					if(new_tex != opengl_mat.lightmap_texture)
					{
						opengl_mat.lightmap_texture = new_tex;
						mat_changed = true;
					}
				}
			}
			catch(glare::Exception& e)
			{
				conPrint("error loading texture: " + e.what());
			}
		}
		else
			opengl_mat.lightmap_texture = NULL;

		if(mat_changed)
			opengl_engine->materialTextureChanged(*ob->opengl_engine_ob, opengl_mat);
	}
}


void GUIClient::assignLoadedOpenGLTexturesToMats(WorldObject* ob)
{
	ZoneScoped; // Tracy profiler

	glare::ArenaFrame frame(arena_allocator);

	doAssignLoadedOpenGLTexturesToMats(ob, &arena_allocator);
}


// For avatars
void GUIClient::assignLoadedOpenGLTexturesToAvatarMats(Avatar* av, glare::ArenaAllocator* allocator)
{
	ZoneScoped; // Tracy profiler

	GLObject* avatar_gl_ob = av->graphics.skinned_gl_ob.ptr();
	if(avatar_gl_ob)
	{
		for(size_t z=0; z<avatar_gl_ob->materials.size(); ++z)
		{
			OpenGLMaterial& opengl_mat = avatar_gl_ob->materials[z];
			const WorldMaterial* world_mat = (z < av->avatar_settings.materials.size()) ? av->avatar_settings.materials[z].ptr() : NULL;

			const bool mat_changed = doAssignLoadedOpenGLTexturesToMaterial(opengl_mat, world_mat, avatar_gl_ob, z, allocator);
			if(mat_changed)
				opengl_engine->materialTextureChanged(*avatar_gl_ob, opengl_mat);
		}
	}

	// Assign to equipped gear mats
	for(size_t i=0; i<myMin(av->graphics.equipped_gear_graphics.size(), av->equipped_gear.items.size()); ++i)
	{
		GLObject* gl_ob = av->graphics.equipped_gear_graphics[i].gear_gl_ob.ptr();
		if(gl_ob)
		{
			GearItem* item = av->equipped_gear.items[i].ptr();

			for(size_t z=0; z<gl_ob->materials.size(); ++z)
			{
				OpenGLMaterial& opengl_mat = gl_ob->materials[z];
				const WorldMaterial* world_mat = (z < item->materials.size()) ? item->materials[z].ptr() : NULL;

				const bool mat_changed = doAssignLoadedOpenGLTexturesToMaterial(opengl_mat, world_mat, gl_ob, z, allocator);
				if(mat_changed)
					opengl_engine->materialTextureChanged(*gl_ob, opengl_mat);
			}
		}
	}
}


void GUIClient::assignLoadedOpenGLTexturesToGearItemMats(const GearItem* item, EquippedGearGraphics* equipped_gear, glare::ArenaAllocator* allocator)
{
	ZoneScoped; // Tracy profiler

	GLObject* gl_ob = equipped_gear->gear_gl_ob.ptr();
	if(gl_ob)
	{
		for(size_t z=0; z<gl_ob->materials.size(); ++z)
		{
			OpenGLMaterial& opengl_mat = gl_ob->materials[z];
			const WorldMaterial* world_mat = (z < item->materials.size()) ? item->materials[z].ptr() : NULL;

			const bool mat_changed = doAssignLoadedOpenGLTexturesToMaterial(opengl_mat, world_mat, gl_ob, z, allocator);
			if(mat_changed)
				opengl_engine->materialTextureChanged(*gl_ob, opengl_mat);
		}
	}
}


// Compute approximate spectral radiance of the emitter, from the given luminous flux, multiplied by 1.0e-9 (to avoid precision issues in shaders)
// Angles are in radians.
static Colour4f computeSpotlightColour(const WorldObject& ob, float cone_start_angle, float cone_end_angle, float& scale_out)
{
	if(ob.materials.size() >= 1 && ob.materials[0].nonNull())
	{
		/*
		Compute approximate spectral radiance of the emitter, from the given luminous flux.
		Assume emitter spectral radiance L_e is constant (independent of wavelength).
		Let cone (half) angle = alpha.
		Solid angle of cone = 2pi(1 - cos(alpha))

		Phi_v = 683 integral(y_bar(lambda) L_e A 2pi(1 - cos(alpha))) dlambda						[683 comes from definition of luminous flux]
		Phi_v = 683 L_e A 2pi(1 - cos(alpha)) integral(y_bar(lambda)) dlambda
		
		integral(y_bar(lambda)) dlambda ~= 106 nm [From Indigo - e.g. average luminous efficiency is ~ 0.3 over 400 to 700 nm]
		so

		Phi_v = 683 L_e A 2pi(1 - cos(alpha)) (106 * 10^-9)
		
		Assume A = 1, then

		Phi_v = 683 * 106 * 10^-9 * L_e * 2pi(1 - cos(alpha))

		or

		L_e = 1 / (683 * 106 * 10^-9 * 2pi(1 - cos(alpha))
		*/
		const float use_cone_angle = (cone_start_angle + cone_end_angle) * 0.5f; // Average of start and end cone angles.
		const float L_e = ob.materials[0]->emission_lum_flux_or_lum / (683.002f * 106.856e-9f * Maths::get2Pi<float>() * (1 - cos(use_cone_angle))) * 1.0e-9f;
		scale_out = L_e;
		return Colour4f(ob.materials[0]->colour_rgb.r * L_e, ob.materials[0]->colour_rgb.g * L_e, ob.materials[0]->colour_rgb.b * L_e, 1.f);
	}
	else
	{
//		assert(0);
		scale_out = 0;
		return Colour4f(0.f);
	}
}


void GUIClient::createGLAndPhysicsObsForText(const Matrix4f& ob_to_world_matrix, WorldObject* ob, bool use_materialise_effect, PhysicsObjectRef& physics_ob_out, GLObjectRef& opengl_ob_out)
{
	ZoneScoped; // Tracy profiler

	Rect2f rect_os, line_box_rect_os;
	OpenGLTextureRef atlas_texture;

	const std::string use_text = ob->content.empty() ? " " : UTF8Utils::sanitiseUTF8String(ob->content);

	const int font_size_px = 42;

	std::vector<GLUIText::CharPositionInfo> char_positions_font_coords;
	Reference<OpenGLMeshRenderData> meshdata = GLUIText::makeMeshDataForText(opengl_engine.ptr(), gl_ui->font_char_text_cache.ptr(), gl_ui->getFonts(), gl_ui->getEmojiFonts(), use_text, 
		/*font size px=*/font_size_px, 
		/*line spacing px=*/font_size_px * 1.2f, // Not the font's line height, so that existing multi-line text objects in the world keep their layout.
		/*vert_pos_scale=*/(1.f / font_size_px), /*render SDF=*/true, this->stack_allocator, rect_os, line_box_rect_os, atlas_texture, char_positions_font_coords);

	// We will make a physics object that has the same dimensions in object space as the text mesh vertices.  This means we can use the same pos, rot and scale
	// for the physics object as for the opengl object.
	// We will do this by starting with the unit quad (text_quad_shape) and applying scaling and translating decorators to it (in createScaledAndTranslatedShapeForShape)
	// The other way we could do it is by creating a non-unit quad mesh Jolt shape, but I think the decorated unit quad will be faster.

	PhysicsObjectRef physics_ob = new PhysicsObject(/*collidable=*/false);
	const Vec3f scale(myMax(0.001f, rect_os.getWidths().x), myMax(0.001f, rect_os.getWidths().y), 1.f);
	const Vec3f translation(rect_os.getMin().x, rect_os.getMin().y, 0);
	physics_ob->shape = PhysicsWorld::createScaledAndTranslatedShapeForShape(this->text_quad_shape, translation, scale);
	physics_ob->is_sensor = ob->isSensor();
	physics_ob->userdata = ob;
	physics_ob->userdata_type = 0;
	physics_ob->ob_uid = ob->uid;
	physics_ob->pos = ob->pos.toVec4fPoint();
	physics_ob->rot = Quatf::fromAxisAndAngle(normalise(ob->axis), ob->angle);
	physics_ob->scale = useScaleForWorldOb(/*physics_quad_scale*/ob->scale);


	GLObjectRef opengl_ob = opengl_engine->allocateObject();
	opengl_ob->mesh_data = meshdata;
	opengl_ob->materials.resize(1);
	OpenGLMaterial& gl_mat_0 = opengl_ob->materials[0];

	glare::ArenaFrame frame(arena_allocator);

	if(ob->materials.size() >= 1)
		ModelLoading::setGLMaterialFromWorldMaterial(*ob->materials[0], /*ob_lod_level*/0, ob->lightmap_url, /*tex_format_prefs=*/this->tex_format_prefs, *this->resource_manager, &arena_allocator, gl_mat_0);


	gl_mat_0.alpha_blend = true; // Make use alpha blending
	gl_mat_0.sdf_text = true;

	if(ob->materials.size() >= 1)
	{
		gl_mat_0.alpha = ob->materials[0]->opacity.val;
		gl_mat_0.transparent = BitUtils::isBitSet(ob->materials[0]->flags, WorldMaterial::HOLOGRAM_FLAG);

		if(BitUtils::isBitSet(ob->materials[0]->flags, WorldMaterial::HOLOGRAM_FLAG))
			gl_mat_0.alpha_blend = false;
	}

	gl_mat_0.tex_matrix = Matrix2f::identity();
	gl_mat_0.albedo_texture = atlas_texture;
	gl_mat_0.tex_path.clear();


	opengl_ob->ob_to_world_matrix = ob_to_world_matrix;

	gl_mat_0.materialise_effect = use_materialise_effect;
	gl_mat_0.materialise_start_time = ob->materialise_effect_start_time;

	physics_ob_out = physics_ob;
	opengl_ob_out = opengl_ob;
}


void GUIClient::printFromLuaScript(LuaScript* script, const char* s, size_t len)
{
	// If this is our script, print message to log window and script editor

	SubstrataLuaScript* sub_lua_script = (SubstrataLuaScript*)script->userdata;
	if(sub_lua_script->world_object->creator_id == this->logged_in_user_id)
	{
		const std::string msg(s, len);

		const std::string augmented_msg = "Lua (ob " + sub_lua_script->world_object->uid.toString() + "): " + std::string(s, len);
		logMessage(augmented_msg);

		// Pass to UIInterface to show on script editor window if applicable
		ui_interface->printFromLuaScript(msg, sub_lua_script->world_object->uid);
	}
}


void GUIClient::errorOccurredFromLuaScript(LuaScript* script, const std::string& msg)
{
	// If this is our script, print message to log window and script editor

	SubstrataLuaScript* sub_lua_script = (SubstrataLuaScript*)script->userdata;
	if(sub_lua_script->world_object->creator_id == this->logged_in_user_id)
	{
		const std::string full_msg = "Lua error (ob " + sub_lua_script->world_object->uid.toString() + "): " + msg + "\nScript will be disabled.";
		logMessage(full_msg);

		// Pass to UIInterface to show on script editor window if applicable
		ui_interface->luaErrorOccurred(msg + "\nThe script has stopped running.", sub_lua_script->world_object->uid, /*underline_error_line=*/true); // SubstrataLuaScript sets hit_error after an error, which stops any more handlers being called.
	}
}


void GUIClient::warningOccurredFromLuaScript(LuaScript* script, const std::string& msg)
{
	// If this is our script, print message to log window and script editor

	SubstrataLuaScript* sub_lua_script = (SubstrataLuaScript*)script->userdata;
	if(sub_lua_script->world_object->creator_id == this->logged_in_user_id)
	{
		logMessage("Lua warning (ob " + sub_lua_script->world_object->uid.toString() + "): " + msg);

		// Pass to UIInterface to show on script editor window if applicable
		ui_interface->luaWarningOccurred("Warning: " + msg, sub_lua_script->world_object->uid);
	}
}


// Load or reload an object's 3d model.
// 
// Check if the model file is downloaded.
// If so, load the model into the OpenGL and physics engines.
// If not, set a placeholder model and queue up the model download.
// Also enqueue any downloads for missing resources such as textures.
//
// Also called from checkForLODChanges() when the object LOD level changes, and so we may need to load a new model and/or textures.
void GUIClient::loadModelForObject(WorldObject* ob, WorldStateLock& world_state_lock)
{
	// conPrint("loadModelForObject(): UID: " + ob->uid.toString());
	const Vec4f campos = cam_controller.getPosition().toVec4fPoint();

	// Check object is in proximity.  Otherwise we might load objects outside of proximity, for example large objects transitioning from LOD level 1 to LOD level 2 or vice-versa.
	if(!ob->in_proximity)
		return;

	const int ob_lod_level = getObjectLODLevel(*ob, campos);
	
	// If we have a model loaded, that is not the placeholder model, and it has the correct LOD level, we don't need to do anything.
	//if(ob->opengl_engine_ob.nonNull() && !ob->using_placeholder_model && (ob->loaded_model_lod_level == ob_model_lod_level) && (ob->/*loaded_lod_level*/loading_lod_level == ob_lod_level))
	//	return;

	// If ob->loaded_model_lod_level == ob_model_lod_level, we may still have a different object lod level, and hence want to continue as may be loading different texture lod levels.

	if(ob->loading_or_loaded_lod_level == ob_lod_level)
		return;

	ob->loading_or_loaded_lod_level = ob_lod_level;

	// Object LOD level is in [-1, 2].
	// model LOD level is in [ob->minModelLODLevel(), ob->max_model_lod_level], which is {0} or [-1, 2] or [0, 2].

	const int ob_model_lod_level = myClamp(ob_lod_level, ob->minModelLODLevel(), ob->max_model_lod_level);

	// Compute the maximum distance from the camera at which the object LOD level will remain what it currently is.
	const float max_dist_for_ob_lod_level = ob->getMaxDistForLODLevel(ob_lod_level);
	
	assert(max_dist_for_ob_lod_level >= campos.getDist(ob->getCentroidWS()));

	// Compute a similar value, the maximum distance from the camera at which the object LOD level will remain what it currently is, or at which the object LOD level is zero.
	// This is used for materials that have a minimum lod level of 0.  In this case textures loaded at lod level -1 can still be used at lod level 0.
	float max_dist_for_ob_lod_level_clamped_0;
	if(ob_lod_level == -1)
		max_dist_for_ob_lod_level_clamped_0 = ob->getMaxDistForLODLevel(0);
	else
		max_dist_for_ob_lod_level_clamped_0 = max_dist_for_ob_lod_level;

	// For objects with max_model_lod_level=0 (e.g. objects with simple meshes like cubes), the mesh is valid at all object LOD levels, so has no max distance.
	float max_dist_for_ob_model_lod_level;
	if(ob->max_model_lod_level == 0)
		max_dist_for_ob_model_lod_level = std::numeric_limits<float>::max();
	else
		max_dist_for_ob_model_lod_level = ob->getMaxDistForLODLevel(ob_model_lod_level); // NOTE that ob_lod_level may be -1 and ob_model_lod_level = 0, so can't just use max_dist_for_ob_lod_level.


	// conPrint("Loading model for ob: UID: " + ob->uid.toString() + ", type: " + WorldObject::objectTypeString((WorldObject::ObjectType)ob->object_type) + ", model URL: " + ob->model_url + ", ob_model_lod_level: " + toString(ob_model_lod_level));
	Timer timer;

	//ui->glWidget->makeCurrent();

	try
	{
		checkTransformOK(ob); // Throws glare::Exception if not ok.

		const Matrix4f ob_to_world_matrix = obToWorldMatrix(*ob);

		// Start downloading any resources we don't have that the object uses.
		startDownloadingResourcesForObject(ob, ob_lod_level);

		startLoadingTexturesForObject(*ob, ob_lod_level, max_dist_for_ob_lod_level, max_dist_for_ob_lod_level_clamped_0);

		//ob->/*loaded_lod_level*/loading_lod_level = ob_lod_level;

		// Add any objects with gif or mp4 textures to the set of animated objects. (if not already)
		for(size_t i=0; i<ob->materials.size(); ++i)
		{
			if(	::hasExtension(ob->materials[i]->colour_texture_url,   "mp4") ||
				::hasExtension(ob->materials[i]->emission_texture_url, "mp4"))
			{
				if(ob->animated_tex_data.isNull())
				{
					ob->animated_tex_data = new AnimatedTexObData();
					this->obs_with_animated_tex.insert(ob);
				}

				ob->animated_tex_data->rescanObjectForAnimatedTextures(opengl_engine.ptr(), ob, rng, *animated_texture_manager);
			}
		}

		const float current_time = (float)Clock::getTimeSinceInit();
		const bool use_materialise_effect = ob->use_materialise_effect_on_load && (current_time - ob->materialise_effect_start_time < 2.0f);
		
		bool load_placeholder = false;

		if(ob->object_type == WorldObject::ObjectType_Hypercard)
		{
			if(ob->opengl_engine_ob.isNull())
			{
				assert(ob->physics_object.isNull());

				PhysicsObjectRef physics_ob = new PhysicsObject(/*collidable=*/true);
				physics_ob->shape = this->hypercard_quad_shape;
				physics_ob->is_sensor = ob->isSensor();
				physics_ob->userdata = ob;
				physics_ob->userdata_type = 0;
				physics_ob->ob_uid = ob->uid;
				physics_ob->pos = ob->pos.toVec4fPoint();
				physics_ob->rot = Quatf::fromAxisAndAngle(normalise(ob->axis), ob->angle);
				physics_ob->scale = useScaleForWorldOb(ob->scale);

				GLObjectRef opengl_ob = opengl_engine->allocateObject();
				opengl_ob->mesh_data = this->hypercard_quad_opengl_mesh;
				opengl_ob->materials.resize(1);
				opengl_ob->materials[0].albedo_linear_rgb = toLinearSRGB(Colour3f(0.85f));
				opengl_ob->materials[0].tex_matrix = Matrix2f(1, 0, 0, -1); // OpenGL expects texture data to have bottom left pixel at offset 0, we have top left pixel, so flip
				opengl_ob->materials[0].simple_double_sided = true;
				opengl_ob->materials[0].convert_albedo_from_srgb = true; // Since we use a single-channel texture for hypercards, we can't use a GL sRGB format, so need to enable this conversion option.
				opengl_ob->ob_to_world_matrix = ob_to_world_matrix;


				const OpenGLTextureKey tex_key = OpenGLTextureKey("_HYPCRD_") + OpenGLTextureKey(toString(XXH64(ob->content.data(), ob->content.size(), 1)));

				// If the hypercard texture is already loaded, use it
				opengl_ob->materials[0].albedo_texture = opengl_engine->getTextureIfLoaded(tex_key);
				opengl_ob->materials[0].tex_path = tex_key;

				if(opengl_ob->materials[0].albedo_texture.isNull())
				{
					const bool just_added = checkAddTextureToProcessingSet(tex_key);
					if(just_added) // not being loaded already:
					{
						Reference<MakeHypercardTextureTask> task = new MakeHypercardTextureTask();
						task->tex_key = tex_key;
						task->result_msg_queue = &this->msg_queue;
						task->hypercard_content = ob->content;
						task->opengl_engine = opengl_engine;
						task->fonts = this->gl_ui->getFonts();
						task->emoji_fonts = this->gl_ui->getEmojiFonts();
						task->worker_allocator = worker_allocator;
						task->texture_loaded_msg_allocator = texture_loaded_msg_allocator;
						task->upload_thread = opengl_upload_thread;
						const LoadItemQueueKey queue_key(tex_key, LoadItemQueueKey::Type_Texture);
						load_item_queue.enqueueItem(queue_key, *ob, task, /*max_dist_for_ob_lod_level=*/200.f);
					}

					loading_texture_key_to_hypercard_UID_map[tex_key].insert(ob->uid);
				}

				opengl_ob->materials[0].materialise_effect = use_materialise_effect;
				opengl_ob->materials[0].materialise_start_time = ob->materialise_effect_start_time;


				ob->opengl_engine_ob = opengl_ob;
				ob->physics_object = physics_ob;

				opengl_engine->addObject(ob->opengl_engine_ob);

				physics_world->addObject(ob->physics_object);
			}
		}
		else if(ob->object_type == WorldObject::ObjectType_Text)
		{
			if(ob->opengl_engine_ob.isNull())
			{
				assert(ob->physics_object.isNull());

				BitUtils::zeroBit(ob->changed_flags, WorldObject::CONTENT_CHANGED);

				recreateTextGraphicsAndPhysicsObs(ob);

				loadScriptForObject(ob, world_state_lock); // Load any script for the object.
			}
		}
		else if(ob->object_type == WorldObject::ObjectType_Portal)
		{
			if(ob->opengl_engine_ob.isNull())
			{
				assert(ob->physics_object.isNull());

				PhysicsObjectRef physics_ob = new PhysicsObject(/*collidable=*/true);
				physics_ob->shape = this->portal_shape;
				physics_ob->is_sensor = ob->isSensor();
				physics_ob->userdata = ob;
				physics_ob->userdata_type = 0;
				physics_ob->ob_uid = ob->uid;
				physics_ob->pos = ob->pos.toVec4fPoint();
				physics_ob->rot = Quatf::fromAxisAndAngle(normalise(ob->axis), ob->angle);
				physics_ob->scale = useScaleForWorldOb(ob->scale);

				GLObjectRef opengl_ob = opengl_engine->allocateObject();
				opengl_ob->mesh_data = this->portal_opengl_mesh;
				
				glare::ArenaFrame frame(arena_allocator);

				opengl_ob->materials.resize(4);
				opengl_ob->materials[0].albedo_linear_rgb = Colour3f(1,1,1); // mat 0 not used

				const int inner_rim_mat_index = 0;
				const int arch_mat_index = 1;
				const int portal_plane_index = 3;
				//--------------------- solid arch volume: marble material ---------------------
				opengl_ob->materials[arch_mat_index].albedo_linear_rgb = Colour3f(1,1,1);
				opengl_ob->materials[arch_mat_index].tex_matrix = Matrix2f(0.05f, 0, 0, 0.05f);

				const URLString carrara1_tex_URL = "carrara1.jpg";
				const OpenGLTextureKey carrara1_tex_local_abs_path = OpenGLTextureKey(base_dir_path + "/data/resources/materials/white marble/carrara1.jpg");
				
				opengl_ob->materials[arch_mat_index].tex_path = carrara1_tex_local_abs_path;

				//--------------------- Inside wall of arch: gold material ---------------------
				opengl_ob->materials[inner_rim_mat_index].albedo_linear_rgb = toLinearSRGB(Colour3f(216/255.f, 207/255.f, 140/255.f)); // Inside wall of arch: gold material
				opengl_ob->materials[inner_rim_mat_index].metallic_frac = 1.f;
				opengl_ob->materials[inner_rim_mat_index].roughness = 0.3f;


				//--------------------- portal plane: glowing pattern ---------------------
				opengl_ob->materials[portal_plane_index].transparent = true;
				opengl_ob->materials[portal_plane_index].shader_prog = this->portal_shader_prog;
				opengl_ob->materials[portal_plane_index].auto_assign_shader = false;

				for(size_t i=0; i<opengl_ob->materials.size(); ++i)
				{
					opengl_ob->materials[i].materialise_effect = use_materialise_effect;
					opengl_ob->materials[i].materialise_start_time = ob->materialise_effect_start_time;
				}

				opengl_ob->ob_to_world_matrix = ob_to_world_matrix;

				ob->opengl_engine_ob = opengl_ob;
				ob->physics_object = physics_ob;

				opengl_engine->addObject(ob->opengl_engine_ob);

				physics_world->addObject(ob->physics_object);

				loadScriptForObject(ob, world_state_lock); // Load any script for the object.


				// Start loading the marble texture
				ResourceRef resource = resource_manager->getExistingResourceForURL(carrara1_tex_URL);
				if(!resource)
				{
					resource = new Resource(carrara1_tex_URL, /*local (abs) path=*/base_dir_path, Resource::State_Present, UserID(), /*external_resource=*/true);
					resource_manager->addResource(resource);
				}
				startLoadingTextureForLocalPath(carrara1_tex_local_abs_path, resource, ob->getCentroidWS(), ob->getAABBWSLongestLength(), /*max task dist=*/1.0e10f, 1.f, TextureParams());
				loading_texture_URL_to_world_ob_UID_map[carrara1_tex_URL].insert(ob->uid);
			}
		}
		else if(ob->object_type == WorldObject::ObjectType_Spotlight)
		{
			if(ob->opengl_engine_ob.isNull())
			{
				assert(ob->physics_object.isNull());

				PhysicsObjectRef physics_ob = new PhysicsObject(/*collidable=*/true);
				physics_ob->shape = this->spotlight_shape;
				physics_ob->is_sensor = ob->isSensor();
				physics_ob->userdata = ob;
				physics_ob->userdata_type = 0;
				physics_ob->ob_uid = ob->uid;
				physics_ob->pos = ob->pos.toVec4fPoint();
				physics_ob->rot = Quatf::fromAxisAndAngle(normalise(ob->axis), ob->angle);
				physics_ob->scale = useScaleForWorldOb(ob->scale);

				GLObjectRef opengl_ob = opengl_engine->allocateObject();
				opengl_ob->mesh_data = this->spotlight_opengl_mesh;
				
				glare::ArenaFrame frame(arena_allocator);

				// Use material[1] from the WorldObject as the light housing GL material.
				opengl_ob->materials.resize(2);
				if(ob->materials.size() >= 2)
					ModelLoading::setGLMaterialFromWorldMaterial(*ob->materials[1], /*lod level=*/ob_lod_level, /*lightmap URL=*/"", /*tex_format_prefs=*/this->tex_format_prefs, *resource_manager, &arena_allocator, /*open gl mat=*/opengl_ob->materials[0]);
				else
					opengl_ob->materials[0].albedo_linear_rgb = toLinearSRGB(Colour3f(0.85f));

				opengl_ob->materials[0].materialise_effect = use_materialise_effect;
				opengl_ob->materials[0].materialise_start_time = ob->materialise_effect_start_time;

				opengl_ob->ob_to_world_matrix = ob_to_world_matrix;

				const float use_cone_start_angle = myClamp(ob->type_data.spotlight_data.cone_start_angle, MIN_SPOTLIGHT_CONE_ANGLE, Maths::pi<float>() - 0.01f);
				const float use_cone_end_angle = myClamp(
					myMax(ob->type_data.spotlight_data.cone_end_angle, ob->type_data.spotlight_data.cone_start_angle + 0.01f), // end angle should be >= start angle.
					MIN_SPOTLIGHT_CONE_ANGLE + 0.01f, Maths::pi<float>());

				GLLightRef light = new GLLight();
				light->gpu_data.pos = ob->pos.toVec4fPoint();
				light->gpu_data.dir = normalise(ob_to_world_matrix * Vec4f(0, 0, -1, 0));
				light->gpu_data.light_type = 1; // spotlight
				light->gpu_data.cone_min_cos_angle = std::cos(use_cone_end_angle);
				light->gpu_data.cone_max_cos_angle = std::cos(use_cone_start_angle); 
				assert(light->gpu_data.cone_min_cos_angle < light->gpu_data.cone_max_cos_angle);
				float scale;
				light->gpu_data.col = computeSpotlightColour(*ob, use_cone_start_angle, use_cone_end_angle, scale);
				light->max_light_dist = myMin(15.f, 4.f * myMax(light->gpu_data.col[0], light->gpu_data.col[1], light->gpu_data.col[2]));
				
				// Apply a light emitting material to the light surface material in the spotlight model.
				if(ob->materials.size() >= 1)
				{
					opengl_ob->materials[1].emission_linear_rgb = toLinearSRGB(ob->materials[0]->colour_rgb);
					opengl_ob->materials[1].emission_scale = scale;
				}


				ob->opengl_engine_ob = opengl_ob;
				ob->opengl_light = light;
				ob->physics_object = physics_ob;

				opengl_engine->addObject(ob->opengl_engine_ob);
				opengl_engine->addLight(ob->opengl_light);

				physics_world->addObject(ob->physics_object);

				loadScriptForObject(ob, world_state_lock); // Load any script for the object.
			}
		}
		else if(ob->object_type == WorldObject::ObjectType_Seat)
		{
			if(ob->opengl_engine_ob.isNull())
			{
				assert(ob->physics_object.isNull());

				PhysicsObjectRef physics_ob = new PhysicsObject(/*collidable=*/true);
				physics_ob->shape = this->seat_shape;
				physics_ob->is_sensor = ob->isSensor();
				physics_ob->userdata = ob;
				physics_ob->userdata_type = 0;
				physics_ob->ob_uid = ob->uid;
				physics_ob->pos = ob->pos.toVec4fPoint();
				physics_ob->rot = Quatf::fromAxisAndAngle(normalise(ob->axis), ob->angle);
				physics_ob->scale = useScaleForWorldOb(ob->scale);

				GLObjectRef opengl_ob = opengl_engine->allocateObject();
				opengl_ob->mesh_data = this->seat_opengl_mesh;
				
				glare::ArenaFrame frame(arena_allocator);

				// Use material[0] from the WorldObject as the seat GL material.
				opengl_ob->materials.resize(1);
				if(ob->materials.size() >= 1)
					ModelLoading::setGLMaterialFromWorldMaterial(*ob->materials[0], /*lod level=*/ob_lod_level, /*lightmap URL=*/"", /*tex_format_prefs=*/this->tex_format_prefs, *resource_manager, &arena_allocator, /*open gl mat=*/opengl_ob->materials[0]);
				else
				{
					// Default semi-transparent blue-grey seat color
					opengl_ob->materials[0].albedo_linear_rgb = toLinearSRGB(Colour3f(0.4f, 0.5f, 0.6f));
					opengl_ob->materials[0].alpha = 0.5f; // Make it semi-transparent
				}

				opengl_ob->materials[0].materialise_effect = use_materialise_effect;
				opengl_ob->materials[0].materialise_start_time = ob->materialise_effect_start_time;

				opengl_ob->ob_to_world_matrix = ob_to_world_matrix;

				ob->opengl_engine_ob = opengl_ob;
				ob->physics_object = physics_ob;

				opengl_engine->addObject(ob->opengl_engine_ob);

				physics_world->addObject(ob->physics_object);
			}
		}
		else if(ob->object_type == WorldObject::ObjectType_WebView)
		{
			if(ob->opengl_engine_ob.isNull())
			{
				assert(ob->physics_object.isNull());

				PhysicsObjectRef physics_ob = new PhysicsObject(/*collidable=*/true);
				physics_ob->shape = this->image_cube_shape;
				physics_ob->is_sensor = ob->isSensor();
				physics_ob->userdata = ob;
				physics_ob->userdata_type = 0;
				physics_ob->ob_uid = ob->uid;
				physics_ob->pos = ob->pos.toVec4fPoint();
				physics_ob->rot = Quatf::fromAxisAndAngle(normalise(ob->axis), ob->angle);
				physics_ob->scale = useScaleForWorldOb(ob->scale);

				GLObjectRef opengl_ob = opengl_engine->allocateObject();
				opengl_ob->mesh_data = this->image_cube_opengl_mesh;
				opengl_ob->materials.resize(2);
				opengl_ob->materials[0].albedo_linear_rgb = Colour3f(0.f);
				opengl_ob->materials[0].emission_linear_rgb = Colour3f(1.f);
				const float luminance = 24000; // nits.  Chosen so videos look about the right brightness in daylight.
				opengl_ob->materials[0].emission_scale = luminance / (683.002f * 106.856e-9f) * 1.0e-9f; // See ModelLoading::setGLMaterialFromWorldMaterialWithLocalPaths().  1.0e-9f factor to avoid floating point issues.
				opengl_ob->materials[0].tex_matrix = Matrix2f(1, 0, 0, -1); // OpenGL expects texture data to have bottom left pixel at offset 0, we have top left pixel, so flip
				opengl_ob->materials[0].tex_translation = Vec2f(0, 1);
				opengl_ob->materials[0].materialise_effect = use_materialise_effect;
				opengl_ob->materials[0].materialise_start_time = ob->materialise_effect_start_time;
				opengl_ob->ob_to_world_matrix = ob_to_world_matrix;

				ob->opengl_engine_ob = opengl_ob;
				ob->physics_object = physics_ob;

				opengl_engine->addObject(ob->opengl_engine_ob);

				physics_world->addObject(ob->physics_object);

				ob->web_view_data = new WebViewData();
				//connect(ob->web_view_data.ptr(), SIGNAL(linkHoveredSignal(const QString&)), this, SLOT(webViewDataLinkHovered(const QString&)));
				//connect(ob->web_view_data.ptr(), SIGNAL(mouseDoubleClickedSignal(QMouseEvent*)), this, SLOT(webViewMouseDoubleClicked(QMouseEvent*)));
				this->web_view_obs.insert(ob);
			}
		}
		else if(ob->object_type == WorldObject::ObjectType_Video)
		{
			if(ob->opengl_engine_ob.isNull())
			{
				assert(ob->physics_object.isNull());

				PhysicsObjectRef physics_ob = new PhysicsObject(/*collidable=*/true);
				physics_ob->shape = this->image_cube_shape;
				physics_ob->is_sensor = ob->isSensor();
				physics_ob->userdata = ob;
				physics_ob->userdata_type = 0;
				physics_ob->ob_uid = ob->uid;
				physics_ob->pos = ob->pos.toVec4fPoint();
				physics_ob->rot = Quatf::fromAxisAndAngle(normalise(ob->axis), ob->angle);
				physics_ob->scale = useScaleForWorldOb(ob->scale);

				GLObjectRef opengl_ob = opengl_engine->allocateObject();
				opengl_ob->mesh_data = this->image_cube_opengl_mesh;
				opengl_ob->materials.resize(2);
				opengl_ob->materials[0].albedo_linear_rgb = Colour3f(0.f);
				opengl_ob->materials[0].emission_linear_rgb = Colour3f(1.f);
				const float luminance = 24000; // nits.  Chosen so videos look about the right brightness in daylight.
				opengl_ob->materials[0].emission_scale = luminance / (683.002f * 106.856e-9f) * 1.0e-9f; // See ModelLoading::setGLMaterialFromWorldMaterialWithLocalPaths()  1.0e-9f factor to avoid floating point issues.
				opengl_ob->materials[0].tex_matrix = Matrix2f(1, 0, 0, -1); // OpenGL expects texture data to have bottom left pixel at offset 0, we have top left pixel, so flip
				opengl_ob->materials[0].tex_translation = Vec2f(0, 1);
				opengl_ob->materials[0].materialise_effect = use_materialise_effect;
				opengl_ob->materials[0].materialise_start_time = ob->materialise_effect_start_time;
				opengl_ob->ob_to_world_matrix = ob_to_world_matrix;

				ob->opengl_engine_ob = opengl_ob;
				ob->physics_object = physics_ob;

				opengl_engine->addObject(ob->opengl_engine_ob);

				physics_world->addObject(ob->physics_object);

#if EMSCRIPTEN
				ob->browser_vid_player = new BrowserVidPlayer();
				this->browser_vid_player_obs.insert(ob);
#else
				// If we are playing an Mp4 file, then handle it with the AnimatedTextureManager system, 
				// which will use a Windows Media Foundation (WMF) player on Windows, and a CEF-based player on other systems.
				if((ob->materials.size() >= 1) && hasSuffix(ob->materials[0]->emission_texture_url, "mp4"))
				{
					opengl_ob->materials[0].emission_tex_path = ob->materials[0]->emission_texture_url;

					if(ob->animated_tex_data.isNull())
					{
						ob->animated_tex_data = new AnimatedTexObData();
						this->obs_with_animated_tex.insert(ob);
					}

					ob->animated_tex_data->rescanObjectForAnimatedTextures(opengl_engine.ptr(), ob, rng, *animated_texture_manager);
				}
				else
				{
					ob->browser_vid_player = new BrowserVidPlayer();
					this->browser_vid_player_obs.insert(ob);
				}
#endif
			}
		}
		else if(ob->object_type == WorldObject::ObjectType_VoxelGroup)
		{
			if(ob->loading_or_loaded_model_lod_level != ob_model_lod_level) // We may already have the correct LOD model loaded (or being loaded), don't reload if so.
			{
				ob->loading_or_loaded_model_lod_level = ob_model_lod_level;

				if(!ob->getCompressedVoxels() || ob->getCompressedVoxels()->size() == 0)
					throw glare::Exception("zero voxels");

				const uint64 hash = ob->compressed_voxels_hash;
				assert(hash == XXH64(ob->getCompressedVoxels()->data(), ob->getCompressedVoxels()->dataSizeBytes(), 1));

				bool added_opengl_ob = false;
				if(hash == 1933977005784225319ull)
				{
					//conPrint("Using single voxel meshdata");
				
					// If this is a single voxel at (0,0,0) with mat index 0:
					loadPresentObjectGraphicsAndPhysicsModels(ob, single_voxel_meshdata, single_voxel_shapedata, ob_lod_level, ob_model_lod_level, /*voxel_subsample_factor=*/1, world_state_lock);
					added_opengl_ob = true;
				}
				else
				{
					const URLString pseudo_lod_model_url = toURLString("__voxel__" + toString(hash) + "_" + toString(ob_model_lod_level));

					const PhysicsObject::ShapeType shape_type = getShapeTypeWantedForOb(*ob); // Work out what kind of physics shape to build.

					Reference<MeshData>         mesh_data          = mesh_manager.getMeshData(pseudo_lod_model_url);
					Reference<PhysicsShapeData> physics_shape_data = mesh_manager.getPhysicsShapeData(MeshManagerPhysicsShapeKey(pseudo_lod_model_url, shape_type));
				
					if(mesh_data && physics_shape_data)
					{
						//conPrint("Meshdata for voxel " + pseudo_lod_model_url + " already in mesh manager");
						const bool is_meshdata_loaded_into_opengl = mesh_data->gl_meshdata->vbo_handle.valid();
						assert(is_meshdata_loaded_into_opengl);
						if(is_meshdata_loaded_into_opengl)
						{
							loadPresentObjectGraphicsAndPhysicsModels(ob, mesh_data, physics_shape_data, ob_lod_level, ob_model_lod_level, mesh_data->voxel_subsample_factor, world_state_lock);
							added_opengl_ob = true;
						}
					}
					else // else if mesh data is not in mesh manager:
					{
						const bool just_added = this->checkAddModelToProcessingSet(pseudo_lod_model_url, shape_type); // Avoid making multiple LoadModelTasks for this mesh.
						if(just_added)
						{
							//conPrint("Making LoadModelTask for voxel " + pseudo_lod_model_url);

							js::Vector<bool, 16> mat_transparent(ob->materials.size());
							for(size_t i=0; i<ob->materials.size(); ++i)
								mat_transparent[i] = ob->materials[i]->opacity.val < 1.f;

							// Do the model loading (conversion of voxel group to triangle mesh) in a different thread
							Reference<LoadModelTask> load_model_task = new LoadModelTask();

							load_model_task->lod_model_url = pseudo_lod_model_url;
							load_model_task->model_lod_level = ob_model_lod_level;
							load_model_task->opengl_engine = opengl_engine;
							load_model_task->result_msg_queue = &this->msg_queue;
							load_model_task->resource_manager = resource_manager;
							load_model_task->compressed_voxels = ob->getCompressedVoxels();
							load_model_task->ob_to_world_matrix = obToWorldMatrix(*ob);
							load_model_task->mat_transparent = mat_transparent;
							load_model_task->need_lightmap_uvs = !ob->lightmap_url.empty();
							load_model_task->physics_shape_type = shape_type;
							load_model_task->worker_allocator = worker_allocator;
							load_model_task->upload_thread = opengl_upload_thread;

							const LoadItemQueueKey queue_key(pseudo_lod_model_url, LoadItemQueueKey::Type_Model, shape_type);
							load_item_queue.enqueueItem(/*key=*/queue_key, *ob, load_model_task, max_dist_for_ob_model_lod_level);
						}

						load_placeholder = !added_opengl_ob;
					}

					// If the mesh wasn't loaded onto the GPU yet, add this object to the wait list, for when the mesh is loaded.
					if(!added_opengl_ob)
						this->loading_model_URL_to_world_ob_UID_map[ModelProcessingKey(pseudo_lod_model_url, shape_type)].insert(ob->uid);
				}
			}
			else
			{
				// Update textures to correct LOD-level textures.
				if(ob->opengl_engine_ob.nonNull() && !ob->using_placeholder_model)
				{
					{
						glare::ArenaFrame frame(arena_allocator);
						ModelLoading::setMaterialTexPathsForLODLevel(*ob->opengl_engine_ob, ob_lod_level, ob->materials, ob->lightmap_url, /*tex_format_prefs=*/this->tex_format_prefs, *resource_manager, &arena_allocator);
					}
					assignLoadedOpenGLTexturesToMats(ob);
					for(size_t z=0; z<ob->opengl_engine_ob->materials.size(); ++z)
					{
						ob->opengl_engine_ob->materials[z].materialise_effect = use_materialise_effect;
						ob->opengl_engine_ob->materials[z].materialise_start_time = ob->materialise_effect_start_time;
					}
				}
			}
		}
		else if(ob->object_type == WorldObject::ObjectType_Generic || ob->object_type == WorldObject::ObjectType_GearItem)
		{
			
			//if(::hasPrefix(ob->content, "biome:")) // If we want to scatter on this object:
			//{
			//	if(ob->scattering_info.isNull()) // if scattering info is not computed for this object yet:
			//	{
			//		const bool already_procesing = scatter_info_processing.count(ob->uid) > 0; // And we aren't already building scattering info for this object (e.g. task is in a queue):
			//		if(!already_procesing)
			//		{
			//			Reference<BuildScatteringInfoTask> scatter_task = new BuildScatteringInfoTask();
			//			scatter_task->ob_uid = ob->uid;
			//			scatter_task->lod_model_url = ob->model_url; // Use full res model URL
			//			scatter_task->ob_to_world = ob_to_world_matrix;
			//			scatter_task->result_msg_queue = &this->msg_queue;
			//			scatter_task->resource_manager = resource_manager;
			//			load_item_queue.enqueueItem(*ob, scatter_task, /*task max dist=*/1.0e10f);

			//			scatter_info_processing.insert(ob->uid);
			//		}
			//	}
			//}


			if(!ob->model_url.empty() && 
				(ob->loading_or_loaded_model_lod_level != ob_model_lod_level))  // We may already have the correct LOD model loaded, don't reload if so.
				// (The object LOD level might have changed, but the model LOD level may be the same due to max model lod level, for example for simple cube models.)
			{
				ob->loading_or_loaded_model_lod_level = ob_model_lod_level;

				bool added_opengl_ob = false;

				WorldObject::GetLODModelURLOptions options(/*get_optimised_mesh=*/this->server_has_optimised_meshes, this->server_opt_mesh_version);
				options.get_optimised_mesh = this->server_has_optimised_meshes;
				const URLString lod_model_url = WorldObject::getLODModelURLForLevel(ob->model_url, ob->minModelLODLevel(), ob_model_lod_level, options);

				// print("Loading model for ob: UID: " + ob->uid.toString() + ", type: " + WorldObject::objectTypeString((WorldObject::ObjectType)ob->object_type) + ", lod_model_url: " + lod_model_url);

				const PhysicsObject::ShapeType shape_type = getShapeTypeWantedForOb(*ob); // Work out what kind of physics shape to build.

				Reference<MeshData> mesh_data = mesh_manager.getMeshData(lod_model_url);
				Reference<PhysicsShapeData> physics_shape_data = mesh_manager.getPhysicsShapeData(MeshManagerPhysicsShapeKey(lod_model_url, shape_type));
				if(mesh_data.nonNull() && physics_shape_data.nonNull())
				{
					const bool is_meshdata_loaded_into_opengl = mesh_data->gl_meshdata->vbo_handle.valid();
					assert(is_meshdata_loaded_into_opengl);
					if(is_meshdata_loaded_into_opengl)
					{
						loadPresentObjectGraphicsAndPhysicsModels(ob, mesh_data, physics_shape_data, ob_lod_level, ob_model_lod_level, /*voxel_subsample_factor=*/1, world_state_lock);
						added_opengl_ob = true;
					}
				}
				else // else if mesh data is not in mesh manager:
				{
					if(resource_manager->isFileForURLPresent(lod_model_url))
					{
						const bool just_added = this->checkAddModelToProcessingSet(lod_model_url, shape_type); // Avoid making multiple LoadModelTasks for this mesh.
						const LoadItemQueueKey queue_key(lod_model_url, LoadItemQueueKey::Type_Model, shape_type);
						if(just_added)
						{
							// Do the model loading in a different thread
							Reference<LoadModelTask> load_model_task = new LoadModelTask();

							load_model_task->resource = resource_manager->getOrCreateResourceForURL(lod_model_url);
							load_model_task->lod_model_url = lod_model_url;
							load_model_task->model_lod_level = ob_model_lod_level;
							load_model_task->opengl_engine = this->opengl_engine;
							load_model_task->result_msg_queue = &this->msg_queue;
							load_model_task->resource_manager = resource_manager;
							load_model_task->physics_shape_type = shape_type;
							load_model_task->worker_allocator = worker_allocator;
							load_model_task->upload_thread = opengl_upload_thread;
							load_model_task->ob_to_world_matrix = obToWorldMatrix(*ob);

							load_item_queue.enqueueItem(queue_key, *ob, load_model_task, max_dist_for_ob_model_lod_level);
						}
						else
							load_item_queue.checkUpdateItemPosition(queue_key, *ob);
					}
				}

				// If the mesh wasn't loaded onto the GPU yet, add this object to the wait list, for when the mesh is loaded.
				if(!added_opengl_ob)
					this->loading_model_URL_to_world_ob_UID_map[ModelProcessingKey(lod_model_url, shape_type)].insert(ob->uid);

				load_placeholder = !added_opengl_ob;
			}
			else
			{
				// Update textures to correct LOD-level textures.
				if(ob->opengl_engine_ob.nonNull() && !ob->using_placeholder_model)
				{
					{
						glare::ArenaFrame frame(arena_allocator);
						ModelLoading::setMaterialTexPathsForLODLevel(*ob->opengl_engine_ob, ob_lod_level, ob->materials, ob->lightmap_url, /*tex_format_prefs=*/this->tex_format_prefs, *resource_manager, &arena_allocator);
					}
					assignLoadedOpenGLTexturesToMats(ob);
				}
			}
		}
		else if(ob->object_type == WorldObject::ObjectType_Splat)
		{
			// Splat clouds have no LOD levels (max_model_lod_level is always 0), so the model URL is used as-is, and the
			// model is only ever loaded once per object.
			if(!ob->model_url.empty() && (ob->loading_or_loaded_model_lod_level != 0))
			{
				ob->loading_or_loaded_model_lod_level = 0;

				bool added_opengl_ob = false;

				auto res = splat_data_cache.find(ob->model_url);
				if(res != splat_data_cache.end()) // If the cloud is already decoded:
				{
					loadPresentObjectSplatCloud(ob, res->second, world_state_lock);
					added_opengl_ob = true;
				}
				else if(resource_manager->isFileForURLPresent(ob->model_url))
				{
					const bool just_added = this->checkAddModelToProcessingSet(ob->model_url, /*shape (shouldn't be used)=*/PhysicsObject::ShapeType_tri_mesh); // Avoid making multiple LoadModelTasks for this cloud.
					const LoadItemQueueKey queue_key(ob->model_url, LoadItemQueueKey::Type_Model, PhysicsObject::ShapeType_tri_mesh);
					if(just_added)
					{
						// Decode the .sog in a different thread
						Reference<LoadModelTask> load_model_task = new LoadModelTask();

						load_model_task->resource = resource_manager->getOrCreateResourceForURL(ob->model_url);
						load_model_task->lod_model_url = ob->model_url;
						load_model_task->model_lod_level = 0;
						load_model_task->opengl_engine = this->opengl_engine;
						load_model_task->result_msg_queue = &this->msg_queue;
						load_model_task->resource_manager = resource_manager;
						load_model_task->physics_shape_type = PhysicsObject::ShapeType_tri_mesh; // not used
						load_model_task->worker_allocator = worker_allocator;
						// NOTE: upload_thread is deliberately left null: splat data has no geometry to upload, so the task
						// returns its result directly via result_msg_queue.
						load_model_task->ob_to_world_matrix = obToWorldMatrix(*ob);

						load_item_queue.enqueueItem(queue_key, *ob, load_model_task, max_dist_for_ob_model_lod_level);
					}
					else
						load_item_queue.checkUpdateItemPosition(queue_key, *ob);
				}

				// If the cloud isn't loaded yet, add this object to the wait list.
				if(!added_opengl_ob)
				{
					const ModelProcessingKey key(ob->model_url, /*shape (shouldn't be used)=*/PhysicsObject::ShapeType_tri_mesh);
					this->loading_model_URL_to_world_ob_UID_map[key].insert(ob->uid);
				}
			}
		}
		else if(ob->object_type == WorldObject::ObjectType_Group)
		{
			// Nothing to load for a group
		}
		else if(ob->object_type == WorldObject::ObjectType_ParticleEmitter)
		{
			// A particle emitter object has an emitter in the particle renderer, and a small cylinder marking its position, so that it can be seen and clicked on.
			if(ob->opengl_engine_ob.isNull())
			{
				assert(ob->physics_object.isNull());

				PhysicsObjectRef physics_ob = new PhysicsObject(/*collidable=*/false); // Not collidable, so avatars and objects pass through it, but it can still be clicked on.
				physics_ob->shape = this->particle_emitter_marker_shape;
				physics_ob->is_sensor = ob->isSensor();
				physics_ob->userdata = ob;
				physics_ob->userdata_type = 0;
				physics_ob->ob_uid = ob->uid;
				physics_ob->pos = ob->pos.toVec4fPoint();
				physics_ob->rot = Quatf::fromAxisAndAngle(normalise(ob->axis), ob->angle);
				physics_ob->scale = useScaleForWorldOb(ob->scale);

				GLObjectRef opengl_ob = opengl_engine->allocateObject();
				opengl_ob->mesh_data = this->particle_emitter_marker_opengl_mesh;
				opengl_ob->materials.resize(1);
				opengl_ob->materials[0].albedo_linear_rgb = toLinearSRGB(Colour3f(0.5f));
				opengl_ob->materials[0].materialise_effect = use_materialise_effect;
				opengl_ob->materials[0].materialise_start_time = ob->materialise_effect_start_time;
				opengl_ob->ob_to_world_matrix = ob_to_world_matrix;

				ob->opengl_engine_ob = opengl_ob;
				ob->physics_object = physics_ob;

				opengl_engine->addObject(ob->opengl_engine_ob);

				physics_world->addObject(ob->physics_object);

				addParticleEmitterForObject(*ob);

				loadScriptForObject(ob, world_state_lock); // Load any script for the object.
			}
		}
		else
		{
			throw glare::Exception("Invalid object_type: " + toString((int)(ob->object_type)));
		}

		if(load_placeholder)
		{
			if(ob->opengl_engine_ob.isNull() && !BitUtils::isBitSet(ob->flags, WorldObject::EXCLUDE_FROM_LOD_CHUNK_MESH))
			{
				// We will use part of the chunk geometry as the placeholder graphics for this object, while it is loading.
				// Use the sub-range of the indices from the LOD chunk geometry that correspond to this object.
				const bool ob_batch0_nonempty = ob->chunk_batch0_end > ob->chunk_batch0_start;
				const bool ob_batch1_nonempty = ob->chunk_batch1_end > ob->chunk_batch1_start;
				if(ob_batch0_nonempty || ob_batch1_nonempty) // If object has a chunk sub-range set:
				{
					// Get the chunk this object is in, if any
					const Vec4f centroid = ob->getCentroidWS();
					const Vec3i chunk_coords(Maths::floorToInt(centroid[0] / chunk_w), Maths::floorToInt(centroid[1] / chunk_w), 0);

					auto res = world_state->lod_chunks.find(chunk_coords);
					if(res != world_state->lod_chunks.end())
					{
						const LODChunk* chunk = res->second.ptr();
						if(chunk->graphics_ob)
						{
							assignLODChunkSubMeshPlaceholderToOb(chunk, ob);
						}
					}
				}
			}
		}

		if(this->selected_obs.contains(ob))
			addSelectionVisualsForObject(*ob); // Now that the graphics may have been loaded

		//print("\tModel loaded. (Elapsed: " + timer.elapsedStringNSigFigs(4) + ")");
	}
	catch(glare::Exception& e)
	{
		print("Error while loading object with UID " + ob->uid.toString() + ", model_url='" + toStdString(ob->model_url) + "': " + e.what());
	}
}


// Is the model_url what we get from converting resources/models/Cube.obj to bmesh?
// The original URL was 
// Cube_obj_11907297875084081315.bmesh
// But due to new mesh compression, checksum has changed.  So just check prefix.
static bool isModelURLBuiltInCube(const string_view url)
{
	return hasPrefix(url, "Cube_obj_");
}


// Icosahedron_obj_136334556484365507.bmesh
static bool isModelURLBuiltInIcosahedron(const string_view url)
{
	return hasPrefix(url, "Icosahedron_obj_");
}


// Create OpenGL and Physics objects for the WorldObject, given that the OpenGL and physics meshes are present in memory.
void GUIClient::loadPresentObjectGraphicsAndPhysicsModels(WorldObject* ob, const Reference<MeshData>& mesh_data, const Reference<PhysicsShapeData>& physics_shape_data, int ob_lod_level, int ob_model_lod_level, 
	int voxel_subsample_factor, WorldStateLock& world_state_lock)
{
	removeAndDeleteGLObjectsForOb(*ob); // Remove any existing OpenGL model

	// Remove previous physics object. If this is a dynamic or kinematic object, don't delete old object though, unless it's a placeholder.
	if(ob->physics_object.nonNull() && (ob->using_placeholder_model || !(ob->physics_object->isDynamic() || ob->physics_object->isKinematic())))
	{
		destroyVehiclePhysicsControllingObject(ob); // Destroy any vehicle controller controlling this object, as vehicle controllers have pointers to physics bodies, which we can't leave dangling.
		physics_world->removeObject(ob->physics_object);
		ob->physics_object = NULL;
	}

	// Create gl and physics object now
	Matrix4f ob_to_world_matrix = obToWorldMatrix(*ob);

	if(voxel_subsample_factor != 1)
		ob_to_world_matrix = ob_to_world_matrix * Matrix4f::uniformScaleMatrix((float)voxel_subsample_factor);

	{
		glare::ArenaFrame frame(arena_allocator);
		ob->opengl_engine_ob = ModelLoading::makeGLObjectForMeshDataAndMaterials(*opengl_engine, mesh_data->gl_meshdata, ob_lod_level, ob->materials, ob->lightmap_url, /*tex_format_prefs=*/this->tex_format_prefs, *resource_manager, &arena_allocator, ob_to_world_matrix);
	}

	if(ob->object_type == WorldObject::ObjectType_VoxelGroup)
		for(size_t z=0; z<ob->opengl_engine_ob->materials.size(); ++z)
			ob->opengl_engine_ob->materials[z].gen_planar_uvs = true;
						
	mesh_data->meshDataBecameUsed();
	ob->mesh_manager_data = mesh_data;// Hang on to a reference to the mesh data, so when object-uses of it are removed, it can be removed from the MeshManager with meshDataBecameUnused().

	physics_shape_data->shapeDataBecameUsed();
	ob->mesh_manager_shape_data = physics_shape_data; // Likewise for the physics mesh data.

	assignLoadedOpenGLTexturesToMats(ob);

	if(ob->use_materialise_effect_on_load)
	{
		const float current_time = (float)Clock::getTimeSinceInit();
		const bool use_materialise_effect = (current_time - ob->materialise_effect_start_time) < 2.0f;
		if(use_materialise_effect)
			for(size_t z=0; z<ob->opengl_engine_ob->materials.size(); ++z)
			{
				ob->opengl_engine_ob->materials[z].materialise_effect = use_materialise_effect;
				ob->opengl_engine_ob->materials[z].materialise_start_time = ob->materialise_effect_start_time;
			}
	}


	ob->loading_or_loaded_model_lod_level = ob_model_lod_level; // NOTE: probably not needed as should have been set when loading started

	// Create physics object 
	if(ob->physics_object.isNull()) // if object was dynamic, we may not have unloaded its physics object above, check.
	{
		ob->physics_object = new PhysicsObject(/*collidable=*/ob->isCollidable());

		PhysicsShape use_shape = physics_shape_data->physics_shape;
		if(ob->centre_of_mass_offset_os != Vec3f(0.f))
			use_shape = PhysicsWorld::createCOMOffsetShapeForShape(physics_shape_data->physics_shape, ob->centre_of_mass_offset_os.toVec4fVector());

		ob->physics_object->shape = use_shape;
		ob->physics_object->is_sensor = ob->isSensor();
		ob->physics_object->userdata = ob;
		ob->physics_object->userdata_type = 0;
		ob->physics_object->ob_uid = ob->uid;
		ob->physics_object->pos = ob->pos.toVec4fPoint();
		ob->physics_object->rot = Quatf::fromAxisAndAngle(normalise(ob->axis), ob->angle);
		ob->physics_object->scale = useScaleForWorldOb(ob->scale);

		ob->physics_object->motion_type = ob->isDynamic() ? PhysicsObject::MotionType_dynamic : ((!ob->script.empty()) ? PhysicsObject::MotionType_kinematic : PhysicsObject::MotionType_static);
		ob->physics_object->is_sphere = isModelURLBuiltInIcosahedron(ob->model_url);
		ob->physics_object->is_cube   = isModelURLBuiltInCube(       ob->model_url);

		ob->physics_object->mass = ob->mass;
		ob->physics_object->friction = ob->friction;
		ob->physics_object->restitution = ob->restitution;

		physics_world->addObject(ob->physics_object);

		if(ob->was_just_created && ob->isDynamic())
			physics_world->activateObject(ob->physics_object);

		if(ob->linear_vel_pending)
		{
			if(ob->isDynamic())
				physics_world->setLinearVelocity(*ob->physics_object, ob->linear_vel);
			ob->linear_vel_pending = false;
		}
	}


	if(hasPrefix(ob->content, "biome: park"))
	{
		ob->opengl_engine_ob->draw_to_mask_map = true;

		if(this->terrain_system.nonNull())
			this->terrain_system->invalidateVegetationMap(ob->getAABBWS());
	}


	updateDrawSnowForObject(*ob);

	//Timer timer;
	opengl_engine->addObject(ob->opengl_engine_ob);
	//if(timer.elapsed() > 0.01) conPrint("addObject took                    " + timer.elapsedStringNSigFigs(5));


	// Add any objects with mp4 textures to the set of animated objects. (if not already)
	for(size_t i=0; i<ob->materials.size(); ++i)
	{
		if(	::hasExtension(ob->materials[i]->colour_texture_url,   "mp4") ||
			::hasExtension(ob->materials[i]->emission_texture_url, "mp4"))
		{
			if(ob->animated_tex_data.isNull())
			{
				ob->animated_tex_data = new AnimatedTexObData();
				this->obs_with_animated_tex.insert(ob);
			}

			ob->animated_tex_data->rescanObjectForAnimatedTextures(opengl_engine.ptr(), ob, rng, *animated_texture_manager);
		}
	}


	//ui->indigoView->objectAdded(*ob, *this->resource_manager);

	loadScriptForObject(ob, world_state_lock); // Load any script for the object.

	// If we replaced the model for a selected object, add the selection visuals to the new model.
	if(this->selected_obs.contains(ob))
		addSelectionVisualsForObject(*ob);
}


// The meshdata for the avatar model is loaded into the opengl engine.
// Create gl_ob for avatar.
// Assign any loaded textures.
void GUIClient::loadPresentAvatarModel(Avatar* avatar, int av_lod_level, const Reference<MeshData>& mesh_data)
{
	// conPrint("GUIClient::loadPresentAvatarModel.  URL: " + toStdString(avatar->avatar_settings.model_url));

	avatar->graphics.destroy(*opengl_engine, *physics_world, /*destroy gear models=*/false);


	const Matrix4f ob_to_world_matrix = obToWorldMatrix(*avatar);

	// Create graphics ob
	glare::ArenaFrame frame(arena_allocator);
	avatar->graphics.skinned_gl_ob = ModelLoading::makeGLObjectForMeshDataAndMaterials(*opengl_engine, mesh_data->gl_meshdata, av_lod_level, avatar->avatar_settings.materials, /*lightmap_url=*/URLString(), 
		/*tex_format_prefs=*/this->tex_format_prefs, *resource_manager, &arena_allocator, ob_to_world_matrix);

	mesh_data->meshDataBecameUsed();
	avatar->graphics.mesh_data = mesh_data; // Hang on to a reference to the mesh data, so when object-uses of it are removed, it can be removed from the MeshManager with meshDataBecameUnused().

	// Load animation data for ready-player-me type avatars
	if(!avatar->graphics.skinned_gl_ob->mesh_data->animation_data.retarget_adjustments_set)
	{
		const GLMemUsage old_mem_usage = avatar->graphics.skinned_gl_ob->mesh_data->getTotalMemUsage();

		// Append the first animation (Idle) and build the retargetting data.
		avatar->graphics.skinned_gl_ob->mesh_data->animation_data.loadAndRetargetAnim(*animation_manager.getAnimation("Idle.subanim", *resource_manager));

		// Append all the other animations
		for(size_t i=0; i<staticArrayNumElems(movement_anim_names); ++i)
			if(!stringEqual(movement_anim_names[i], "Idle"))
				avatar->graphics.skinned_gl_ob->mesh_data->animation_data.appendAnimationData(*animation_manager.getAnimation(URLString(movement_anim_names[i]) + ".subanim", *resource_manager));

		const GLMemUsage new_mem_usage = avatar->graphics.skinned_gl_ob->mesh_data->getTotalMemUsage();

		// The mesh manager keeps a running total of the amount of memory used by inserted meshes.  Therefore it needs to be informed if the size of one of them changes.
		mesh_manager.meshMemoryAllocatedChanged(old_mem_usage, new_mem_usage);
	}

	avatar->graphics.build(avatar->our_avatar);

	assignLoadedOpenGLTexturesToAvatarMats(avatar, &arena_allocator);

	// Enable materialise effect if needed
	const float current_time = (float)Clock::getTimeSinceInit();
	const bool use_materialise_effect = avatar->use_materialise_effect_on_load && (current_time - avatar->materialise_effect_start_time < 2.0f);

	for(size_t z=0; z<avatar->graphics.skinned_gl_ob->materials.size(); ++z)
	{
		avatar->graphics.skinned_gl_ob->materials[z].materialise_effect = use_materialise_effect;
		avatar->graphics.skinned_gl_ob->materials[z].materialise_start_time = avatar->materialise_effect_start_time;
	}

	avatar->graphics.loaded_lod_level = av_lod_level;

	avatar->graphics.skinned_gl_ob->draw_snow = false;
	opengl_engine->addObject(avatar->graphics.skinned_gl_ob);

	// If the inventory UI is open, set the avatar preview in it.
	if(avatar->isOurAvatar() && gear_inventory_ui)
		gear_inventory_ui->setAvatarGLObject(avatar->graphics, avatar->graphics.skinned_gl_ob, avatar->avatar_settings.pre_ob_to_world_matrix);

	// See if there is a gesture animation we should be playing, and if so, play it.
	if(!avatar->current_gesture_name.empty())
	{
		const double cur_time = Clock::getTimeSinceInit(); // Used for animation, interpolation etc..

		// Sync playback.
		// Consider at some time t, 10 seconds from now:
		// t = cur_time + 10
		// and start_global_time = 100, cur_global_time = 105 (e.g. anim was started 5 secs ago by another user)
		// then time_in_anim = t + use_time_offset = (cur_time + 10) + (-cur_time + (cur_global_time - start_global_time))
		// = 10 + (105 - 100) = 10 + 5 = 15
		const double time_offset = world_state->getCurrentGlobalTime() - avatar->current_gesture_start_global_time;

		avatar->performGesture(cur_time, avatar->current_gesture_name, avatar->current_gesture_URL, avatar->current_gesture_flags, avatar->current_gesture_start_global_time, time_offset, animation_manager, *resource_manager);
	}

	// conPrint("GUIClient::loadPresentAvatarModel done");
}


void GUIClient::loadPresentGearModel(const GearItem* item, EquippedGearGraphics* equipped_gear_graphics, Avatar* avatar, int av_lod_level, const Reference<MeshData>& mesh_data)
{
	conPrint("GUIClient::loadPresentGearModel.  URL: " + toStdString(item->model_url));

	// Remove any previous model for the gear
	checkRemoveObAndSetRefToNull(opengl_engine, equipped_gear_graphics->gear_gl_ob);

	// Create gl and physics object now
	glare::ArenaFrame frame(arena_allocator);
	GLObjectRef gl_ob = ModelLoading::makeGLObjectForMeshDataAndMaterials(*opengl_engine, mesh_data->gl_meshdata, av_lod_level, item->materials, /*lightmap_url=*/URLString(), 
		/*tex_format_prefs=*/this->tex_format_prefs, *resource_manager, &arena_allocator, Matrix4f::identity());

	equipped_gear_graphics->gear_gl_ob = gl_ob;
	equipped_gear_graphics->mesh_data = mesh_data;
	mesh_data->meshDataBecameUsed();

	avatar->graphics.updateGearBones();

	assignLoadedOpenGLTexturesToGearItemMats(item, equipped_gear_graphics, &arena_allocator);

	const float current_time = (float)Clock::getTimeSinceInit();

	for(size_t z=0; z<gl_ob->materials.size(); ++z)
	{
		gl_ob->materials[z].materialise_effect = true;
		gl_ob->materials[z].materialise_start_time = current_time;
	}

//TEMP TODO avatar->graphics.loaded_lod_level = av_lod_level;

	gl_ob->draw_snow = false;
	opengl_engine->addObject(gl_ob);

	// Update gear inventory avatar preview
	if(avatar->our_avatar && gear_inventory_ui)
		gear_inventory_ui->setAvatarGLObject(avatar->graphics, avatar->graphics.skinned_gl_ob, avatar->avatar_settings.pre_ob_to_world_matrix);


	conPrint("GUIClient::loadPresentGearModel done");
}


Avatar* GUIClient::getOurAvatar(WorldStateLock&)
{
	auto res = this->world_state->avatars.find(this->client_avatar_uid);
	if(res != this->world_state->avatars.end())
		return res->second.ptr();
	else
		return nullptr;
}


// A gear item has been edited in the GearEditorUI.
void GUIClient::gearItemChangedOnOurAvatar(GearItem* updated_item)
{
	//----------- Update equipped_gear_graphics vector -------------
	{
		WorldStateLock lock(this->world_state->mutex);
		Avatar* avatar = getOurAvatar(lock);
		if(avatar)
		{
			if(avatar->equipped_gear.items.size() != avatar->graphics.equipped_gear_graphics.size())
				avatar->graphics.equipped_gear_graphics.resize(avatar->equipped_gear.items.size());

			for(size_t i=0; i<avatar->graphics.equipped_gear_graphics.size(); ++i)
			{
				if(avatar->equipped_gear.items[i]->id == updated_item->id)
				{
					avatar->equipped_gear.items[i] = updated_item;

					// Copy state.  NOTE: why is this needed?
					//avatar->equipped_gear.items[i]->bone_name   = item->bone_name;
					//avatar->equipped_gear.items[i]->translation = item->translation;
					//avatar->equipped_gear.items[i]->scale       = item->scale;
					//avatar->equipped_gear.items[i]->axis        = item->axis;
					//avatar->equipped_gear.items[i]->angle       = item->angle;
					// etc...


					avatar->graphics.equipped_gear_graphics[i].gear_id   = updated_item->id;
					avatar->graphics.equipped_gear_graphics[i].bone_name = updated_item->bone_name;
					avatar->graphics.equipped_gear_graphics[i].bone_node_i = -1; // Clear bone binding
					avatar->graphics.equipped_gear_graphics[i].transform = updated_item->gearObToBoneSpaceMatrix();
				}
			}

			avatar->graphics.updateGearBones();
		}
	}

	// Make GearItemUpdate packet and enqueue to send to server
	MessageUtils::initPacket(scratch_packet, Protocol::GearItemUpdate);
	updated_item->writeToStream(scratch_packet);
	MessageUtils::updatePacketLengthField(scratch_packet);

	// Instead of sending immediately, add to latest_gear_item_update_msg to send later so as not to spam server.
	latest_gear_item_update_msg[updated_item->id] = scratch_packet;

	gear_item_update_sender.checkSend(timer_queue, /*send_func=*/[this]()
		{
			// conPrint("    send_func lambda at " + doubleToStringMaxNDecimalPlaces(Clock::getTimeSinceInit(), 3));
			for(auto it = latest_gear_item_update_msg.begin(); it != latest_gear_item_update_msg.end(); ++it)
			{
				SocketBufferOutStream& packet = it->second;
				enqueueMessageToSend(*this->client_thread, packet);
			}
			latest_gear_item_update_msg.clear();
		}
	);
}


// Check if the avatar model file is downloaded.
// If so, load the model into the OpenGL engine.
// If not, queue up the model download.
// Also enqueue any downloads for missing resources such as textures.
void GUIClient::loadModelForAvatar(Avatar* avatar)
{
	const int ob_lod_level = avatar->getLODLevel(cam_controller.getPosition());
	const int ob_model_lod_level = ob_lod_level;

	const float max_dist_for_ob_lod_level = avatar->getMaxDistForLODLevel(ob_lod_level);
	const float max_dist_for_ob_model_lod_level = avatar->getMaxDistForLODLevel(ob_model_lod_level);


	// If we have a model loaded, and it has the correct LOD level, we don't need to do anything.
	if(avatar->graphics.skinned_gl_ob && (avatar->graphics.loaded_lod_level == ob_lod_level))
		return;

	Timer timer;
	

	// If the avatar model URL is empty, we will be using the default xbot model.  Need to make it be rotated from y-up to z-up, and assign materials.
	if(avatar->avatar_settings.model_url.empty())
	{
		avatar->avatar_settings.model_url = DEFAULT_AVATAR_MODEL_URL;
		avatar->avatar_settings.materials.resize(2);

		avatar->avatar_settings.materials[0] = new WorldMaterial();
		avatar->avatar_settings.materials[0]->colour_rgb = Avatar::defaultMat0Col();
		avatar->avatar_settings.materials[0]->metallic_fraction.val = Avatar::default_mat0_metallic_frac;
		avatar->avatar_settings.materials[0]->roughness.val = Avatar::default_mat0_roughness;

		avatar->avatar_settings.materials[1] = new WorldMaterial();
		avatar->avatar_settings.materials[1]->colour_rgb = Avatar::defaultMat1Col();
		avatar->avatar_settings.materials[1]->metallic_fraction.val = Avatar::default_mat1_metallic_frac;

		const float EYE_HEIGHT = 1.67f;
		const Matrix4f to_z_up(Vec4f(1,0,0,0), Vec4f(0, 0, 1, 0), Vec4f(0, -1, 0, 0), Vec4f(0,0,0,1));
		avatar->avatar_settings.pre_ob_to_world_matrix = Matrix4f::translationMatrix(0, 0, -EYE_HEIGHT) * to_z_up;
	}


	try
	{
		const bool avatar_is_default_model = avatar->avatar_settings.model_url == DEFAULT_AVATAR_MODEL_URL;

		// Start downloading any resources we don't have that the object uses.
		//if(!avatar_is_default_model) // Avoid downloading optimised version of default avatar; is already optimised.  NEW: needed for gear now.
			startDownloadingResourcesForAvatar(avatar, ob_lod_level);

		startLoadingTexturesForAvatar(*avatar, ob_lod_level, max_dist_for_ob_lod_level);

		// Add any objects with gif or mp4 textures to the set of animated objects.
		/*for(size_t i=0; i<avatar->materials.size(); ++i)
		{
			if(::hasExtension(avatar->materials[i]->colour_texture_url, "gif") || ::hasExtensionStringView(avatar->materials[i]->colour_texture_url, "mp4"))
			{
				//Reference<AnimatedTexObData> anim_data = new AnimatedTexObData();
				this->obs_with_animated_tex.insert(std::make_pair(ob, AnimatedTexObData()));
			}
		}*/

		//-------------------------------- Load or start loading the avatar model --------------------------
		{
			bool added_opengl_ob = false;

			WorldObject::GetLODModelURLOptions options(/*get_optimised_mesh=*/this->server_has_optimised_meshes, this->server_opt_mesh_version);
			const URLString lod_model_url = avatar_is_default_model ? DEFAULT_AVATAR_MODEL_URL : WorldObject::getLODModelURLForLevel(avatar->avatar_settings.model_url, /*model min LOD lvl=*/0, ob_model_lod_level, options);

			avatar->graphics.loaded_lod_level = ob_lod_level;


			Reference<MeshData> mesh_data = mesh_manager.getMeshData(lod_model_url);
			if(mesh_data.nonNull())
			{
				const bool is_meshdata_loaded_into_opengl = mesh_data->gl_meshdata->vbo_handle.valid();
				if(is_meshdata_loaded_into_opengl)
				{
					loadPresentAvatarModel(avatar, ob_lod_level, mesh_data);

					added_opengl_ob = true;
				}
			}
			else
			{
				if(resource_manager->isFileForURLPresent(lod_model_url))
				{
					const LoadItemQueueKey queue_key(lod_model_url, LoadItemQueueKey::Type_Model, PhysicsObject::ShapeType_tri_mesh);
					const bool just_added = this->checkAddModelToProcessingSet(lod_model_url, /*shape (shouldn't be used)=*/PhysicsObject::ShapeType_tri_mesh); // Avoid making multiple LoadModelTasks for this mesh.
					if(just_added)
					{
						// Do the model loading in a different thread
						Reference<LoadModelTask> load_model_task = new LoadModelTask();

						load_model_task->resource = resource_manager->getOrCreateResourceForURL(lod_model_url);
						load_model_task->lod_model_url = lod_model_url;
						load_model_task->model_lod_level = ob_model_lod_level;
						load_model_task->opengl_engine = this->opengl_engine;
						load_model_task->result_msg_queue = &this->msg_queue;
						load_model_task->resource_manager = resource_manager;
						load_model_task->build_physics_ob = false; // Don't build physics object for avatar mesh, as it isn't used, and can be slow to build.
						load_model_task->worker_allocator = worker_allocator;
						load_model_task->upload_thread = opengl_upload_thread;
						load_model_task->ob_to_world_matrix = obToWorldMatrix(*avatar);

						load_item_queue.enqueueItem(queue_key, *avatar, load_model_task, max_dist_for_ob_model_lod_level);
					}
					else
						load_item_queue.checkUpdateItemPosition(queue_key, *avatar);
				}
			}

			if(!added_opengl_ob)
			{
				this->loading_model_URL_to_avatar_UID_map[lod_model_url].insert(avatar->uid);
			}

			//print("\tModel loaded. (Elapsed: " + timer.elapsedStringNSigFigs(4) + ")");
		}

		//-------------------------------- Load or start loading the equipped gear models --------------------------

		// Build equipped gear graphics vector
		if(avatar->equipped_gear.items.size() != avatar->graphics.equipped_gear_graphics.size())
		{
			avatar->graphics.equipped_gear_graphics.resize(avatar->equipped_gear.items.size());
			for(size_t i=0; i<avatar->graphics.equipped_gear_graphics.size(); ++i)
			{
				avatar->graphics.equipped_gear_graphics[i].gear_id   = avatar->equipped_gear.items[i]->id;
				avatar->graphics.equipped_gear_graphics[i].bone_name = avatar->equipped_gear.items[i]->bone_name;
				avatar->graphics.equipped_gear_graphics[i].transform = avatar->equipped_gear.items[i]->gearObToBoneSpaceMatrix();
			}
		}


		for(size_t i=0; i<avatar->graphics.equipped_gear_graphics.size(); ++i)
		{
			GearItem* gear_item = avatar->equipped_gear.items[i].ptr();
			EquippedGearGraphics* equipped_gear_graphics = &avatar->graphics.equipped_gear_graphics[i];

			bool added_opengl_ob = false;

			WorldObject::GetLODModelURLOptions options(/*get_optimised_mesh=*/this->server_has_optimised_meshes, this->server_opt_mesh_version);
			const URLString lod_model_url = WorldObject::getLODModelURLForLevel(gear_item->model_url, /*model min LOD lvl=*/0, ob_model_lod_level, options);

			Reference<MeshData> mesh_data = mesh_manager.getMeshData(lod_model_url);
			if(mesh_data.nonNull())
			{
				const bool is_meshdata_loaded_into_opengl = mesh_data->gl_meshdata->vbo_handle.valid();
				if(is_meshdata_loaded_into_opengl)
				{
					loadPresentGearModel(gear_item, equipped_gear_graphics, avatar, ob_lod_level, mesh_data);
					added_opengl_ob = true;
				}
			}
			else
			{
				if(resource_manager->isFileForURLPresent(lod_model_url))
				{
					const LoadItemQueueKey queue_key(lod_model_url, LoadItemQueueKey::Type_Model, PhysicsObject::ShapeType_tri_mesh);
					const bool just_added = this->checkAddModelToProcessingSet(lod_model_url, /*shape (shouldn't be used)=*/PhysicsObject::ShapeType_tri_mesh); // Avoid making multiple LoadModelTasks for this mesh.
					if(just_added)
					{
						js::Vector<bool, 16> mat_transparent(gear_item->materials.size());
						for(size_t z=0; z<gear_item->materials.size(); ++z)
							mat_transparent[z] = gear_item->materials[z]->opacity.val < 1.f;

						// Do the model loading in a different thread
						Reference<LoadModelTask> load_model_task = new LoadModelTask();

						load_model_task->resource = resource_manager->getOrCreateResourceForURL(lod_model_url);
						load_model_task->lod_model_url = lod_model_url;
						load_model_task->model_lod_level = ob_model_lod_level;
						load_model_task->opengl_engine = this->opengl_engine;
						load_model_task->result_msg_queue = &this->msg_queue;
						load_model_task->resource_manager = resource_manager;
						load_model_task->build_physics_ob = false; // Don't build physics object for avatar mesh, as it isn't used, and can be slow to build.
						load_model_task->worker_allocator = worker_allocator;
						load_model_task->upload_thread = opengl_upload_thread;
						load_model_task->ob_to_world_matrix = obToWorldMatrix(*avatar);
						load_model_task->mat_transparent = mat_transparent;

						load_item_queue.enqueueItem(queue_key, *avatar, load_model_task, max_dist_for_ob_model_lod_level);
					}
					else
						load_item_queue.checkUpdateItemPosition(queue_key, *avatar);
				}
			}

			if(!added_opengl_ob)
				this->loading_model_URL_to_avatar_UID_map[lod_model_url].insert(avatar->uid);
		}
	}
	catch(glare::Exception& e)
	{
		print("Error while loading avatar with UID " + avatar->uid.toString() + ", model_url='" + toStdString(avatar->avatar_settings.model_url) + "': " + e.what());
	}
}


// Remove any existing instances of this object from the instance set, also from 3d engine and physics engine.
void GUIClient::removeInstancesOfObject(WorldObject* prototype_ob)
{
	//for(size_t z=0; z<prototype_ob->instances.size(); ++z)
	//{
	//	InstanceInfo& instance = prototype_ob->instances[z];
	//	
	//	if(instance.physics_object.nonNull())
	//	{
	//		physics_world->removeObject(instance.physics_object); // Remove from physics engine
	//		instance.physics_object = NULL;
	//	}
	//}
	//
	//prototype_ob->instances.clear();
	//prototype_ob->instance_matrices.clear();
}


void GUIClient::removeObScriptingInfo(WorldObject* ob)
{
	removeInstancesOfObject(ob);
	if(ob->script_evaluator)
	{
#if !EMSCRIPTEN
		sendWinterShaderEvaluatorToGarbageDeleterThread(ob->script_evaluator);
#endif
		ob->script_evaluator = NULL;
		this->obs_with_scripts.erase(ob);
	}

	// Remove any path controllers for this object
	for(int i=(int)path_controllers.size() - 1; i >= 0; --i)
	{
		if(path_controllers[i]->controlled_ob.ptr() == ob)
		{
			path_controllers.erase(path_controllers.begin() + i);
		}
	}
	ob->is_path_controlled = false;
}


void GUIClient::loadScriptForObject(WorldObject* ob, WorldStateLock& world_state_lock)
{
	PERFORMANCEAPI_INSTRUMENT_FUNCTION();
	ZoneScoped; // Tracy profiler

	// If the script changed bit was set, destroy the script evaluator, we will create a new one.
 	if(BitUtils::isBitSet(ob->changed_flags, WorldObject::SCRIPT_CHANGED))
	{
		// Clear SCRIPT_CHANGED flag first.  That way if an exception is thrown below, we won't try and create the script again repeatedly on LOD changes etc.
		BitUtils::zeroBit(ob->changed_flags, WorldObject::SCRIPT_CHANGED);

		// conPrint("GUIClient::loadScriptForObject(): SCRIPT_CHANGED bit was set, destroying script_evaluator.");
		
		removeObScriptingInfo(ob);

		// Keep the UI activation of any previous Lua script for the object, so that a reloaded script, e.g. after its UI is unblocked or its script is edited,
		// can create UI without the user interacting with it again.
		const bool prev_ui_activated = ob->sub_lua_script && ob->sub_lua_script->ui_activated;

		// Remove any previous Lua script, whatever the new script is.  Destroying it removes its UI widgets and timers.
		ob->sub_lua_script = NULL;
		scripted_ob_proximity_checker.removeObject(ob);

		if(hasPrefix(ob->script, "<?xml"))
		{
			const double global_time = this->world_state->getCurrentGlobalTime();

			Reference<ObjectPathController> path_controller;
			Reference<Scripting::VehicleScript> vehicle_script;
			Scripting::parseXMLScript(ob, ob->script, global_time, path_controller, vehicle_script);

			if(path_controller.nonNull())
			{
				path_controllers.push_back(path_controller);

				ObjectPathController::sortPathControllers(path_controllers);

				ob->is_path_controlled = true;

				// conPrint("Added path controller, path_controllers.size(): " + toString(path_controllers.size()));
				if(ob->isDynamic() && (ob->creator_id == this->logged_in_user_id) && ob->is_selected)
					showErrorNotification("Object with follow-path script has the 'dynamic' physics option enabled.  Disable it for the follow-path script to work.");
			}

			if(vehicle_script.nonNull())
			{
				ob->vehicle_script = vehicle_script;
				// conPrint("Added hover car script to object");
			}

			if(getSingleSelectedOb() == ob) // Path visualisation is only shown for a single selected object.
				createPathControlledPathVisObjects(*ob); // Create or update 3d path visualisation.
		}

		updateDrawSnowForObject(*ob); // is_path_controlled may have changed.

		if(!ob->script.empty() && ob->script_evaluator.isNull())
		{
			const bool just_inserted = checkAddScriptToProcessingSet(ob->script); // Mark script as being processed so another LoadScriptTask doesn't try and process it also.
			if(just_inserted)
			{
				Reference<LoadScriptTask> task = new LoadScriptTask();
				task->base_dir_path = base_dir_path;
				task->result_msg_queue = &msg_queue;
				task->script_content = ob->script;
				const LoadItemQueueKey queue_key(toURLString("script_" + ob->uid.toString()), LoadItemQueueKey::Type_Script);
				load_item_queue.enqueueItem(/*key=*/queue_key, *ob, task, /*task max dist=*/std::numeric_limits<float>::infinity());
			}

			loading_script_contents_to_world_ob_UID_map[ob->script].insert(ob->uid);
		}


		if(hasPrefix(ob->script, "--lua"))
		{
			try
			{
				if((ob->creator_id == this->logged_in_user_id) && ob->is_selected)
					ui_interface->printFromLuaScript("Running script at " + Clock::get12HourClockLocalTimeOfDayString(), ob->uid);

				ob->sub_lua_script = new SubstrataLuaScript(this->lua_vm, /*script output handler=*/this, ob->script, ob, this, world_state_lock);
				ob->sub_lua_script->ui_activated = prev_ui_activated; // Before exec(), so that top-level code can create UI.
				ob->sub_lua_script->exec(world_state_lock);

				// Start loading any audio files the script declares with @resource
				for(size_t i=0; i<ob->sub_lua_script->resource_URLs.size(); ++i)
				{
					const URLString& URL = ob->sub_lua_script->resource_URLs[i].URL;
					if(FileTypes::hasAudioFileExtension(URL)) // Scripts can declare other resource types, such as images and models.
					{
						ResourceRef resource = resource_manager->getExistingResourceForURL(URL);
						if(resource && resource->isPresent())
						{
							const AudioProcessingKey key(URL, /*mem_map_file=*/false);
							const bool just_inserted = checkAddAudioToProcessingSet(key); // Mark audio as being processed so another LoadAudioTask doesn't try and process it also.
							if(just_inserted)
							{
								// conPrint("Launching LoadAudioTask");
								// Do the audio file loading in a different thread
								Reference<LoadAudioTask> load_audio_task = new LoadAudioTask();

								load_audio_task->mem_map_file = false;
								load_audio_task->audio_url = URL;
								load_audio_task->audio_path = resource_manager->getLocalAbsPathForResource(*resource);
								load_audio_task->result_msg_queue = &this->msg_queue;

								const LoadItemQueueKey queue_key(URL, LoadItemQueueKey::Type_Audio, /*mem_map_file=*/false);
								load_item_queue.enqueueItem(queue_key, *ob, load_audio_task, /*task max dist=*//*maxAudioDistForSourceVolFactor(1.f)*/1.0e10f);
							}

							loading_audio_URL_to_world_ob_UID_map[key].insert(ob->uid);
						}
					}
				}


				// Add this object to scripted_ob_proximity_checker if it has any spatial event handlers.  TEMP: just add in all cases.
				scripted_ob_proximity_checker.addObject(ob);
			}
			catch(glare::Exception& e)
			{
				ob->sub_lua_script = nullptr;
				throw glare::Exception("Error while creating Lua script: " + e.what());
			}
		}
	}

	
	// If we have a script evaluator already, but the opengl ob has been recreated (due to LOD level changes), we need to recreate the instance_matrices VBO
	//if(ob->script_evaluator.nonNull() && ob->opengl_engine_ob.nonNull() && ob->opengl_engine_ob->instance_matrix_vbo.isNull() && !ob->instance_matrices.empty())
	//{
	//	ob->opengl_engine_ob->enableInstancing(*opengl_engine->vert_buf_allocator, ob->instance_matrices.data(), sizeof(Matrix4f) * ob->instance_matrices.size());
	//
	//	opengl_engine->objectMaterialsUpdated(*ob->opengl_engine_ob); // Reload mat to enable instancing
	//}
}


void GUIClient::handleScriptLoadedForObUsingScript(ScriptLoadedThreadMessage* loaded_msg, WorldObject* ob)
{
	assert(loaded_msg->script == ob->script);
	assert(loaded_msg->script_evaluator.nonNull());

	try
	{
		if(ob->script_evaluator)
		{
#if !EMSCRIPTEN
			sendWinterShaderEvaluatorToGarbageDeleterThread(ob->script_evaluator);
#endif
			ob->script_evaluator = nullptr;
		}

		ob->script_evaluator = loaded_msg->script_evaluator;

		const std::string script_content = loaded_msg->script;

		// Handle instancing command if present
		//int count = 0;
		//if(ob->object_type == WorldObject::ObjectType_Generic) // Only allow instancing on objects (not spotlights etc. yet)
		//{
		//	const std::vector<std::string> lines = StringUtils::splitIntoLines(script_content);
		//	for(size_t z=0; z<lines.size(); ++z)
		//	{
		//		if(::hasPrefix(lines[z], "#instancing"))
		//		{
		//			Parser parser(lines[z]);
		//			parser.parseString("#instancing");
		//			parser.parseWhiteSpace();
		//			if(!parser.parseInt(count))
		//				throw glare::Exception("Failed to parse count after #instancing.");
		//		}
		//	}
		//}
		//
		//const int MAX_COUNT = 100;
		//count = myMin(count, MAX_COUNT);

		this->obs_with_scripts.insert(ob);

		//if(count > 0) // If instancing was requested:
		//{
		//	// conPrint("Doing instancing with count " + toString(count));
		//
		//	removeInstancesOfObject(ob); // Make sure we remove any existing physics objects for existing instances.
		//
		//	ob->instance_matrices.resize(count);
		//	ob->instances.resize(count);
		//
		//	// Create a bunch of copies of this object
		//	for(size_t z=0; z<(size_t)count; ++z)
		//	{
		//		InstanceInfo* instance = &ob->instances[z];
		//
		//		assert(instance->physics_object.isNull());
		//
		//		instance->instance_index = (int)z;
		//		instance->num_instances = count;
		//		instance->script_evaluator = ob->script_evaluator;
		//		instance->prototype_object = ob;
		//
		//		instance->pos = ob->pos;
		//		instance->axis = ob->axis;
		//		instance->angle = ob->angle;
		//		instance->scale = ob->scale;
		//
		//		// Make physics object
		//		if(ob->physics_object.nonNull())
		//		{
		//			PhysicsObjectRef physics_ob = new PhysicsObject(/*collidable=*/ob->isCollidable());
		//			physics_ob->shape = ob->physics_object->shape;
		//			physics_ob->kinematic = true;
		//
		//			instance->physics_object = physics_ob;
		//
		//			physics_ob->userdata = instance;
		//			physics_ob->userdata_type = 2;
		//			physics_ob->ob_uid = UID(6666666);
		//
		//			physics_ob->pos = ob->pos.toVec4fPoint();
		//			physics_ob->rot = Quatf::fromAxisAndAngle(normalise(ob->axis), ob->angle);
		//			physics_ob->scale = useScaleForWorldOb(ob->scale);
		//
		//			physics_world->addObject(physics_ob);
		//		}
		//
		//		ob->instance_matrices[z] = obToWorldMatrix(*ob); // Use transform of prototype object for now.
		//	}
		//
		//	if(ob->opengl_engine_ob.nonNull())
		//	{
		//		ob->opengl_engine_ob->enableInstancing(*opengl_engine->vert_buf_allocator, ob->instance_matrices.data(), sizeof(Matrix4f) * count);
		//				
		//		opengl_engine->objectMaterialsUpdated(*ob->opengl_engine_ob); // Reload mat to enable instancing
		//	}
		//}
	}
	catch(glare::Exception& e)
	{
		// If this user created this model, show the error message.
		//if(ob->creator_id == this->logged_in_user_id)
		//{
		//	// showErrorNotification("Error while loading script '" + ob->script + "': " + e.what());
		//}

		print("Error while loading script '" + ob->script + "': " + e.what());
	}
}


// Object model has been loaded, now do biome scattering over it, if not done already for this object
void GUIClient::doBiomeScatteringForObject(WorldObject* ob)
{
#if 0
	PERFORMANCEAPI_INSTRUMENT_FUNCTION();
	ZoneScoped; // Tracy profiler

	if(::hasPrefix(ob->content, "biome:"))
	{
		if(!biome_manager->isObjectInBiome(ob))
		{
			biome_manager->initTexturesAndModels(resources_dir_path, *opengl_engine, *resource_manager);
		}
	}
#endif
}


// Hangs on to the LoadedBuffer reference to keep it alive.
class LoadedBufferAudioDataSource : public glare::MP3AudioStreamerDataSource
{
public:
	virtual ~LoadedBufferAudioDataSource() {}

	virtual const uint8* getData() { return (const uint8*)loaded_buffer->buffer; }
	virtual size_t getSize() { return loaded_buffer->buffer_size; }

	Reference<LoadedBuffer> loaded_buffer;
};


void GUIClient::playScriptSound(const WorldObject& ob, const URLString& URL)
{
	// The decoded sound is inserted into the audio engine under the resource's local path (see Msg_AudioLoadedThreadMessage handling).
	// On the web client the resource is never marked as present, but the local path still works as the key.
	ResourceRef resource = resource_manager->getExistingResourceForURL(URL);
	if(resource)
	{
		const std::string sound_local_abs_path = resource_manager->getLocalAbsPathForResource(*resource);
		if(audio_engine.isSoundFileInserted(sound_local_abs_path))
			audio_engine.playOneShotSound(sound_local_abs_path, ob.pos.toVec4fPoint());
	}
}


// Try and start loading the audio file for the world object, as specified by ob->audio_source_url.
// If the audio file is already loaded, (e.g. ob->loaded_audio_source_url == ob->audio_source_url), then do nothing.
// If the object is further than MAX_AUDIO_DIST from the camera, don't load the audio.
//
// loaded_buffer is for emscripten, when resource is loaded directly from memory instead of disk.   may be null.
void GUIClient::loadAudioForObject(WorldObject* ob, const Reference<LoadedBuffer>& loaded_buffer)
{
	ZoneScoped; // Tracy profiler

	// conPrint("GUIClient::loadAudioForObject(), audio_source_url: " + ob->audio_source_url);

	if(BitUtils::isBitSet(ob->changed_flags, WorldObject::AUDIO_SOURCE_URL_CHANGED))
	{
		//conPrint("GUIClient::loadAudioForObject(): AUDIO_SOURCE_URL_CHANGED bit was set, setting state to AudioState_NotLoaded.");
		ob->audio_state = WorldObject::AudioState_NotLoaded;
		BitUtils::zeroBit(ob->changed_flags, WorldObject::AUDIO_SOURCE_URL_CHANGED);
	}

	try
	{
		if(ob->audio_source_url.empty())
		{
			// Remove any existing audio source
			if(ob->audio_source.nonNull())
				audio_engine.removeSource(ob->audio_source);
			ob->audio_source = NULL;
			//ob->loaded_audio_source_url = ob->audio_source_url;
		}
		else
		{
			if(ob->audio_state == WorldObject::AudioState_NotLoaded || ob->audio_state == WorldObject::AudioState_Loading)
			{
				//if(ob->loaded_audio_source_url == ob->audio_source_url) // If the audio file is already loaded, (e.g. ob->loaded_audio_source_url == ob->audio_source_url), then do nothing.
				//	return;
			
				// If the object is further than MAX_AUDIO_DIST from the camera, don't load the audio.
				const float dist = cam_controller.getPosition().toVec4fVector().getDist(ob->pos.toVec4fVector());
				if(dist > maxAudioDistForSourceVolFactor(ob->audio_volume))
					return;

				// Remove any existing audio source
				if(ob->audio_source.nonNull())
				{
					audio_engine.removeSource(ob->audio_source);
					ob->audio_source = NULL;
				}

				ob->audio_state = WorldObject::AudioState_Loading;


				Reference<LoadedBufferAudioDataSource> data_source;
#if EMSCRIPTEN
				// conPrint("GUIClient::loadAudioForObject(), loaded_buffer.nonNUll(): " + toString(loaded_buffer.nonNull()));
				if(!loaded_buffer)
					return;
				data_source = new LoadedBufferAudioDataSource();
				data_source->loaded_buffer = loaded_buffer;
				loaded_buffer->considerMemUsed();
#else
				if(!resource_manager->isFileForURLPresent(ob->audio_source_url))
					return;
#endif

				{
					//if(!isAudioProcessed(ob->audio_source_url)) // If we are not already loading the audio:

					if(hasExtension(ob->audio_source_url, "mp3"))
					{
						// Make a new audio source
						glare::AudioEngine::AddSourceFromStreamingSoundFileParams params;
						params.sound_file_path = resource_manager->pathForURL(ob->audio_source_url);
						params.sound_data_source = data_source;
						params.source_volume = ob->audio_volume;
						params.global_time = this->world_state->getCurrentGlobalTime();
						params.looping =  BitUtils::isBitSet(ob->flags, WorldObject::AUDIO_LOOP);
						params.paused = !BitUtils::isBitSet(ob->flags, WorldObject::AUDIO_AUTOPLAY);

						if(!params.sound_data_source && audio_engine.needNewStreamerForPath(params.sound_file_path, params.paused))
						{
							// New streams using an mp3 streaming from disk can block while creating MemMappedFile, so do in a task
							const AudioProcessingKey key(ob->audio_source_url, /*mem_map_file=*/true);
							const LoadItemQueueKey queue_key(ob->audio_source_url, LoadItemQueueKey::Type_Audio, /*mem_map_file=*/true);
							const bool just_inserted = checkAddAudioToProcessingSet(key); // Mark audio as being processed so another LoadAudioTask doesn't try and process it also.
							if(just_inserted)
							{
								// conPrint("Launching LoadAudioTask");
								// Do the audio file loading in a different thread
								Reference<LoadAudioTask> load_audio_task = new LoadAudioTask();

								load_audio_task->mem_map_file = true;
								load_audio_task->audio_url = ob->audio_source_url;
								load_audio_task->audio_path = resource_manager->pathForURL(ob->audio_source_url);
								load_audio_task->result_msg_queue = &this->msg_queue;

								load_item_queue.enqueueItem(queue_key, *ob, load_audio_task, /*task max dist=*/maxAudioDistForSourceVolFactor(ob->audio_volume));
							}
							else
							{
								load_item_queue.checkUpdateItemPosition(queue_key, *ob);
							}
							loading_audio_URL_to_world_ob_UID_map[key].insert(ob->uid);
						}
						else
						{
							glare::AudioSourceRef source = audio_engine.addSourceFromStreamingSoundFile(params, ob->pos.toVec4fPoint());

							Lock lock(world_state->mutex);
							const Parcel* parcel = world_state->getParcelPointIsIn(ob->pos);
							source->userdata_1 = parcel ? parcel->id.value() : ParcelID::invalidParcelID().value(); // Save the ID of the parcel the object is in, in userdata_1 field of the audio source.

							ob->audio_source = source;
							ob->audio_state = WorldObject::AudioState_Loaded;

							//---------------- Mute audio sources outside the parcel we are in, if required ----------------
							// Find out which parcel we are in, if any.
							ParcelID in_parcel_id = ParcelID::invalidParcelID(); // Which parcel camera is in
							bool mute_outside_audio = false; // Does the parcel the camera is in have 'mute outside audio' set?
							const Parcel* cam_parcel = world_state->getParcelPointIsIn(this->cam_controller.getFirstPersonPosition());
							if(cam_parcel)
							{
								in_parcel_id = cam_parcel->id;
								if(BitUtils::isBitSet(cam_parcel->flags, Parcel::MUTE_OUTSIDE_AUDIO_FLAG))
									mute_outside_audio = true;
							}

							if(mute_outside_audio && // If we are in a parcel, which has the mute-outside-audio option enabled:
								(source->userdata_1 != in_parcel_id.value())) // And the source is in another parcel (or not in any parcel):
							{
								source->setMuteVolumeFactorImmediately(0.f); // Mute it (set mute volume factor)
								audio_engine.sourceVolumeUpdated(*source); // Tell audio engine to mute it.
							}
							//----------------------------------------------------------------------------------------------
						}
					}
					else // else loading a non-streaming source, such as a WAV file.
					{
						const AudioProcessingKey key(ob->audio_source_url, /*mem_map_file=*/false);
						const LoadItemQueueKey queue_key(ob->audio_source_url, LoadItemQueueKey::Type_Audio, /*mem_map_file=*/false);
						const bool just_inserted = checkAddAudioToProcessingSet(key); // Mark audio as being processed so another LoadAudioTask doesn't try and process it also.
						if(just_inserted)
						{
							// conPrint("Launching LoadAudioTask");
							// Do the audio file loading in a different thread
							Reference<LoadAudioTask> load_audio_task = new LoadAudioTask();

							load_audio_task->mem_map_file = false;
							load_audio_task->audio_url = ob->audio_source_url;
							load_audio_task->audio_path = resource_manager->pathForURL(ob->audio_source_url);
							load_audio_task->result_msg_queue = &this->msg_queue;
							load_audio_task->loaded_buffer = loaded_buffer;

							load_item_queue.enqueueItem(queue_key, *ob, load_audio_task, /*task max dist=*/maxAudioDistForSourceVolFactor(ob->audio_volume));
						}
						else
						{
							load_item_queue.checkUpdateItemPosition(queue_key, *ob);
						}
						loading_audio_URL_to_world_ob_UID_map[key].insert(ob->uid);
					}

					//ob->loaded_audio_source_url = ob->audio_source_url;
				}
			}
		}
	}
	catch(glare::Exception& e)
	{
		print("Error while loading audio for object with UID " + ob->uid.toString() + ", audio_source_url='" + toStdString(ob->audio_source_url) + "': " + e.what());
		ob->audio_state = WorldObject::AudioState_ErrorWhileLoading; // Go to the error state, so we don't try and keep loading this audio.
	}
}


//void GUIClient::updateInstancedCopiesOfObject(WorldObject* ob)
//{
//	for(size_t z=0; z<ob->instances.size(); ++z)
//	{
//		InstanceInfo* instance = &ob->instances[z];
//
//		instance->angle = ob->angle;
//		instance->pos = ob->pos;
//		instance->scale = ob->scale;
//
//		// TODO: update physics ob?
//		//if(instance->physics_object.nonNull())
//		//{
//		//	//TEMP physics_world->updateObjectTransformData(*instance->physics_object);
//		//}
//	}
//}


void GUIClient::logMessage(const std::string& msg) // Append to LogWindow log display
{
	//if(this->log_window && !running_destructor)
	//	this->log_window->appendLine(msg);
	if(ui_interface)
		ui_interface->logMessage(msg);
}


void GUIClient::logAndConPrintMessage(const std::string& msg) // Print to stdout and append to LogWindow log display
{
	conPrint(msg);
	//if(this->log_window && !running_destructor)
	//	this->log_window->appendLine(msg);
	if(ui_interface)
		ui_interface->logMessage(msg);
}


void GUIClient::print(const std::string& s) // Print a message and a newline character.
{
	logMessage(s);
}


void GUIClient::printStr(const std::string& s) // Print a message without a newline character.
{
	logMessage(s);
}


// Update object placement beam - a beam that goes from the object to what's below it.
// Also updates axis arrows and rotation arc handles.
// Also updates preview AABB for decal objects.
void GUIClient::updateSelectedObjectPlacementBeamAndGizmos()
{
	// NOTE: don't require a non-null opengl_engine_ob here - splat objects don't have one (they are drawn by
	// GaussianSplatRenderer), but they still need the placement beam and the transform gizmo.  Use the world object's own
	// transform and object-space AABB instead of the GL object's.
	const WorldObjectRef selected_ob = getSingleSelectedOb(); // The placement beam is only shown for a single selected object.
	if(selected_ob)
	{
		//-------------------- Update object placement beam - a beam that goes from the object to what's below it. -----------------------
		const Matrix4f to_world = obToWorldMatrix(*selected_ob);

		const js::AABBox new_aabb_ws = selected_ob->getAABBOS().transformedAABBFast(to_world);

		// We need to determine where to trace down from.
		// To find this point, first trace up *just* against the selected object.
		// NOTE: With introduction of Jolt, we don't have just tracing against a single object, trace against world for now.
		RayTraceResult trace_results;
		Vec4f start_trace_pos = new_aabb_ws.centroid();
		start_trace_pos[2] = new_aabb_ws.min_[2] - 0.001f;
		//this->selected_ob->physics_object->traceRay(Ray(start_trace_pos, Vec4f(0, 0, 1, 0), 0.f, 1.0e5f), trace_results);
		this->physics_world->traceRay(start_trace_pos, Vec4f(0, 0, 1, 0), /*max_t=*/1.0e3f, /*ignore body id=*/JPH::BodyID(), trace_results);
		const float up_beam_len = trace_results.hit_object ? trace_results.hit_t : new_aabb_ws.axisLength(2) * 0.5f;

		// Now Trace ray downwards.  Start from just below where we got to in upwards trace.
		const Vec4f down_beam_startpos = start_trace_pos + Vec4f(0, 0, 1, 0) * (up_beam_len - 0.001f);
		this->physics_world->traceRay(down_beam_startpos, Vec4f(0, 0, -1, 0), /*max_t=*/1.0e3f, /*ignore body id=*/JPH::BodyID(), trace_results);
		const float down_beam_len = trace_results.hit_object ? trace_results.hit_t : 1000.0f;
		const Vec4f lower_hit_normal = trace_results.hit_object ? normalise(trace_results.hit_normal_ws) : Vec4f(0, 0, 1, 0);

		const Vec4f down_beam_hitpos = down_beam_startpos + Vec4f(0, 0, -1, 0) * down_beam_len;

		Matrix4f scale_matrix = Matrix4f::scaleMatrix(/*radius=*/0.05f, /*radius=*/0.05f, down_beam_len);
		Matrix4f ob_to_world = Matrix4f::translationMatrix(down_beam_hitpos) * scale_matrix;
		ob_placement_beam->ob_to_world_matrix = ob_to_world;
		if(opengl_engine->isObjectAdded(ob_placement_beam))
			opengl_engine->updateObjectTransformData(*ob_placement_beam);

		// Place hit marker
		const Matrix4f marker_scale_matrix = Matrix4f::scaleMatrix(0.2f, 0.2f, 0.01f);
		const Matrix4f orientation = Matrix4f::constructFromVectorStatic(lower_hit_normal);
		ob_placement_marker->ob_to_world_matrix = Matrix4f::translationMatrix(down_beam_hitpos) *
			orientation * marker_scale_matrix;
		if(opengl_engine->isObjectAdded(ob_placement_marker))
			opengl_engine->updateObjectTransformData(*ob_placement_marker);
	}

	//----------------------- Update x, y, z axis arrows and rotation arcs, at the selection pivot. -----------------------
	if(transform_gizmo && selected_obs.nonEmpty())
		transform_gizmo->update(getSelectionPivotWS());

	// Update decal edit boxes
	for(auto it = selected_obs.begin(); it != selected_obs.end(); ++it)
	{
		WorldObject* ob = it->ptr();
		if(ob->edit_aabb)
		{
			ob->edit_aabb->ob_to_world_matrix = obToWorldMatrix(*ob) * Matrix4f::translationMatrix(-DECAL_EDGE_AABB_WIDTH, -DECAL_EDGE_AABB_WIDTH, -DECAL_EDGE_AABB_WIDTH);
			opengl_engine->updateObjectTransformData(*ob->edit_aabb);
		}
	}
}



bool GUIClient::objectIsInParcelForWhichLoggedInUserHasWritePerms(const WorldObject& ob) const
{
	assert(this->logged_in_user_id.valid());

	const Vec4f ob_pos = ob.pos.toVec4fPoint();

	Lock lock(world_state->mutex);
	for(auto& it : world_state->parcels)
	{
		const Parcel* parcel = it.second.ptr();
		if(parcel->pointInParcel(ob_pos) && parcel->userHasWritePerms(this->logged_in_user_id))
			return true;
	}

	return false;
}


bool GUIClient::objectModificationAllowed(const WorldObject& ob)
{
	if(!this->logged_in_user_id.valid())
	{
		return false;
	}
	else
	{
		return (this->logged_in_user_id == ob.creator_id) || // If the logged in user created the object,
			isGodUser(this->logged_in_user_id) || // Or the user is the 'god' (superadmin) user,
			(this->connected_world_details.owner_id == this->logged_in_user_id) || // If this is the world of the user:
			objectIsInParcelForWhichLoggedInUserHasWritePerms(ob);
	}
}


bool GUIClient::connectedToUsersWorldOrGodUser()
{
	if(!this->logged_in_user_id.valid())
	{
		return false;
	}
	else
	{
		return isGodUser(this->logged_in_user_id) || // The logged in user is the 'god' (superadmin) user,
			(this->connected_world_details.owner_id == this->logged_in_user_id); // or if this is the world of the user:
	}
}


bool GUIClient::isSceneFullyLoaded()
{
	// Number of outstanding model/texture load or build tasks.  Same expression used by the screenshot code in MainWindow.
	const size_t num_model_and_tex_tasks = load_item_queue.size() + model_and_texture_loader_task_manager.getNumUnfinishedTasks() + model_loaded_messages_to_process.size();

	// Loaded models and textures that haven't finished being uploaded to the GPU yet: items waiting to be uploaded, and uploads in progress.
	const size_t num_uploads_pending = texture_loaded_messages_to_process.size() + async_texture_loaded_messages_to_process.size() +
		pbo_async_tex_loader.numUploadingTextures() + async_geom_loader.numUploadingGeometry() +
		(opengl_upload_thread ? (size_t)opengl_upload_thread->getNumNewResourceUploadsPending() : 0) +
		(tex_loading_progress.loadingInProgress() ? 1 : 0) + (cur_loading_mesh_data.nonNull() ? 1 : 0);

	return
		(num_model_and_tex_tasks == 0) &&
		(num_uploads_pending == 0) &&
		(num_non_net_resources_downloading == 0) &&
		(num_net_resources_downloading == 0) &&
		(terrain_system.nonNull() && terrain_system->isTerrainFullyBuilt());
}


// The non-zero terms of isSceneFullyLoaded(), for working out what loading is waiting on.
std::string GUIClient::getSceneLoadingStatus()
{
	std::string s;
	auto addIfNonZero = [&](const char* name, size_t n) { if(n != 0) s += std::string(s.empty() ? "" : ", ") + name + ": " + toString(n); };

	addIfNonZero("load_item_queue",                         load_item_queue.size());
	addIfNonZero("loader tasks unfinished",                 model_and_texture_loader_task_manager.getNumUnfinishedTasks());
	addIfNonZero("model_loaded_messages_to_process",        model_loaded_messages_to_process.size());
	addIfNonZero("texture_loaded_messages_to_process",      texture_loaded_messages_to_process.size());
	addIfNonZero("async_texture_loaded_messages_to_process", async_texture_loaded_messages_to_process.size());
	addIfNonZero("PBO texture uploads",                     pbo_async_tex_loader.numUploadingTextures());
	addIfNonZero("async geometry uploads",                  async_geom_loader.numUploadingGeometry());
	addIfNonZero("new resource uploads pending",            opengl_upload_thread ? (size_t)opengl_upload_thread->getNumNewResourceUploadsPending() : 0);
	addIfNonZero("upload thread queue (all)",               opengl_upload_thread ? opengl_upload_thread->getMessageQueue().size() : 0);
	addIfNonZero("chunked texture upload in progress",      tex_loading_progress.loadingInProgress() ? 1 : 0);
	addIfNonZero("chunked mesh upload in progress",         cur_loading_mesh_data.nonNull() ? 1 : 0);
	addIfNonZero("non-net resources downloading",           (size_t)num_non_net_resources_downloading.getVal());
	addIfNonZero("net resources downloading",               (size_t)num_net_resources_downloading.getVal());
	addIfNonZero("terrain not fully built",                 (terrain_system.nonNull() && terrain_system->isTerrainFullyBuilt()) ? 0 : 1);
	return s.empty() ? "loaded" : s;
}


// Counts the objects that build scripts created this session, and that are in load proximity but aren't showing their model yet: they
// have no OpenGL object (or splat cloud), or are still showing a placeholder.  Only object types whose models load asynchronously are
// counted.
// An object can be waiting for its model without isSceneFullyLoaded() showing it, for example while the server is still generating the
// optimised mesh it needs.  Only objects built by scripts are counted, so that an object elsewhere whose model can't be loaded doesn't
// hold up every MCP render.
size_t GUIClient::numBuiltObjectsInProximityWithoutModel()
{
	if(world_state.isNull())
		return 0;

	std::vector<UID> built_uids;
	create_object_tracker->getBuiltObjectUIDs(built_uids);

	WorldStateLock lock(world_state->mutex);

	size_t num = 0;
	for(size_t i=0; i<built_uids.size(); ++i)
	{
		auto res = world_state->objects.find(built_uids[i]);
		if(res != world_state->objects.end()) // The object may have been deleted since.
		{
			const WorldObject* ob = res.getValue().ptr();
			if(ob->in_proximity)
			{
				if(ob->object_type == WorldObject::ObjectType_Generic || ob->object_type == WorldObject::ObjectType_GearItem)
				{
					if(!ob->model_url.empty() && (ob->opengl_engine_ob.isNull() || ob->using_placeholder_model))
						num++;
				}
				else if(ob->object_type == WorldObject::ObjectType_VoxelGroup)
				{
					if(ob->opengl_engine_ob.isNull() || ob->using_placeholder_model)
						num++;
				}
				else if(ob->object_type == WorldObject::ObjectType_Splat)
				{
					if(!ob->model_url.empty() && (ob->splat_handle == GaussianSplatRenderer::invalid_handle))
						num++;
				}
				// Other object types build their graphics as soon as they are loaded.
			}
		}
	}
	return num;
}


// Similar to objectModificationAllowed() above, but also shows error notifications if modification is not allowed
bool GUIClient::objectModificationAllowedWithMsg(const WorldObject& ob, const std::string& action)
{
	bool allow_modification = true;
	if(!this->logged_in_user_id.valid())
	{
		allow_modification = false;

		// Display an error message if we have not already done so since selecting this object.
		if(!shown_object_modification_error_msg)
		{
			showErrorNotification("You must be logged in to " + action + " an object.");
			shown_object_modification_error_msg = true;
		}
	}
	else
	{
		const bool logged_in_user_can_modify = (this->logged_in_user_id == ob.creator_id) || // If the logged in user created the object
			isGodUser(this->logged_in_user_id) || // Or the user is the 'god' (superadmin) user,
			(this->connected_world_details.owner_id == this->logged_in_user_id) || // If this is the world of the user:
			objectIsInParcelForWhichLoggedInUserHasWritePerms(ob); // Can modify objects owned by other people if they are in parcels you have write permissions for.
		
		if(!logged_in_user_can_modify)
		{
			allow_modification = false;

			// Display an error message if we have not already done so since selecting this object.
			if(!shown_object_modification_error_msg)
			{
				showErrorNotification("You must be the owner of this object to " + action + " it.  This object is owned by '" + ob.creator_name + "'.");
				shown_object_modification_error_msg = true;
			}
		}
	}
	return allow_modification;
}


// ObLoadingCallbacks interface callback function:
// NOTE: not currently called.
//void GUIClient::loadObject(WorldObjectRef ob)
//{
//	loadModelForObject(ob.ptr());
//
//	loadAudioForObject(ob.ptr());
//}


// ObLoadingCallbacks interface callback function:
void GUIClient::unloadObject(WorldObjectRef ob)
{
	//conPrint("unloadObject");
	removeAndDeleteGLAndPhysicsObjectsForOb(*ob);

	// TODO: Winter scripts for unloaded objects are still evaluated every frame, as the object stays in obs_with_scripts.
	// Could erase it from obs_with_scripts here, and re-insert it in loadScriptForObject() if ob->script_evaluator is non-null (keeps the compiled script, so no recompile on reload).

	if(ob->audio_source.nonNull())
	{
		audio_engine.removeSource(ob->audio_source);
		ob->audio_source = NULL;
		ob->audio_state = WorldObject::AudioState_NotLoaded;
	}
}


// ObLoadingCallbacks interface callback function:
void GUIClient::newCellInProximity(const Vec3<int>& cell_coords)
{
	if(this->client_thread.nonNull())
	{
		// Make QueryObjects packet and enqueue to send to server
		MessageUtils::initPacket(scratch_packet, Protocol::QueryObjects);
		writeToStream<double>(this->cam_controller.getPosition(), scratch_packet); // Send camera position
		scratch_packet.writeUInt32(1); // Num cells to query
		scratch_packet.writeInt32(cell_coords.x);
		scratch_packet.writeInt32(cell_coords.y);
		scratch_packet.writeInt32(cell_coords.z);

		enqueueMessageToSend(*this->client_thread, scratch_packet);
	}
}


void GUIClient::tryToMoveSelectedObjects(const Vec4f& translation)
{
	if(selected_obs.empty())
		return;

	Lock lock(world_state->mutex);

	// Work out the new position of each selected object, constrained so that it stays inside the parcel it is currently in.
	js::Vector<EdgeMarker, 16> edge_markers;
	std::vector<Vec3d> new_ob_positions;
	new_ob_positions.reserve(selected_obs.size());
	bool any_constrained = false;
	bool shown_perms_error = false;
	for(auto it = selected_obs.begin(); it != selected_obs.end(); ++it)
	{
		WorldObject* ob = it->ptr();

		// NOTE: opengl_ob is null for splat objects, which are drawn by GaussianSplatRenderer rather than as a GLObject, so use
		// the world object's own transform and object-space AABB rather than the GL object's, and don't bail out when it's null.
		Matrix4f tentative_new_to_world = obToWorldMatrix(*ob);
		tentative_new_to_world.setColumn(3, ob->pos.toVec4fPoint() + translation);

		const js::AABBox tentative_new_aabb_ws = ob->getAABBOS().transformedAABBFast(tentative_new_to_world);

		// Check parcel permissions for this object
		bool ob_pos_in_parcel;
		const bool have_creation_perms = haveObjectWritePermissions(*ob, tentative_new_aabb_ws, ob_pos_in_parcel);
		if(!have_creation_perms && !shown_perms_error)
		{
			if(ob_pos_in_parcel)
				showErrorNotification("You do not have write permissions, and are not an admin for this parcel.");
			else
				showErrorNotification("You can only move objects in a parcel that you have write permissions for.");
			shown_perms_error = true;
		}

		js::Vector<EdgeMarker, 16> ob_edge_markers;
		Vec3d new_ob_pos;
		const bool new_transform_valid = clampObjectPositionToParcelForNewTransform(*ob,
			ob->pos, // old ob pos
			tentative_new_to_world, // tentative new transfrom
			ob_edge_markers, // edge markers out.
			new_ob_pos // new_ob_pos_out
		);
		if(!new_transform_valid)
		{
			showErrorNotification("New object position is not valid - You can only move objects in a parcel that you have write permissions for.");
			return;
		}

		if(!ob_edge_markers.empty()) // Edge markers are added iff the position was constrained.
			any_constrained = true;
		for(size_t i=0; i<ob_edge_markers.size(); ++i)
			edge_markers.push_back(ob_edge_markers[i]);

		new_ob_positions.push_back(new_ob_pos);
	}

	{
		//----------- Display any edge markers -----------
		// Add new edge markers if needed
		while(ob_denied_move_markers.size() < edge_markers.size())
		{
			GLObjectRef new_marker = opengl_engine->allocateObject();
			new_marker->mesh_data = this->ob_denied_move_marker->mesh_data; // copy mesh ref from prototype gl ob.
			new_marker->materials = this->ob_denied_move_marker->materials; // copy materials
			new_marker->ob_to_world_matrix = Matrix4f::identity();
			ob_denied_move_markers.push_back(new_marker);

			opengl_engine->addObject(new_marker);
		}

		// Remove any surplus edge markers
		while(ob_denied_move_markers.size() > edge_markers.size())
		{
			opengl_engine->removeObject(ob_denied_move_markers.back());
			ob_denied_move_markers.pop_back();
		}

		assert(ob_denied_move_markers.size() == edge_markers.size());

		// Set edge marker gl object transforms
		for(size_t i=0; i<ob_denied_move_markers.size(); ++i)
		{
			const float use_scale = myMax(0.5f, edge_markers[i].scale * 1.4f);
			const Matrix4f marker_scale_matrix = Matrix4f::scaleMatrix(use_scale, use_scale, 0.01f);
			const Matrix4f orientation = Matrix4f::constructFromVectorStatic(edge_markers[i].normal);

			ob_denied_move_markers[i]->ob_to_world_matrix = Matrix4f::translationMatrix(edge_markers[i].pos) * 
				orientation * marker_scale_matrix;

			opengl_engine->updateObjectTransformData(*ob_denied_move_markers[i]);
		}
		//----------- End display edge markers -----------
	}

	// If several objects are selected, and any of them were constrained, they would move by different amounts, changing their arrangement, so don't move any of them.
	if((selected_obs.size() > 1) && any_constrained)
		return;

	size_t i = 0;
	for(auto it = selected_obs.begin(); it != selected_obs.end(); ++it)
	{
		WorldObjectRef ob = *it;
		const Vec3d old_ob_pos = ob->pos;
		doMoveObject(ob, new_ob_positions[i], ob->getAABBOS());

		if(selected_obs.size() == 1)
			this->selection_point_ws += (new_ob_positions[i] - old_ob_pos).toVec4fVector(); // The single object may have been constrained, so move the selection point by the amount the object actually moved.
		i++;
	}

	if(selected_obs.size() > 1)
		this->selection_point_ws += translation;
}


void GUIClient::doMoveObject(WorldObjectRef ob, const Vec3d& new_ob_pos, const js::AABBox& aabb_os)
{
	doMoveAndRotateObject(ob, new_ob_pos, ob->axis, ob->angle, aabb_os, /*summoning_object=*/false);
}


// Sets object velocity to zero also.
void GUIClient::doMoveAndRotateObject(WorldObjectRef ob, const Vec3d& new_ob_pos, const Vec3f& new_axis, float new_angle, const js::AABBox& aabb_os, bool summoning_object)
{
	// Set world object pos
	ob->setTransformAndHistory(new_ob_pos, new_axis, new_angle);

	ob->transformChanged();

	ob->last_modified_time = TimeStamp::currentTime(); // Gets set on server as well, this is just for updating the local display.

	// Set graphics object pos and update in opengl engine.
	const Matrix4f new_to_world = obToWorldMatrix(*ob);

	if(ob->opengl_engine_ob)
	{
		ob->opengl_engine_ob->ob_to_world_matrix = new_to_world;
		opengl_engine->updateObjectTransformData(*ob->opengl_engine_ob);
	}

	updateSplatObjectTransform(*ob);
	updateParticleEmitterForObject(*ob);

	// Update physics object
	if(ob->physics_object)
	{
		physics_world->setNewObToWorldTransform(*ob->physics_object, new_ob_pos.toVec4fPoint(), Quatf::fromAxisAndAngle(normalise(ob->axis.toVec4fVector()), ob->angle), useScaleForWorldOb(ob->scale).toVec4fVector());

		physics_world->setLinearAndAngularVelToZero(*ob->physics_object);
	}

	// Update in Indigo view
	//ui->indigoView->objectTransformChanged(*ob);

	// Set a timer to call updateObjectEditorObTransformSlot() later. Not calling this every frame avoids stutters with webviews playing back videos interacting with Qt updating spinboxes.
	ui_interface->startObEditorTimerIfNotActive();

	
	if(summoning_object)
	{
		// Send a single SummonObject message to server.
		MessageUtils::initPacket(scratch_packet, Protocol::SummonObject);
		writeToStream(ob->uid, scratch_packet);
		writeToStream(Vec3d(ob->pos), scratch_packet);
		writeToStream(Vec3f(ob->axis), scratch_packet);
		scratch_packet.writeFloat(ob->angle);

		enqueueMessageToSend(*this->client_thread, scratch_packet);
	}
	else
	{
		// Mark as from-local-dirty to send an object transform updated message to the server
		ob->from_local_dirty |= WorldObject::TRANSFORM_DIRTY;
		this->world_state->dirty_from_local_objects.insert(ob);
	}


	if(ob->isDynamic() && !isObjectPhysicsOwnedBySelf(*ob, world_state->getCurrentGlobalTime()) && !isObjectVehicleBeingDrivenByOther(*ob))
	{
		// conPrint("==Taking ownership of physics object in tryToMoveObject()...==");
		takePhysicsOwnershipOfObject(*ob, world_state->getCurrentGlobalTime());
	}

	// Trigger sending update-lightmap update flag message later.
	//ob->flags |= WorldObject::LIGHTMAP_NEEDS_COMPUTING_FLAG;
	//objs_with_lightmap_rebuild_needed.insert(ob);
	//lightmap_flag_timer->start(/*msec=*/2000); 

	// Update audio source position in audio engine.
	if(ob->audio_source.nonNull())
	{
		ob->audio_source->pos = ob->getCentroidWS();
		audio_engine.sourcePositionUpdated(*ob->audio_source);
	}

	if(this->terrain_system.nonNull() && ::hasPrefix(ob->content, "biome:"))
		this->terrain_system->invalidateVegetationMap(ob->getAABBWS());

	if(ob->object_type == WorldObject::ObjectType_Spotlight)
	{
		GLLightRef light = ob->opengl_light;
		if(light.nonNull())
		{
			opengl_engine->setLightPos(light, new_ob_pos.toVec4fPoint());
		}
	}
}


static inline float xyDist2(const Vec4f& a, const Vec4f& b)
{
	Vec4f a_to_b = b - a;
	return _mm_cvtss_f32(_mm_dp_ps(a_to_b.v, a_to_b.v, 0x3F));
}


static inline bool shouldDisplayLODChunk(const Vec3i& chunk_coords, const Vec4f& campos, float dist_threshold2)
{
	const Vec4f chunk_min = Vec4f((float)chunk_coords.x, (float)chunk_coords.y, 0, 0) * chunk_w;

	const Vec4f closest_p_in_chunk = clamp(campos, chunk_min, chunk_min + Vec4f(chunk_w));

	const float dist_to_chunk2 = xyDist2(campos, closest_p_in_chunk);

	return dist_to_chunk2 > dist_threshold2;
}


static inline bool shouldDisplayLODChunk(const Vec4f& ob_centroid, const Vec4f& campos, float dist_threshold2_chunk_coords)
{
	// Convert to point in chunk coords (where each chunk is 1 unit wide)
	const Vec4f pos_cc = ob_centroid * recip_chunk_w; // w coord is garbage
	const Vec4f campos_cc = campos * recip_chunk_w;

	const Vec4f chunk_min_cc = floor(pos_cc);
	const Vec4f chunk_max_cc = chunk_min_cc + Vec4f(1.f);

	const Vec4f closest_p_in_chunk_cc = clamp(campos_cc, chunk_min_cc, chunk_max_cc);
	const float dist_to_chunk2_cc = xyDist2(campos_cc, closest_p_in_chunk_cc);

	return dist_to_chunk2_cc > dist_threshold2_chunk_coords;
}


void GUIClient::checkForLODChanges(Timer& timer_event_timer)
{
	ZoneScoped; // Tracy profiler

	if(world_state.isNull())
		return;
		
	Timer timer;
	{
		WorldStateLock lock(this->world_state->mutex);

		// Make sure server_using_lod_chunks is up-to-date.
		if(!this->world_state->lod_chunks.empty() && LOD_CHUNK_SUPPORT)
			this->server_using_lod_chunks = true;
		const bool use_server_using_lod_chunks = this->server_using_lod_chunks;


		const Vec4f cam_pos = cam_controller.getPosition().toVec4fPoint();
		const float proj_len_viewable_threshold = only_load_most_important_obs ? 0.02f : 0.f; // Objects with a projected length >= this value will be loaded
		const float load_everything_distance2   = only_load_most_important_obs ? Maths::square(60.f) : this->load_distance2; // Load everything <= this distance.
		const float use_lod_chunk_dist_threshold2_chunk_coords = this->lod_chunk_dist_threshold2_chunk_coords; // Copy to local var so it can stay in a register in the loop below.

		glare::FastIterMapValueInfo<UID, WorldObjectRef>* const objects_data = this->world_state->objects.vector.data();
		const size_t objects_size                                            = this->world_state->objects.vector.size();

		// Process just some of the objects each frame, to reduce CPU time and ease pressure on the cache.
		const size_t num_slices = 4;
		const size_t max_num = Maths::roundedUpDivide(objects_size, num_slices);
		const size_t begin_i = myMin(objects_size, this->next_lod_changes_begin_i);
		const size_t end_i   = myMin(objects_size, begin_i + max_num);

		//conPrint("checking slice from " + toString(begin_i) + " to " + toString(end_i));
		size_t num_object_changes = 0;
		size_t i;
		for(i = begin_i; i<end_i; ++i)
		{
			if(i + 16 < end_i)
				_mm_prefetch((const char*)(&objects_data[i + 16].value->centroid_ws), _MM_HINT_T0);

			WorldObject* const ob = objects_data[i].value.ptr();

			const Vec4f centroid = ob->getCentroidWS();

			const float cam_to_ob_d2 = ob->getCentroidWS().getDist2(cam_pos);
			//const float cam_to_ob_d2 = ob->getAABBWS().getClosestPointInAABB(cam_pos).getDist2(cam_pos); // More robust but slower. use?

			const float recip_dist = _mm_cvtss_f32(_mm_rsqrt_ss(_mm_set_ss(cam_to_ob_d2)));
			//assert(epsEqual(recip_dist, 1 / sqrt(cam_to_ob_d2)));
			const float proj_len = ob->getBiasedAABBLength() * recip_dist;

			bool in_proximity = (proj_len > proj_len_viewable_threshold) || (cam_to_ob_d2 <= load_everything_distance2);

			// If this object is in a chunk region, and we are displaying the chunk, then don't show the object.
			if(use_server_using_lod_chunks && shouldDisplayLODChunk(centroid, cam_pos, use_lod_chunk_dist_threshold2_chunk_coords) && !ob->exclude_from_lod_chunk_mesh)
				in_proximity = false;

			assert(ob->exclude_from_lod_chunk_mesh == BitUtils::isBitSet(ob->flags, WorldObject::EXCLUDE_FROM_LOD_CHUNK_MESH));

			bool object_changed = false;
			if(!in_proximity) // If object is out of load distance:
			{
				if(ob->in_proximity) // If an object was in proximity to the camera, and moved out of load distance:
				{
					unloadObject(ob);
					ob->in_proximity = false;
					object_changed = true;
				}
			}
			else // Else if object is within load distance:
			{
				const int lod_level = getObjectLODLevel(*ob, cam_to_ob_d2);

				if((lod_level != ob->current_lod_level)/* || ob->opengl_engine_ob.isNull()*/)
				{
					loadModelForObject(ob, lock);
					ob->current_lod_level = lod_level;
					object_changed = true;
					// conPrint("Changing LOD level for object " + ob->uid.toString() + " to " + toString(lod_level));
				}

				if(!ob->in_proximity) // If an object was out of load distance, and moved within load distance:
				{
					ob->in_proximity = true;
					loadModelForObject(ob, lock);
					ob->current_lod_level = lod_level;
					object_changed = true;
				}
			}

			if(object_changed)
			{
				num_object_changes++;
				const double elapsed = /*timer*/timer_event_timer.elapsed();
				if(elapsed > 0.002f)
				{
					//conPrint("checkForLODChanges(): breaking after " + toString(num_object_changes) + " changes, timer_event_timer: " + doubleToStringNDecimalPlaces(elapsed * 1.0e3, 2) + " ms");
					break;
				}
			}
		}

		this->next_lod_changes_begin_i = i;
		if(this->next_lod_changes_begin_i >= objects_size)
			this->next_lod_changes_begin_i = 0;

		//conPrint("checkForLODChanges took " + timer.elapsedStringMSWIthNSigFigs(4) + ", " + toString(num_object_changes) + " changes, " + toString(world_state->objects.size()) + " obs, begin: " + toString(begin_i) + 
		//	", end i: " + toString(i));

	} // End lock scope
}


void GUIClient::checkForAudioRangeChanges()
{
	ZoneScoped; // Tracy profiler

	if(world_state.isNull())
		return;

	//Timer timer;
	{
		Lock lock(this->world_state->mutex);

		const Vec4f cam_pos = cam_controller.getPosition().toVec4fPoint();

		/*{
			for(auto it = this->world_state->objects.valuesBegin(); it != this->world_state->objects.valuesEnd(); ++it)
			{
				WorldObject* ob = it.getValue().ptr();
				if(!ob->audio_source_url.empty() || ob->audio_source.nonNull())
				{
					runtimeCheck(this->audio_obs.count(ob) > 0);
				}
			}
		}*/

		for(auto it = this->audio_obs.begin(); it != audio_obs.end(); ++it)
		{
			WorldObject* ob = it->ptr();

			const float dist2 = cam_pos.getDist2(ob->pos.toVec4fPoint());
			const float max_audio_dist2 = Maths::square(maxAudioDistForSourceVolFactor(ob->audio_volume)); // MAX_AUDIO_DIST
			
			if(ob->in_audio_proximity && (dist2 > max_audio_dist2)) // If object was in audio proximity, and moved out of it:
			{
				// conPrint("Object moved out of audio range, removing audio object.  ob->audio_source_url: '" + ob->audio_source_url + "'");
				if(ob->audio_source)
					audio_engine.removeSource(ob->audio_source);
				ob->audio_source = NULL;
				ob->audio_state = WorldObject::AudioState_NotLoaded;
				
				ob->in_audio_proximity = false;
			}
			else if(!ob->in_audio_proximity && (dist2 <= max_audio_dist2)) // If object was out of audio proximity, and moved into it:
			{
				if(!ob->audio_source_url.empty())
				{
					// conPrint("Object moved in to audio range, loading audio object.  ob->audio_source_url: '" + ob->audio_source_url + "'");
					loadAudioForObject(ob, /*loaded buffer=*/nullptr);

					// Trigger downloading of resources, now we are in audio range, since audio resource won't have been downloaded before when out of range.
					// TODO: process audio resource only?
					startDownloadingResourcesForObject(ob, ob->current_lod_level);
				}
				
				ob->in_audio_proximity = true;
			}
		}
	} // End lock scope
	//conPrint("checkForAudioRangeChanges took " + timer.elapsedStringMSWIthNSigFigs(4) + " (" + toString(audio_obs.size()) + " audio obs)");
}


struct CloserToCamComparator
{
	CloserToCamComparator(const Vec4f& campos_) : campos(campos_) {}

	bool operator () (const Vec4f& a, const Vec4f& b)
	{
		return a.getDist2(campos) < b.getDist2(campos);
	}

	Vec4f campos;
};



void GUIClient::handleUploadedMeshData(const URLString& lod_model_url, int loaded_model_lod_level, PhysicsObject::ShapeType physics_shape_type, OpenGLMeshRenderDataRef mesh_data, PhysicsShape& physics_shape, 
	int voxel_subsample_factor)
{
	// conPrint("handleUploadedMeshData(): lod_model_url: " + lod_model_url);
	ZoneScoped; // Tracy profiler

	// Now that this model is loaded, remove from models_processing set.
	// If the model is unloaded, then this will allow it to be reprocessed and reloaded.
	ModelProcessingKey key(lod_model_url, physics_shape_type);
	models_processing.erase(key);


	// Add meshes to mesh manager
	Reference<MeshData> the_mesh_data					= mesh_manager.insertMesh(lod_model_url, mesh_data);
	Reference<PhysicsShapeData> physics_shape_data		= mesh_manager.insertPhysicsShape(MeshManagerPhysicsShapeKey(lod_model_url, physics_shape_type), physics_shape);

	the_mesh_data->voxel_subsample_factor = voxel_subsample_factor;


	// Data is uploaded - assign the loaded model for any objects using waiting for this model:
	WorldStateLock lock(this->world_state->mutex);

	const ModelProcessingKey model_loading_key(lod_model_url, physics_shape_type);
	auto res = this->loading_model_URL_to_world_ob_UID_map.find(model_loading_key);
	if(res != this->loading_model_URL_to_world_ob_UID_map.end())
	{
		std::set<UID>& waiting_obs = res->second;
		for(auto it = waiting_obs.begin(); it != waiting_obs.end(); ++it)
		{
			const UID waiting_uid = *it;

			auto res2 = this->world_state->objects.find(waiting_uid);
			if(res2 != this->world_state->objects.end())
			{
				WorldObject* ob = res2.getValue().ptr();

				//ob->aabb_os = mesh_data->aabb_os;

				if(ob->in_proximity)
				{
					const int ob_lod_level = getObjectLODLevel(*ob, cam_controller.getPosition());
					const int ob_model_lod_level = myClamp(ob_lod_level, ob->minModelLODLevel(), ob->max_model_lod_level);

					// loaded_model_lod_level may be -1 just because the model URL had no _lodN suffix, in which case the model is at the minimum LOD level for this object.
					const int loaded_level = myMax(loaded_model_lod_level, ob->minModelLODLevel());

					const PhysicsObject::ShapeType wanted_ob_shape_type = this->getShapeTypeWantedForOb(*ob);

					// Check the object wants this particular LOD level model right now:
					if((ob_model_lod_level == loaded_level) && (wanted_ob_shape_type == physics_shape_type))
					{
						try
						{
							if(!isFinite(ob->angle) || !ob->axis.isFinite())
								throw glare::Exception("Invalid angle or axis");

							loadPresentObjectGraphicsAndPhysicsModels(ob, the_mesh_data, physics_shape_data, ob_lod_level, ob_model_lod_level, voxel_subsample_factor, lock);
						}
						catch(glare::Exception& e)
						{
							print("Error while loading model: " + e.what());
						}
					}
				}
			}
		}

		loading_model_URL_to_world_ob_UID_map.erase(res); // Now that this model has been downloaded, remove from map
	}

	// Assign the loaded model to any avatars waiting for this model:
	auto waiting_av_res = this->loading_model_URL_to_avatar_UID_map.find(lod_model_url);
	if(waiting_av_res != this->loading_model_URL_to_avatar_UID_map.end())
	{
		const std::set<UID>& waiting_avatars = waiting_av_res->second;
		for(auto it = waiting_avatars.begin(); it != waiting_avatars.end(); ++it)
		{
			const UID waiting_uid = *it;

			auto res2 = this->world_state->avatars.find(waiting_uid);
			if(res2 != this->world_state->avatars.end())
			{
				Avatar* av = res2->second.ptr();
						
				if(cam_controller.thirdPersonEnabled() || !av->our_avatar) // Don't load graphics for our avatar if first person perspective
				{
					const int av_lod_level = av->getLODLevel(cam_controller.getPosition());
					Avatar::GetLODModelURLOptions options(this->server_has_optimised_meshes, this->server_opt_mesh_version);

					// Check the avatar wants this particular LOD level model right now:
					// If we are using the default avatar, make sure this check doesn't fail due to getLODModelURLForLevel() appending "_optX" suffix.
					{
						const URLString current_desired_model_LOD_URL = av->getLODModelURLForLevel(av->avatar_settings.model_url, av_lod_level, options);
						if((current_desired_model_LOD_URL == lod_model_url) || ((av->avatar_settings.model_url == DEFAULT_AVATAR_MODEL_URL) && hasPrefix(lod_model_url, DEFAULT_AVATAR_MODEL_URL)))
						{
							try
							{
								loadPresentAvatarModel(av, av_lod_level, the_mesh_data);
							}
							catch(glare::Exception& e)
							{
								print("Error while loading avatar model: " + e.what());
							}
						}
					}

					// Assign to any loading gear items
					for(size_t i=0; i<myMin(av->equipped_gear.items.size(), av->graphics.equipped_gear_graphics.size()); ++i)
					{
						const GearItem* item = av->equipped_gear.items[i].ptr();
						const URLString current_desired_model_LOD_URL = av->getLODModelURLForLevel(item->model_url, av_lod_level, options);
						if(current_desired_model_LOD_URL == lod_model_url)
						{
							try
							{
								loadPresentGearModel(item, &av->graphics.equipped_gear_graphics[i], av, av_lod_level, the_mesh_data);
							}
							catch(glare::Exception& e)
							{
								print("Error while loading gear model: " + e.what());
							}
						}
					}
				}
			}
		}

		loading_model_URL_to_avatar_UID_map.erase(waiting_av_res);
	}

	// Assign to any LOD chunks using this model
	if(hasPrefix(lod_model_url, "chunk_")) // Bit of a hack to distinguish chunk mesh URLs.  Could do this by passing around a 'bool loading_chunk' instead.
		handleLODChunkMeshLoaded(lod_model_url, the_mesh_data, lock);
}


void GUIClient::updateSplatObjectTransform(WorldObject& ob)
{
	updateSplatObjectTransform(ob, ob.pos.toVec4fPoint(), Quatf::fromAxisAndAngle(normalise(ob.axis), ob.angle));
}


void GUIClient::updateSplatObjectTransform(WorldObject& ob, const Vec4f& pos_ws, const Quatf& rot_ws)
{
	if(ob.splat_handle != GaussianSplatRenderer::invalid_handle)
	{
		// The renderer supports uniform scale only, so use the mean of the object scale components.
		const Vec3f use_scale = useScaleForWorldOb(ob.scale);
		const float uniform_scale = (use_scale.x + use_scale.y + use_scale.z) * (1 / 3.0f);

		opengl_engine->getSplatRenderer().updateObjectTransform(ob.splat_handle, pos_ws, rot_ws, uniform_scale);
	}
}


Reference<OpenGLTexture> GUIClient::getOrStartLoadingParticleTexture(const URLString& texture_url, const Vec3d& pos, const UID& ob_uid)
{
	if(!isValidImageTextureURL(texture_url))
		return nullptr;

	const Vec4f pos_ws = pos.toVec4fPoint();
	const float aabb_ws_longest_len = 1.f; // The size of a particle cloud isn't known here, so load it with the priority of a 1 m object.

	ResourceRef resource = resource_manager->getExistingResourceForURL(texture_url);
	if(resource.nonNull() && (resource->getState() == Resource::State_Present)) // If the texture is present on disk:
	{
		const OpenGLTextureKey local_abs_tex_path(resource_manager->getLocalAbsPathForResource(*resource));

		Reference<OpenGLTexture> texture = opengl_engine->getTextureIfLoaded(local_abs_tex_path);
		if(texture.nonNull())
			return texture;

		if(ob_uid.valid())
			this->loading_texture_URL_to_world_ob_UID_map[texture_url].insert(ob_uid); // So that handleUploadedTexture() gives the object's emitter the texture once it has loaded.

		startLoadingTextureForLocalPath(local_abs_tex_path, resource, pos_ws, aabb_ws_longest_len, /*max task dist=*/std::numeric_limits<float>::infinity(), /*importance factor=*/1.f, TextureParams());
	}
	else
	{
		DownloadingResourceInfo info;
		info.pos = pos;
		info.size_factor = LoadItemQueueItem::sizeFactorForAABBWS(aabb_ws_longest_len, /*importance_factor=*/1.f);
		if(ob_uid.valid())
		{
			info.using_objects.using_object_uids.push_back(ob_uid);
			this->loading_texture_URL_to_world_ob_UID_map[texture_url].insert(ob_uid); // As above.
		}
		else
			info.used_by_other = true;

		startDownloadingResource(texture_url, pos_ws, aabb_ws_longest_len, info); // Once downloaded, the texture is loaded, as it is needed.
	}

	return nullptr;
}


// For particle emitter objects, the emitter is at the object's position, and the velocity is in object space, so it turns with the object.
// The acceleration from gravity and buoyancy stays vertical in world space.
static ParticleEmitterSettings makeObjectEmitterSettings(const ParticleParams& params, const Vec3d& pos, const Quatf& rot, const Reference<OpenGLTexture>& texture)
{
	ParticleEmitterSettings settings = LuaScriptParticles::makeEmitterSettings(params, pos, /*burst=*/false);
	settings.initial_vel_ws = rot.rotateVector(settings.initial_vel_ws);
	settings.texture = texture;
	return settings;
}


void GUIClient::addParticleEmitterForObject(WorldObject& ob)
{
	assert(ob.particle_emitter.isNull());
	if(ob.particle_params.isNull())
		return;

	const ParticleParams& params = ob.particle_params->params;
	const Reference<OpenGLTexture> texture = getOrStartLoadingParticleTexture(params.texture_url, ob.pos, ob.uid);
	ob.particle_emitter = opengl_engine->getParticleRenderer().addEmitter(makeObjectEmitterSettings(params, ob.pos, Quatf::fromAxisAndAngle(normalise(ob.axis), ob.angle), texture));
}


void GUIClient::updateParticleEmitterForObject(WorldObject& ob)
{
	if(ob.particle_emitter.isNull())
		return;

	if(ob.particle_params.isNull() || (ob.particle_params->params.num_particles != ob.particle_emitter->settings.num_particles))
	{
		// The params were removed, or num_particles changed, which ParticleRenderer can't change on an existing emitter, so re-add the emitter.
		removeParticleEmitterForObject(ob);
		addParticleEmitterForObject(ob);
	}
	else
	{
		const ParticleParams& params = ob.particle_params->params;
		const Reference<OpenGLTexture> texture = getOrStartLoadingParticleTexture(params.texture_url, ob.pos, ob.uid);
		opengl_engine->getParticleRenderer().updateEmitter(*ob.particle_emitter, makeObjectEmitterSettings(params, ob.pos, Quatf::fromAxisAndAngle(normalise(ob.axis), ob.angle), texture));
	}
}


void GUIClient::updateParticleEmitterForObject(WorldObject& ob, const Vec3d& pos, const Quatf& rot)
{
	if(ob.particle_emitter.isNull())
		return;

	if(ob.particle_params.isNull() || (ob.particle_params->params.num_particles != ob.particle_emitter->settings.num_particles))
	{
		// The params were removed, or num_particles changed, which ParticleRenderer can't change on an existing emitter, so re-add the emitter.
		removeParticleEmitterForObject(ob);
		addParticleEmitterForObject(ob);
	}
	else
	{
		// Keeps the emitter's current texture: this is called every frame for a moving object, so doesn't look the texture up.  updateParticleEmitterForObject(ob) does.
		const Reference<OpenGLTexture> texture = ob.particle_emitter->settings.texture;
		opengl_engine->getParticleRenderer().updateEmitter(*ob.particle_emitter, makeObjectEmitterSettings(ob.particle_params->params, pos, rot, texture));
	}
}


void GUIClient::removeParticleEmitterForObject(WorldObject& ob)
{
	if(ob.particle_emitter.nonNull())
	{
		opengl_engine->getParticleRenderer().removeEmitter(ob.particle_emitter);
		ob.particle_emitter = nullptr;
	}
}


// A .sog Gaussian splat cloud has finished decoding.  Insert it into the splat cache and hand it to any objects waiting for it.
// The splat analogue of handleUploadedMeshData().
void GUIClient::handleLoadedGaussianSplat(const URLString& lod_model_url, const Reference<GaussianSplatData>& splat_data)
{
	ZoneScoped; // Tracy profiler

	// Now that this model is loaded, remove from models_processing set, so it can be reprocessed if it is unloaded later.
	const ModelProcessingKey key(lod_model_url, /*shape type (shouldn't be used)=*/PhysicsObject::ShapeType_tri_mesh);
	models_processing.erase(key);

	splat_data_cache[lod_model_url] = splat_data;

	// Assign the loaded cloud to any objects waiting for it:
	WorldStateLock lock(this->world_state->mutex);

	auto res = this->loading_model_URL_to_world_ob_UID_map.find(key);
	if(res != this->loading_model_URL_to_world_ob_UID_map.end())
	{
		const std::set<UID>& waiting_obs = res->second;
		for(auto it = waiting_obs.begin(); it != waiting_obs.end(); ++it)
		{
			auto res2 = this->world_state->objects.find(*it);
			if(res2 != this->world_state->objects.end())
			{
				WorldObject* ob = res2.getValue().ptr();

				if(ob->in_proximity && (ob->object_type == WorldObject::ObjectType_Splat))
				{
					try
					{
						if(!isFinite(ob->angle) || !ob->axis.isFinite())
							throw glare::Exception("Invalid angle or axis");

						loadPresentObjectSplatCloud(ob, splat_data, lock);
					}
					catch(glare::Exception& e)
					{
						print("Error while loading Gaussian splat cloud: " + e.what());
					}
				}
			}
		}

		loading_model_URL_to_world_ob_UID_map.erase(key); // Now that this model has been loaded, remove from map
	}
}


// Registers ob's splat cloud with the splat renderer, and builds a box physics object for it from the cloud's object-space AABB.
// The splat analogue of loadPresentObjectGraphicsAndPhysicsModels().
void GUIClient::loadPresentObjectSplatCloud(WorldObject* ob, const Reference<GaussianSplatData>& splat_data, WorldStateLock& world_state_lock)
{
	assert(ob->object_type == WorldObject::ObjectType_Splat);

	// The splat capacity is world-wide, so a cloud that would overflow it has to be rejected rather than clamped.
	// NOTE: checked before anything is torn down below, so that a rejected cloud leaves the object exactly as it was, and
	// leaves loading_or_loaded_model_lod_level set by the caller - otherwise the load would be retried, and this error
	// logged, every frame.
	const size_t max_splats = opengl_engine->getSplatRenderer().maxSplatsPerCloud();
	if(splat_data->numSplats() > max_splats)
		throw glare::Exception("Can't load splat cloud with " + toString(splat_data->numSplats()) + " splats: the per-cloud limit of " + toString(max_splats) + " would be exceeded.");

	removeAndDeleteGLObjectsForOb(*ob); // Removes any existing splat cloud registration as well as any OpenGL object.

	// Remove previous physics object.  Splat objects are never dynamic or kinematic, so we can always delete it.
	if(ob->physics_object.nonNull())
	{
		destroyVehiclePhysicsControllingObject(ob); // Destroy any vehicle controller controlling this object, as vehicle controllers have pointers to physics bodies, which we can't leave dangling.
		physics_world->removeObject(ob->physics_object);
		ob->physics_object = NULL;
	}

	// The renderer supports uniform scale only, so use the mean of the object scale components.
	const Vec3f use_scale = useScaleForWorldOb(ob->scale);
	const float uniform_scale = (use_scale.x + use_scale.y + use_scale.z) * (1 / 3.0f);

	ob->splat_handle = opengl_engine->getSplatRenderer().addObject(splat_data, ob->pos.toVec4fPoint(), Quatf::fromAxisAndAngle(normalise(ob->axis), ob->angle), uniform_scale);

	ob->loading_or_loaded_model_lod_level = 0; // Splat objects have max_model_lod_level 0.

	// Build a box physics object from the cloud's object-space AABB, so the object is clickable and selectable.
	// Collision is crude, but a splat cloud has no mesh to build a proper shape from.
	{
		const js::AABBox aabb_os = splat_data->aabb_os;

		// Map the [0, 1]^3 unit cube shape onto the AABB.  Clamp the span away from zero: Jolt's ScaledShape rejects a
		// degenerate scale, and a cloud can be flat in an axis (or empty, giving an inside-out AABB).
		const Vec3f aabb_min(aabb_os.min_[0], aabb_os.min_[1], aabb_os.min_[2]);
		const Vec3f aabb_span(
			myMax(aabb_os.max_[0] - aabb_os.min_[0], 0.01f),
			myMax(aabb_os.max_[1] - aabb_os.min_[1], 0.01f),
			myMax(aabb_os.max_[2] - aabb_os.min_[2], 0.01f));

		ob->physics_object = new PhysicsObject(/*collidable=*/ob->isCollidable());
		ob->physics_object->shape = PhysicsWorld::createScaledAndTranslatedShapeForShape(this->unit_cube_shape, aabb_min, aabb_span);
		ob->physics_object->is_sensor = ob->isSensor();
		ob->physics_object->userdata = ob;
		ob->physics_object->userdata_type = 0;
		ob->physics_object->ob_uid = ob->uid;
		ob->physics_object->pos = ob->pos.toVec4fPoint();
		ob->physics_object->rot = Quatf::fromAxisAndAngle(normalise(ob->axis), ob->angle);
		ob->physics_object->scale = use_scale;
		ob->physics_object->motion_type = PhysicsObject::MotionType_static;

		ob->physics_object->mass = ob->mass;
		ob->physics_object->friction = ob->friction;
		ob->physics_object->restitution = ob->restitution;

		physics_world->addObject(ob->physics_object);
	}
}


void GUIClient::handleUploadedTexture(const OpenGLTextureKey& path, const URLString& URL, const OpenGLTextureRef& opengl_tex, const TextureDataRef& tex_data, const Map2DRef& terrain_map)
{
	ZoneScoped; // Tracy profiler

	// Assign to terrain
	if(terrain_map && terrain_system)
		terrain_system->handleTextureLoaded(path, terrain_map);

	// Assign to minimap tiles
	if(minimap)
		minimap->handleUploadedTexture(path, URL, opengl_tex);

	if(gear_inventory_ui)
		gear_inventory_ui->handleUploadedTexture(path, URL, opengl_tex);

	if(lua_script_ui)
		lua_script_ui->handleUploadedTexture(URL, opengl_tex);

	// Look up any LODChunks, objects or avatars using this texture, and assign the newly loaded texture to them.
	{
		WorldStateLock lock(this->world_state->mutex);

		//---------------------------- Assign to hypercards ----------------------------
		{
			ZoneScopedN("Assign to hypercards");
			if(hasPrefix(path, "_HYPCRD"))
			{
				auto res = loading_texture_key_to_hypercard_UID_map.find(path);
				if(res != this->loading_texture_key_to_hypercard_UID_map.end())
				{
					const std::set<UID>& waiting_obs = res->second;
					for(auto it = waiting_obs.begin(); it != waiting_obs.end(); ++it)
					{
						const UID waiting_uid = *it;
						auto res2 = this->world_state->objects.find(waiting_uid);
						if(res2 != this->world_state->objects.end())
						{
							WorldObject* ob = res2.getValue().ptr();
							if(ob->opengl_engine_ob)
							{
								ob->opengl_engine_ob->materials[0].albedo_texture = opengl_tex;
								opengl_engine->objectMaterialsUpdated(*ob->opengl_engine_ob);
							}
						}
					}
					loading_texture_key_to_hypercard_UID_map.erase(res); // Now that this texture has been loaded, remove from map
				}
			}
		}

		//---------------------------- Assign to LOD chunks ----------------------------
		{ 
			ZoneScopedN("Assign to LOD chunks");

			auto res = loading_texture_URL_to_chunk_coords_map.find(URL);
			if(res != loading_texture_URL_to_chunk_coords_map.end())
			{
				const Vec3i coords = res->second;
				auto res2 = world_state->lod_chunks.find(coords);
				if(res2 != world_state->lod_chunks.end())
				{
					LODChunk* chunk = res2->second.ptr();

					if(opengl_tex->getTextureTarget() != GL_TEXTURE_2D_ARRAY)
						conPrint("Error, loaded chunk combined texture is not a GL_TEXTURE_2D_ARRAY (path: " + std::string(path) + ")");

					if(path == chunk->loading_combined_array_texture_path)
					{
						// This is the combined array texture for a chunk that has been rebuilt on the server.  The new chunk mesh may not have loaded yet, so hang on to
						// the texture: handleLODChunkMeshLoaded() will use it when it does.
						chunk->loading_combined_array_texture = opengl_tex;

						if(chunk->loading_graphics_ob) // If the new chunk mesh has finished loading as well, show the new chunk graphics:
						{
							chunk->loading_graphics_ob->materials[0].combined_array_texture = opengl_tex;

							swapInLoadedLODChunkGraphics(chunk);
						}
					}
					else if(path == chunk->combined_array_texture_path)
					{
						if(chunk->graphics_ob)
						{
							// conPrint("handleLODChunkTextureLoaded(): Loading combined_array_texture " + path);

							chunk->graphics_ob->materials[0].combined_array_texture = opengl_tex;

							if(chunk->graphics_ob_in_engine)
								opengl_engine->materialTextureChanged(*chunk->graphics_ob, chunk->graphics_ob->materials[0]);
						}
					}
				}
				loading_texture_URL_to_chunk_coords_map.erase(res); // Now that this texture has been loaded, remove from map
			}
		}

		//---------------------------- Assign to objects ----------------------------
		{
			ZoneScopedN("Assign to objects");

			SmallVector<WorldObject*, 4> waiting_emitter_obs;

			auto res = this->loading_texture_URL_to_world_ob_UID_map.find(URL);
			if(res != this->loading_texture_URL_to_world_ob_UID_map.end())
			{
				const std::set<UID>& waiting_obs = res->second;
				for(auto it = waiting_obs.begin(); it != waiting_obs.end(); ++it)
				{
					const UID waiting_uid = *it;
					auto res2 = this->world_state->objects.find(waiting_uid);
					if(res2 != this->world_state->objects.end())
					{
						WorldObject* ob = res2.getValue().ptr();
						assignLoadedOpenGLTexturesToMats(ob);

						if(ob->object_type == WorldObject::ObjectType_ParticleEmitter)
							waiting_emitter_obs.push_back(ob);
					}
				}
				loading_texture_URL_to_world_ob_UID_map.erase(res); // Now that this texture has been loaded, remove from map
			}

			// Give particle emitters their texture, if this is it.  Done after the erase, as updating an emitter can add to loading_texture_URL_to_world_ob_UID_map, invalidating res.
			for(size_t i=0; i<waiting_emitter_obs.size(); ++i)
				updateParticleEmitterForObject(*waiting_emitter_obs[i]);
		}

		// Give the precipitation emitter its texture, if this is it.
		if(precipitation_emitter && (URL == connected_world_settings.precipitation_particle_params.texture_url))
			updatePrecipitationEmitter();

		//---------------------------- Assign to avatars ----------------------------
		{
			ZoneScopedN("Assign to avatars");

			auto res = this->loading_texture_URL_to_avatar_UID_map.find(URL);
			if(res != this->loading_texture_URL_to_avatar_UID_map.end())
			{
				const std::set<UID>& waiting_avs = res->second;
				for(auto it = waiting_avs.begin(); it != waiting_avs.end(); ++it)
				{
					const UID waiting_uid = *it;
					auto res2 = this->world_state->avatars.find(waiting_uid);
					if(res2 != this->world_state->avatars.end())
					{
						Avatar* av = res2->second.ptr();

						glare::ArenaFrame frame(arena_allocator);
						assignLoadedOpenGLTexturesToAvatarMats(av, &arena_allocator);
					}
				}
				loading_texture_URL_to_avatar_UID_map.erase(res); // Now that this texture has been loaded, remove from map
			}
		}
	}
}


// Called from UI code, such as MainWindow::on_actionAvatarSettings_triggered(), when our avatar settings have changed.
// loaded_mesh may be null for the default xbot model.
void GUIClient::updateOurAvatarModel(BatchedMeshRef loaded_mesh, const std::string& local_model_path, const Matrix4f& pre_ob_to_world_matrix, const std::vector<WorldMaterialRef>& materials)
{
	conPrint("GUIClient::updateOurAvatarModel()");

	if(!logged_in_user_id.valid())
		throw glare::Exception("You must be logged in to set your avatar model");

	URLString mesh_URL;
	if(local_model_path != "")
	{
		// If the user selected a mesh that is not a bmesh, convert it to bmesh
		std::string bmesh_disk_path = local_model_path;
		if(!hasExtension(local_model_path, "bmesh"))
		{
			// Save as bmesh in temp location
			bmesh_disk_path = PlatformUtils::getTempDirPath() + "/temp.bmesh";

			BatchedMesh::WriteOptions write_options;
			write_options.compression_level = 9; // Use a somewhat high compression level, as this mesh is likely to be read many times, and only encoded here.
			// TODO: show 'processing...' dialog while it compresses and saves?
			loaded_mesh->writeToFile(bmesh_disk_path, write_options);
		}
		else
		{
			bmesh_disk_path = local_model_path;
		}

		// Compute hash over model
		const uint64 model_hash = FileChecksum::fileChecksum(bmesh_disk_path);

		const std::string original_filename = FileUtils::getFilename(local_model_path); // Use the original filename, not 'temp.igmesh'.
		mesh_URL = ResourceManager::URLForNameAndExtensionAndHash(original_filename, ::getExtension(bmesh_disk_path), model_hash); // ResourceManager::URLForPathAndHash(igmesh_disk_path, model_hash);

		// Copy model to local resources dir.  UploadResourceThread will read from here.
		conPrint("updateOurAvatarModel(): copying " + bmesh_disk_path + " to local resource dir for URL " + toStdString(mesh_URL));
		conPrint("model_hash: " + toString(model_hash));
		resource_manager->copyLocalFileToResourceDir(bmesh_disk_path, mesh_URL);
	}

	const Vec3d cam_angles = cam_controller.getAvatarAngles();
	Avatar avatar;
	avatar.uid = client_avatar_uid;
	avatar.pos = Vec3d(cam_controller.getFirstPersonPosition());
	avatar.rotation = Vec3f(0, (float)cam_angles.y, (float)cam_angles.x);
	avatar.name = logged_in_user_name;
	avatar.avatar_settings.model_url = mesh_URL;
	avatar.avatar_settings.pre_ob_to_world_matrix = pre_ob_to_world_matrix;
	avatar.avatar_settings.materials = materials;
	avatar.equipped_gear = this->logged_in_equipped_gear;


	// Copy all dependencies (textures etc..) to resources dir.  UploadResourceThread will read from here.
	// Don't transform to basis URLs, the server will want the original PNG/JPEGs.
	Avatar::GetDependencyOptions options;
	options.get_optimised_mesh = false;
	options.tex_format_prefs = TextureFormatPreferences(/*use_basis=*/false, /*use_bc13_ktx2=*/false);

	DependencyURLSet paths;
	avatar.getDependencyURLSet(/*ob_lod_level=*/0, options, paths);
	for(auto it = paths.begin(); it != paths.end(); ++it)
	{
		const auto path = it->URL;
		if(FileUtils::fileExists(path))
		{
			const URLString resource_URL = resource_manager->copyLocalFileToResourceDirAndReturnURL(toStdString(path));
			// conPrint("updateOurAvatarModel(): copied " + path + " to local resource dir for URL '" + resource_URL + "'.");
		}
	}

	// Convert texture paths on the object to URLs
	avatar.convertLocalPathsToURLS(*resource_manager);

	//if(!gui_client.task_manager)
	//	gui_client.task_manager = new glare::TaskManager("mainwindow general task manager", myClamp<size_t>(PlatformUtils::getNumLogicalProcessors() / 2, 1, 8)), // Currently just used for LODGeneration::generateLODTexturesForMaterialsIfNotPresent().

	// Generate LOD textures for materials, if not already present on disk.
	// LODGeneration::generateLODTexturesForMaterialsIfNotPresent(avatar.avatar_settings.materials, *gui_client.resource_manager, *gui_client.task_manager);

	//---------- Send AvatarFullUpdate message to server ----------
	MessageUtils::initPacket(scratch_packet, Protocol::AvatarFullUpdate);
	writeAvatarToNetworkStream(avatar, scratch_packet);

	enqueueMessageToSend(*client_thread, scratch_packet);

	showInfoNotification("Updated avatar.");

	conPrint("GUIClient::updateOurAvatarModel() done.");
}


void GUIClient::setObjectLoadDistance(float new_dist)
{
	proximity_loader.setLoadDistance(new_dist);
	load_distance = new_dist;
	load_distance2 = new_dist*new_dist;
}


void GUIClient::setOnlyLoadMostImportantObs(bool only_load_most_important_obs_)
{
	only_load_most_important_obs = only_load_most_important_obs_;
}


// Work out what kind of physics collision shape to build.
PhysicsObject::ShapeType GUIClient::getShapeTypeWantedForOb(const WorldObject& ob) const
{
	PhysicsObject::ShapeType shape_type = PhysicsObject::ShapeType_tri_mesh;

	switch(ob.getPhysicsShapeType())
	{
	case WorldObject::PhysicsShapeType_auto:
		shape_type = PhysicsObject::ShapeType_tri_mesh;
		break;
	case WorldObject::PhysicsShapeType_tri_mesh:
		shape_type = PhysicsObject::ShapeType_tri_mesh;
		break;
	case WorldObject::PhysicsShapeType_convex_hull:
		shape_type = PhysicsObject::ShapeType_convex_hull;
		break;
	case WorldObject::PhysicsShapeType_box:
		shape_type = PhysicsObject::ShapeType_box;
		break;
	}

	// Dynamic objects in Jolt cannot use tri-mesh shapes, so use convex hulls instead.
	if(ob.isDynamic() && (shape_type == PhysicsObject::ShapeType_tri_mesh))
		shape_type = PhysicsObject::ShapeType_convex_hull;

	return shape_type;
}


uint64 GUIClient::nextCreateObjectToken()
{
	this->last_create_object_token = (uint64)1'000'000'000 + (uint64)rng.genrand_int32(); // To avoid clashes with CreateObjectTracker tokens.
	return this->last_create_object_token;
}


void GUIClient::processLoading(Timer& timer_event_timer)
{
	ZoneScoped; // Tracy profiler

	if(!opengl_engine)
		return;

	//double frame_loading_time = 0;
	//std::vector<std::string> loading_times; // TEMP just for profiling/debugging
	if(world_state.nonNull())
	{
		ZoneScopedN("Process loaded messages"); // Tracy profiler

		// Process ModelLoadedThreadMessages and TextureLoadedThreadMessages until we have consumed a certain amount of time.
		// We don't want to do too much at one time or it will cause hitches.
		// We'll alternate between processing model loaded and texture loaded messages, using process_model_loaded_next.
		// We alternate for fairness.
		const double MAX_LOADING_TIME = 0.002;
		Timer loading_timer;
		//int max_items_to_process = 10;
		//int num_items_processed = 0;
		
		// Also limit to a total number of bytes of data uploaded to OpenGL / the GPU per frame.
		size_t total_bytes_uploaded = 0;
		const size_t max_total_upload_bytes = 1024 * 1024;

		// Process any loaded Gaussian splat clouds.  These don't carry mesh geometry, so they don't go through the
		// partial-upload path below - the renderer does its own (small) texture upload in addObject().
		while(!splat_loaded_messages_to_process.empty() && (timer_event_timer.elapsed() < MAX_LOADING_TIME))
		{
			const Reference<ModelLoadedThreadMessage> message = splat_loaded_messages_to_process.front();
			splat_loaded_messages_to_process.pop_front();

			try
			{
				handleLoadedGaussianSplat(message->lod_model_url, message->splat_data);
			}
			catch(glare::Exception& e)
			{
				print("Error while loading Gaussian splat cloud: " + e.what());
			}
		}

		//int num_models_loaded = 0;
		//int num_textures_loaded = 0;
		//while((cur_loading_mesh_data.nonNull() || !model_loaded_messages_to_process.empty() || !texture_loaded_messages_to_process.empty()) && (loading_timer.elapsed() < MAX_LOADING_TIME))
		while((tex_loading_progress.loadingInProgress() || cur_loading_mesh_data.nonNull() || !model_loaded_messages_to_process.empty() || !texture_loaded_messages_to_process.empty()) && 
			(total_bytes_uploaded < max_total_upload_bytes) && 
			(/*loading_timer*/timer_event_timer.elapsed() < MAX_LOADING_TIME) //&&
			/*(num_items_processed < max_items_to_process)*/)
		{
			//num_items_processed++;

			if(cur_loading_mesh_data)
			{
				try
				{
					opengl_engine->partialLoadOpenGLMeshDataIntoOpenGL(*opengl_engine->vert_buf_allocator, *cur_loading_mesh_data, mesh_data_loading_progress,
						total_bytes_uploaded, max_total_upload_bytes);
				}
				catch(glare::Exception& /*e*/)
				{
					//logMessage("Error while loading mesh '" + loading_item_name + "' into OpenGL: " + e.what());
					cur_loading_mesh_data = NULL;
				}

				if(mesh_data_loading_progress.done())
				{
					handleUploadedMeshData(cur_loading_lod_model_url, cur_loading_model_lod_level, cur_loading_physics_shape_type, cur_loading_mesh_data, cur_loading_physics_shape, 
						cur_loading_voxel_subsample_factor);

					cur_loading_mesh_data = NULL;
					cur_loading_lod_model_url.clear();
					cur_loading_model_lod_level = -1;
					cur_loading_physics_shape = PhysicsShape();
				}
			}
			// Else if we are still loading some texture data into OpenGL (uploading to GPU):
			else if(tex_loading_progress.loadingInProgress())
			{
				Timer load_item_timer;

				// Upload a chunk of data to the GPU
				try
				{
					TextureLoading::partialLoadTextureIntoOpenGL(tex_loading_progress, total_bytes_uploaded, max_total_upload_bytes);
				}
				catch(glare::Exception& e)
				{
					logMessage("Error while loading texture '" + std::string(tex_loading_progress.opengl_tex->key) + "' into OpenGL: " + e.what());
					tex_loading_progress.tex_data = NULL;
					tex_loading_progress.opengl_tex = NULL;
				}

				if(tex_loading_progress.done() || !tex_loading_progress.loadingInProgress())
				{
					// conPrint("Finished loading texture '" + tex_loading_progress.path + "' into OpenGL.  Was terrain: " + toString(cur_loading_terrain_map.nonNull()));

					opengl_engine->addOpenGLTexture(tex_loading_progress.path, tex_loading_progress.opengl_tex);

					handleUploadedTexture(tex_loading_progress.path, toURLString(tex_loading_progress.URL), tex_loading_progress.opengl_tex, tex_loading_progress.tex_data, cur_loading_terrain_map);

					tex_loading_progress.tex_data = NULL;
					tex_loading_progress.opengl_tex = NULL;
					
					// Now that this texture is loaded, remove from textures_processing set.
					// If the texture is unloaded, then this will allow it to be reprocessed and reloaded.
					//assert(textures_processing.count(tex_loading_progress.path) >= 1);
					textures_processing.erase(tex_loading_progress.path);
				}
			}
			else // else if !loading_mesh_data:
			{
				// ui->glWidget->makeCurrent();

				if(process_model_loaded_next && !model_loaded_messages_to_process.empty())
				{
					const Reference<ModelLoadedThreadMessage> message = model_loaded_messages_to_process.front();
					model_loaded_messages_to_process.pop_front();

					Timer load_item_timer;
					//size_t loaded_size_B = 0;

					// conPrint("Handling model loaded message, lod_model_url: " + message->lod_model_url);
					//num_models_loaded++;

					try
					{
						// Start loading mesh data into OpenGL.
						if(!message->gl_meshdata->vbo_handle.valid()) // Mesh data may already be loaded into OpenGL, in that case we don't need to start loading it.
						{
							this->cur_loading_mesh_data              = message->gl_meshdata;
							this->cur_loading_voxel_subsample_factor = message->subsample_factor;
							this->cur_loading_physics_shape          = message->physics_shape;
							this->cur_loading_lod_model_url          = message->lod_model_url;
							this->cur_loading_model_lod_level        = message->model_lod_level;
							this->cur_loading_physics_shape_type     = message->built_physics_shape_type;
							opengl_engine->initialiseMeshDataLoadingProgress(*this->cur_loading_mesh_data, mesh_data_loading_progress);

							//logMessage("Initialised loading of mesh '" + message->lod_model_url + "': " + mesh_data_loading_progress.summaryString());
						}
						else
						{
							//logMessage("Mesh '" + message->lod_model_url + "' was already loaded into OpenGL");
						}
					}
					catch(glare::Exception& e)
					{
						print("Error while loading model: " + e.what());
					}

					//const std::string loading_item = "Initialised load of " + (message->voxel_ob.nonNull() ? "voxels" : message->lod_model_url);
					//loading_times.push_back(doubleToStringNSigFigs(load_item_timer.elapsed() * 1.0e3, 3) + " ms, " + getNiceByteSize(loaded_size_B) + ", " + loading_item);
				}

				if(!process_model_loaded_next && !texture_loaded_messages_to_process.empty())
				{
					//Timer load_item_timer;

					const Reference<TextureLoadedThreadMessage> message = texture_loaded_messages_to_process.front();
					texture_loaded_messages_to_process.pop_front();

					// conPrint("Handling texture loaded message " + message->tex_path + ", use_sRGB: " + toString(message->use_sRGB));
					//num_textures_loaded++;

					this->cur_loading_terrain_map = message->terrain_map;

					try
					{
						TextureLoading::initialiseTextureLoadingProgress(/*message->tex_path, */opengl_engine, message->tex_path, message->tex_params,
							message->texture_data, this->tex_loading_progress);
						tex_loading_progress.URL = message->tex_URL;
					}
					catch(glare::Exception& e)
					{
						conPrint("Error while creating texture '" + std::string(message->tex_path) + "': " + e.what());
						this->tex_loading_progress.tex_data = NULL;
						this->tex_loading_progress.opengl_tex = NULL;
					}

					//conPrint("textureLoaded took                " + timer.elapsedStringNSigFigs(5));
					//size_t tex_size_B = 0;
					//{
					//	Reference<OpenGLTexture> tex = opengl_engine->getTextureIfLoaded(OpenGLTextureKey(message->tex_key), /*use srgb=*/true);
					//	tex_size_B = tex->getByteSize();
					//}
					//loading_times.push_back(doubleToStringNSigFigs(load_item_timer.elapsed() * 1.0e3, 3) + " ms, " + getNiceByteSize(tex_size_B) + ", Texture " + message->tex_key);
				}

				process_model_loaded_next = !process_model_loaded_next;
			}
		}

		//if(num_models_loaded > 0 || num_textures_loaded > 0)
		//	conPrint("Done loading, num_textures_loaded: " + toString(num_textures_loaded) + ", num_models_loaded: " + toString(num_models_loaded) + ", elapsed: " + loading_timer.elapsedStringNPlaces(4));

		//frame_loading_time = loading_timer.elapsed();
		//conPrint("loading_timer: " + loading_timer.elapsedStringMSWIthNSigFigs(4) + ", total_bytes_uploaded: " + getNiceByteSize(total_bytes_uploaded));
		
		this->last_model_and_tex_loading_time = loading_timer.elapsed();
	}

	
	


	

	// Check async geometry uploading queue and async texture uploading queue for any completed uploads
	// We will keep looping until either there are no more completed uploads to process, or we have exceeded a certain amount of time.
	if(vbo_pool && pbo_pool)
	{
		const double MAX_CHECK_FOR_UPLOADED_GEOM_TIME = 0.002;
		Timer timer;
		while(timer.elapsed() < MAX_CHECK_FOR_UPLOADED_GEOM_TIME)
		{
			ZoneScopedN("checking for uploaded geom and textures"); // Tracy profiler

			bool at_least_one_geom_or_tex_uploaded = false;

			try
			{
				//------------------------------------------- Check any current geometry uploads to see if they have completed ------------------------------------------- 
				//Timer timer2;
				async_geom_loader.checkForUploadedGeometry(opengl_engine.ptr(), opengl_engine->getCurrentScene()->frame_num, /*loaded_geom_out=*/temp_uploaded_geom_infos); // Can throw if VBO space allocation fails
				//const double elapsed = timer2.elapsed();
				//if(elapsed > 0.0001)
				//	conPrint("-----------checkForUploadedGeometry() took " + doubleToStringNSigFigs(elapsed * 1.0e3, 4) + " ms------------------");
				for(size_t i=0; i<temp_uploaded_geom_infos.size(); ++i) // Process any completed uploaded geometry
				{
					vbo_pool->vboBecameUnused(temp_uploaded_geom_infos[i].vert_vbo); // Return VBO to pool of unused VBOs
					if(temp_uploaded_geom_infos[i].index_vbo)
						index_vbo_pool->vboBecameUnused(temp_uploaded_geom_infos[i].index_vbo); // Return VBO to pool of unused VBOs


					Reference<AsyncGeometryUploading> loading_info_ref = temp_uploaded_geom_infos[i].user_info.downcast<AsyncGeometryUploading>(); // Get our info about this upload
					AsyncGeometryUploading& loading_info = *loading_info_ref;

					try
					{
						// Process the finished upload (assign mesh to objects etc.)
						handleUploadedMeshData(loading_info.lod_model_url, loading_info.ob_model_lod_level, loading_info.physics_shape_type, temp_uploaded_geom_infos[i].meshdata, loading_info.physics_shape,
							loading_info.voxel_subsample_factor);
					}
					catch(glare::Exception& e)
					{
						logAndConPrintMessage("Error while handling uploaded mesh data: " + e.what());
					}

					at_least_one_geom_or_tex_uploaded = true;
				}
			}
			catch(glare::Exception& e)
			{
				logAndConPrintMessage("Excep while uploading geometry: " + e.what());
			}

			temp_uploaded_geom_infos.clear();


			//------------------------------------------- Check any current texture uploads to see if they have completed ------------------------------------------- 
			//Timer timer;
			pbo_async_tex_loader.checkForUploadedTexture(opengl_engine->getCurrentScene()->frame_num, temp_loaded_texture_infos);
			//conPrint("checkForUploadedTexture took " + timer.elapsedStringMSWIthNSigFigs());
			for(size_t i=0; i<temp_loaded_texture_infos.size(); ++i)
			{
				pbo_pool->pboBecameUnused(temp_loaded_texture_infos[i].pbo); // Return PBO to pool of unused PBOs

				Reference<PBOAsyncTextureUploading> loading_info_ref = temp_loaded_texture_infos[i].user_info.downcast<PBOAsyncTextureUploading>(); // Get our info about this upload
				PBOAsyncTextureUploading& loading_info = *loading_info_ref;
			
				// Now that we have loaded all the texture data into OpenGL, if we didn't compute all mipmap level data ourselves, and we need it for trilinear filtering, then get the driver to do it.
				//if(loading_info.need_mipmap_build) // (texture_data->W > 1 || texture_data->H > 1) && texture_data->numMipLevels() == 1 && loading_info.opengl_tex->getFiltering() == OpenGLTexture::Filtering_Fancy)
				if((loading_info.tex_data->W > 1 || loading_info.tex_data->H > 1) && loading_info.tex_data->numMipLevels() == 1 && loading_info.opengl_tex->getFiltering() == OpenGLTexture::Filtering_Fancy)
				{
					conPrint("INFO: Getting driver to build MipMaps for texture '" + std::string(loading_info.path) + "'...");
					loading_info.opengl_tex->buildMipMaps();
				}

				if(loading_info.loading_into_existing_opengl_tex)
				{
					// Nothing to do here, texture should already be added to the opengl_engine and applied to any objects using it.
				}
				else
				{
					// If this is texture data for an animated texture (Gif), then keep it around.
					// We need to keep around animated texture data like this, for now, since during animation different frames will be loaded into the OpenGL texture from the tex data.
					// Other texture data can be discarded now it has been uploaded to the GPU/OpenGL.
					if(loading_info.tex_data->isMultiFrame())
					{
						assert(loading_info.tex_data);
						loading_info.opengl_tex->texture_data = loading_info.tex_data;
					}
			
					try
					{
						opengl_engine->addOpenGLTexture(loading_info.opengl_tex->key, loading_info.opengl_tex);

						// Process the finished upload
						handleUploadedTexture(loading_info.path, loading_info.URL, loading_info.opengl_tex, loading_info.tex_data, loading_info.terrain_map);
					}
					catch(glare::Exception& e)
					{
						logMessage("Error while handling uploaded texture: " + e.what());
					}

					// Now that this texture is loaded, remove from textures_processing set.
					// If the texture is unloaded, then this will allow it to be reprocessed and reloaded.
					//assert(textures_processing.count(loading_info.path) >= 1);
					textures_processing.erase(loading_info.path);
				}

				at_least_one_geom_or_tex_uploaded = true;
			}
			temp_loaded_texture_infos.clear();

			if(!at_least_one_geom_or_tex_uploaded)
				break;
		}

		//------------------------------------------- Start uploading any geometry that is ready to upload ------------------------------------------- 
		// Read from async_model_loaded_messages_to_process queue which contains ModelLoadedThreadMessages with geometry data ready to upload
		const double MAX_START_UPLOADING_TIME = 0.001;
		Timer uploading_timer;

		// We will remove items from the front of the queue.  If we can't start uploading the item currently (no free usable VBO), the item will be appended to the end of the list to try again later.
		// So we have to be careful not to loop infinitely.  Ensure this by doing at most async_model_loaded_messages_to_process.size() iterations.

		const size_t max_num_model_loaded_msgs_to_process = async_model_loaded_messages_to_process.size();
		const size_t MAX_NUM_VBO_ACQUISITION_FAILURES = 4;
		size_t num_VBO_acquisition_failures = 0;
		for(size_t i=0; (i < max_num_model_loaded_msgs_to_process) && (num_VBO_acquisition_failures < MAX_NUM_VBO_ACQUISITION_FAILURES) && (uploading_timer.elapsed() < MAX_START_UPLOADING_TIME); ++i)
		{
			ZoneScopedN("Process async_model_loaded_messages_to_process"); // Tracy profiler

			Reference<ModelLoadedThreadMessage> message = async_model_loaded_messages_to_process.front();
			async_model_loaded_messages_to_process.pop_front();

			if(!dummy_vert_vbo)
				dummy_vert_vbo = new VBO(nullptr, 1024, GL_ARRAY_BUFFER);
			if(!dummy_index_vbo)
				dummy_index_vbo = new VBO(nullptr, 1024, GL_ELEMENT_ARRAY_BUFFER);

			// We want to get a free VBO, memcpy our geometry data to it, and then start uploading it to the GPU.
			// Use separate buffers for vert and index data for async uploads, as required by WebGL.
			VBORef vert_vbo  = vbo_pool      ->getUnusedVBO(message->vert_data_size_B);
			VBORef index_vbo = index_vbo_pool->getUnusedVBO(message->index_data_size_B);
			if(vert_vbo && index_vbo)
			{
				ArrayRef<uint8> vert_data, index_data;
				message->gl_meshdata->getVertAndIndexArrayRefs(vert_data, index_data);

				// Copy vertex data
				vert_vbo->updateData(/*offset=*/0, vert_data.data(), vert_data.size());
				vert_vbo->unbind();

				// Copy index data
				index_vbo->updateData(/*offset=*/0, index_data.data(), index_data.size());
				index_vbo->unbind();

#if EMSCRIPTEN
				// Freeing memory is very fast in Emscripten, so just do in this thread.
				message->gl_meshdata->clearAndFreeGeometryMem();
#else
				// Free geometry memory in another thread to avoid blocking while memory is zeroed.
				sendGeometryDataToGarbageDeleterThread(message->gl_meshdata);
#endif


				Reference<AsyncGeometryUploading> uploading_info = new AsyncGeometryUploading();
				uploading_info->lod_model_url = message->lod_model_url;
				uploading_info->ob_model_lod_level = message->model_lod_level;
				uploading_info->physics_shape_type = message->built_physics_shape_type;
				uploading_info->physics_shape = message->physics_shape;
				uploading_info->voxel_subsample_factor = message->subsample_factor;

				// Start asynchronous load from VBO
				async_geom_loader.startUploadingGeometry(message->gl_meshdata, /*source VBO=*/vert_vbo, index_vbo, dummy_vert_vbo, dummy_index_vbo, 
					/*vert_data_src_offset_B=*/0, /*index_data_src_offset_B=*/0, message->vert_data_size_B, message->index_data_size_B, message->total_geom_size_B, 
					opengl_engine->getCurrentScene()->frame_num, uploading_info);
			}
			else
			{
				// conPrint("Failed to get free vert and index VBOs for " + toString(message->total_geom_size_B) + " B");

				// We may have just got one of the VBOs, in which case, free it.
				if(vert_vbo)
					vbo_pool->vboBecameUnused(vert_vbo);
				if(index_vbo)
					index_vbo_pool->vboBecameUnused(index_vbo);

				num_VBO_acquisition_failures++;

				async_model_loaded_messages_to_process.push_back(message); // If we failed to upload this geometry, add to back of queue to try again later
			}
		}


		//------------------------------------------- Start uploading any textures that are ready to upload ------------------------------------------- 
		// Read from async_texture_loaded_messages_to_process which contains TextureLoadedThreadMessage with texture data ready to upload

		// We will remove items from the front of the queue.  If we can't start uploading the item currently (no free usable PBO), the item will be appended to the end of the list to try again later.
		// So we have to be careful not to loop infinitely.  Ensure this by doing at most async_texture_loaded_messages_to_process.size() iterations.

		const size_t max_num_texture_loaded_msgs_to_process = async_texture_loaded_messages_to_process.size();

		const size_t MAX_NUM_PBO_ACQUISITION_FAILURES = 4;
		size_t num_PBO_acquisition_failures = 0;
		for(size_t i=0; (i < max_num_texture_loaded_msgs_to_process) && (num_PBO_acquisition_failures < MAX_NUM_PBO_ACQUISITION_FAILURES) && (uploading_timer.elapsed() < MAX_START_UPLOADING_TIME); ++i)
		{
			ZoneScopedN("Process async_texture_loaded_messages_to_process"); // Tracy profiler

			Reference<TextureLoadedThreadMessage> message = async_texture_loaded_messages_to_process.front();
			async_texture_loaded_messages_to_process.pop_front();

			// conPrint("Handling TextureLoadedThreadMessage from async_texture_loaded_messages_to_process");

			try
			{
				// Work out texture to upload to.  If uploading to an existing texture, use it.  If uploading to a new texture, create it.
				Reference<OpenGLTexture> opengl_tex;
				if(message->existing_opengl_tex)
					opengl_tex = message->existing_opengl_tex;
				else
				{
					//Timer timer2;
					opengl_tex = TextureLoading::createUninitialisedOpenGLTexture(*message->texture_data, opengl_engine, message->tex_params);
					//const double elapsed = timer2.elapsed();
					//if(elapsed > 0.0001)
					//		conPrint("    createUninitialisedOpenGLTexture() took " + doubleToStringNSigFigs(elapsed * 1.0e3, 4) + " ms");
					opengl_tex->key = message->/*tex_key*/tex_path;
				}


				// Get a free PBO, memcpy our texture data to it, and then start uploading it to the GPU.

				Reference<TextureData> texture_data = message->texture_data;
				
				ArrayRef<uint8> source_data = texture_data->getDataArrayRef();

				if(texture_data->isMultiFrame())
				{
					// Just upload a single frame
					runtimeCheck(texture_data->frame_size_B * message->load_into_frame_i + texture_data->frame_size_B <= source_data.size());
					source_data = source_data.getSlice(/*offset=*/texture_data->frame_size_B * message->load_into_frame_i, /*slice len=*/texture_data->frame_size_B);
				}

				runtimeCheck(source_data.data());
				PBORef pbo = pbo_pool->getUnusedVBO(source_data.size());
				if(pbo)
				{
					//conPrint("------- Uploading texture of " + uInt64ToStringCommaSeparated(source_data.size()) + " B using PBO " + toHexString((uint64)pbo.ptr()) + "-------");
					//Timer timer2;
					pbo->updateData(/*offset=*/0, source_data.data(), source_data.size());
					//const double elapsed = timer2.elapsed();
					//if(elapsed > 0.0001)
					//	conPrint("pbo->updateData() for texture of " + uInt64ToStringCommaSeparated(source_data.size()) + " B took " + doubleToStringNSigFigs(elapsed * 1.0e3, 4) + " ms (" + doubleToStringNSigFigs(source_data.size() / elapsed * 1.0e-9, 4) + " GB/s)");
							

					// Free image texture memory now it has been copied to the PBO.
					if(!texture_data->isMultiFrame())
					{
						texture_data->mipmap_data.clearAndFreeMem();
						if(texture_data->converted_image)
							texture_data->converted_image = nullptr;
					}

					Reference<PBOAsyncTextureUploading> uploading_info = new PBOAsyncTextureUploading();
					uploading_info->path = message->tex_path;
					uploading_info->URL = message->tex_URL;
					uploading_info->tex_data = message->texture_data;
					uploading_info->opengl_tex = opengl_tex;
					uploading_info->terrain_map = message->terrain_map;
					uploading_info->loading_into_existing_opengl_tex = message->existing_opengl_tex.nonNull();
					//uploading_info->ob_uid = message->ob_uid;

					//timer2.reset();
					// Start asynchronous load from PBO
					pbo_async_tex_loader.startUploadingTexture(pbo, message->texture_data, opengl_tex, opengl_engine->getCurrentScene()->frame_num, uploading_info);
					//conPrint("    startUploadingTexture() took  " + timer2.elapsedStringMSWIthNSigFigs());
				}
				else
				{
					// conPrint("Failed to get free PBO for " + uInt32ToStringCommaSeparated((uint32)source_data.size()) + " B");

					async_texture_loaded_messages_to_process.push_back(message); // If we failed to upload this texture, add to back of queue to try again later
					num_PBO_acquisition_failures++;
				}
			}
			catch(glare::Exception& e)
			{
				logAndConPrintMessage("Excep while creating or starting to upload texture: " + e.what());
			}
		}
	}
}


#if !EMSCRIPTEN
void GUIClient::sendGeometryDataToGarbageDeleterThread(const Reference<OpenGLMeshRenderData>& gl_meshdata)
{
	if(gl_meshdata->batched_mesh)
	{
		Reference<DeleteGarbageMessage> msg = new DeleteGarbageMessage();
		msg->garbage.uint8_data. takeFrom(gl_meshdata->batched_mesh->vertex_data);
		msg->garbage.uint8_data2.takeFrom(gl_meshdata->batched_mesh->index_data);

		assert(gl_meshdata->batched_mesh->vertex_data.empty());
		assert(gl_meshdata->batched_mesh->index_data .empty());

		this->garbage_deleter_thread_manager.enqueueMessage(msg);
	}
	else
	{
		Reference<DeleteGarbageMessage> msg = new DeleteGarbageMessage();
		msg->garbage.uint8_data.takeFrom(gl_meshdata->vert_data);
		msg->garbage.uint8_data2.takeFrom(gl_meshdata->vert_index_buffer_uint8);
		msg->garbage.uint16_data.takeFrom(gl_meshdata->vert_index_buffer_uint16);
		msg->garbage.uint32_data.takeFrom(gl_meshdata->vert_index_buffer);

		assert(gl_meshdata->vert_data.empty());
		assert(gl_meshdata->vert_index_buffer_uint8.empty());
		assert(gl_meshdata->vert_index_buffer_uint16.empty());
		assert(gl_meshdata->vert_index_buffer.empty());

		this->garbage_deleter_thread_manager.enqueueMessage(msg);
	}
}


void GUIClient::sendVideoReaderToGarbageDeleterThread(const Reference<VideoReader>& video_reader)
{
	Reference<DeleteGarbageMessage> msg = new DeleteGarbageMessage();
	msg->garbage.video_reader = video_reader;
	this->garbage_deleter_thread_manager.enqueueMessage(msg);
}


void GUIClient::sendWinterShaderEvaluatorToGarbageDeleterThread(const Reference<WinterShaderEvaluator>& script_evaluator)
{
	Reference<DeleteGarbageMessage> msg = new DeleteGarbageMessage();

	msg->garbage.winter_shader_evaluator = script_evaluator;

	this->garbage_deleter_thread_manager.enqueueMessage(msg);
}
#endif


// For visualising physics ownership
void GUIClient::updateDiagnosticAABBForObject(WorldObject* ob)
{
	if(ob->opengl_engine_ob.nonNull())
	{
		if(!isObjectPhysicsOwned(*ob, world_state->getCurrentGlobalTime())) //   ob->physics_owner_id == std::numeric_limits<uint32>::max()) // If object is unowned:
		{
			// Remove any existing visualisation AABB.
			checkRemoveObAndSetRefToNull(opengl_engine, ob->diagnostics_gl_ob);
			checkRemoveObAndSetRefToNull(opengl_engine, ob->diagnostics_unsmoothed_gl_ob);
			
			checkRemoveAndDeleteWidget(this->gl_ui, ob->diagnostic_text_view);
		}
		else
		{
			const Vec4f aabb_min_ws = ob->opengl_engine_ob->aabb_ws.min_;
			const Vec4f aabb_max_ws = ob->opengl_engine_ob->aabb_ws.max_;

			const uint64 hashval = XXH64(&ob->physics_owner_id, sizeof(ob->physics_owner_id), 1);
			const Colour4f col((hashval % 3) / 3.0f, (hashval % 5) / 5.0f, (hashval % 7) / 7.0f, 0.5f);

			// Show bounding box with smoothed transformation (OpenGL ob to-world matrix is smoothed)
			{
				const Matrix4f to_world = ob->opengl_engine_ob->ob_to_world_matrix  * OpenGLEngine::AABBObjectTransform(ob->opengl_engine_ob->mesh_data->aabb_os.min_, ob->opengl_engine_ob->mesh_data->aabb_os.max_);

				if(ob->diagnostics_gl_ob.isNull())
				{
					ob->diagnostics_gl_ob = opengl_engine->makeAABBObject(Vec4f(0,0,0,1), Vec4f(1,1,1,1), col);
					opengl_engine->addObject(ob->diagnostics_gl_ob);
				}
			
				ob->diagnostics_gl_ob->materials[0].albedo_linear_rgb = toLinearSRGB(Colour3(col[0], col[1], col[2]));
				opengl_engine->objectMaterialsUpdated(*ob->diagnostics_gl_ob);
				ob->diagnostics_gl_ob->ob_to_world_matrix = to_world;
				opengl_engine->updateObjectTransformData(*ob->diagnostics_gl_ob);
			}

			// Show bounding box with unsmoothed transformation
			{
				const Matrix4f to_world = (ob->physics_object.nonNull() ? ob->physics_object->getObToWorldMatrix() : Matrix4f::identity()) * OpenGLEngine::AABBObjectTransform(ob->opengl_engine_ob->mesh_data->aabb_os.min_, ob->opengl_engine_ob->mesh_data->aabb_os.max_);

				if(ob->diagnostics_unsmoothed_gl_ob.isNull())
				{
					ob->diagnostics_unsmoothed_gl_ob = opengl_engine->makeAABBObject(Vec4f(0,0,0,1), Vec4f(1,1,1,1), col);
					opengl_engine->addObject(ob->diagnostics_unsmoothed_gl_ob);
				}

				ob->diagnostics_unsmoothed_gl_ob->materials[0].albedo_linear_rgb = toLinearSRGB(Colour3(col[0] + 0.5f, col[1], col[2]));
				opengl_engine->objectMaterialsUpdated(*ob->diagnostics_gl_ob);
				ob->diagnostics_unsmoothed_gl_ob->ob_to_world_matrix = to_world;
				opengl_engine->updateObjectTransformData(*ob->diagnostics_unsmoothed_gl_ob);
			}


			const std::string diag_text = "physics_owner_id: " + toString(ob->physics_owner_id) + " since " + doubleToStringNSigFigs(world_state->getCurrentGlobalTime() - ob->last_physics_ownership_change_global_time, 2) + " s";
			if(ob->diagnostic_text_view.isNull())
			{
				GLUITextView::CreateArgs create_args;
				ob->diagnostic_text_view = new GLUITextView(*this->gl_ui, diag_text, create_args);
			}
			else
			{
				ob->diagnostic_text_view->setText(diag_text);

				Vec2f normed_coords;
				const bool visible = getGLUICoordsForPoint((aabb_min_ws + aabb_max_ws) * 0.5f, normed_coords);
				if(visible)
				{
					Vec2f botleft(normed_coords.x, normed_coords.y);

					ob->diagnostic_text_view->setPos(botleft);
				}
			}
		}
	}
}


void GUIClient::updateObjectsWithDiagnosticVis()
{
	for(auto it = obs_with_diagnostic_vis.begin(); it != obs_with_diagnostic_vis.end(); )
	{
		WorldObjectRef ob = *it;
		updateDiagnosticAABBForObject(ob.ptr());

		const bool remove = ob->diagnostics_gl_ob.isNull();
		if(remove)
			it = obs_with_diagnostic_vis.erase(it);
		else
			++it;
	}
}


void GUIClient::processPlayerPhysicsInput(float dt, bool world_render_has_keyboard_focus, PlayerPhysicsInput& input_out)
{
	bool move_key_pressed = false;

	input_out.SHIFT_down =	false;
	input_out.CTRL_down =	false;
	input_out.W_down =		false;
	input_out.S_down =		false;
	input_out.A_down =		false;
	input_out.D_down =		false;
	input_out.space_down =	false;
	input_out.C_down =		false;
	input_out.left_down =	false;
	input_out.right_down =	false;
	input_out.up_down =		false;
	input_out.down_down =	false;
	input_out.B_down =		false;


	// On Windows we will use GetAsyncKeyState() to test if a key is down.
	// On Mac OS / Linux we will use our W_down etc.. state.
	// This isn't as good because if we miss the keyReleaseEvent due to not having focus when the key is released, the key will act as if it's stuck down.
	// TODO: Find an equivalent solution to GetAsyncKeyState on Mac/Linux.
	if(ui_interface->hasFocus() && ui_interface->isKeyboardCameraMoveEnabled()/*cam_move_on_key_input_enabled*/)
	{
		if(world_render_has_keyboard_focus)
		{
#ifdef _WIN32
			SHIFT_down =	GetAsyncKeyState(VK_SHIFT);
			CTRL_down	=	GetAsyncKeyState(VK_CONTROL);
			W_down =		GetAsyncKeyState('W');
			S_down =		GetAsyncKeyState('S');
			A_down =		GetAsyncKeyState('A');
			D_down =		GetAsyncKeyState('D');
			space_down =	GetAsyncKeyState(' ');
			C_down =		GetAsyncKeyState('C');
			left_down =		GetAsyncKeyState(VK_LEFT);
			right_down =	GetAsyncKeyState(VK_RIGHT);
			up_down =		GetAsyncKeyState(VK_UP);
			down_down =		GetAsyncKeyState(VK_DOWN);
			B_down = 		GetAsyncKeyState('B');
#else
			// CTRL_down = QApplication::keyboardModifiers().testFlag(Qt::ControlModifier);
#endif
		}
		else
		{
			SHIFT_down = false;
			CTRL_down = false;
			A_down = false;
			W_down = false;
			S_down = false;
			D_down = false;
			space_down = false;
			C_down = false; 
			left_down = false;
			right_down = false;
			up_down = false;
			down_down = false;
			B_down = false;
		}

		const float selfie_move_factor = cam_controller.selfieModeEnabled() ? -1.f : 1.f;

		if(W_down || up_down)
		{	player_physics.processMoveForwards(1.f * selfie_move_factor, SHIFT_down, this->cam_controller); move_key_pressed = true; }
		if(S_down || down_down)
		{	player_physics.processMoveForwards(-1.f * selfie_move_factor, SHIFT_down, this->cam_controller); move_key_pressed = true; }
		if(A_down)
		{	player_physics.processStrafeRight(-1.f * selfie_move_factor, SHIFT_down, this->cam_controller); move_key_pressed = true; }
		if(D_down && !CTRL_down) // Check CTRL_down to prevent CTRL+D (clone object) shortcut moving camera right.
		{	player_physics.processStrafeRight(1.f * selfie_move_factor, SHIFT_down, this->cam_controller); move_key_pressed = true; }

		// Move vertically up or down in flymode.
		if(space_down)
		{	player_physics.processMoveUp(1.f, SHIFT_down, this->cam_controller); move_key_pressed = true; }
		if(C_down && !CTRL_down) // Check CTRL_down to prevent CTRL+C shortcut moving camera up.
		{	player_physics.processMoveUp(-1.f, SHIFT_down, this->cam_controller); move_key_pressed = true; }

		// Turn left or right
		const float base_rotate_speed = 200;
		if(left_down)
		{	this->cam_controller.updateRotation(/*pitch_delta=*/0, /*heading_delta=*/dt * -base_rotate_speed * (SHIFT_down ? 3.0 : 1.0)); }
		if(right_down)
		{	this->cam_controller.updateRotation(/*pitch_delta=*/0, /*heading_delta=*/dt *  base_rotate_speed * (SHIFT_down ? 3.0 : 1.0)); }

		if(misc_info_ui.movement_button && misc_info_ui.movement_button->pressed)
		{
			const Vec2f frac_coords = div((gl_ui->getLastMouseUICoords() - misc_info_ui.movement_button->rect.getMin()), misc_info_ui.movement_button->rect.getWidths());

			player_physics.processStrafeRight (selfie_move_factor * 4 * (frac_coords.x - 0.5f), SHIFT_down, this->cam_controller);
			player_physics.processMoveForwards(selfie_move_factor * 4 * (frac_coords.y - 0.5f), SHIFT_down, this->cam_controller);
			
			move_key_pressed = true;
		}


		input_out.SHIFT_down =	SHIFT_down;
		input_out.CTRL_down =	CTRL_down;
		input_out.W_down =		W_down;
		input_out.S_down =		S_down;
		input_out.A_down =		A_down;
		input_out.D_down =		D_down;
		input_out.space_down =	space_down;
		input_out.C_down =		C_down;
		input_out.left_down =	left_down;
		input_out.right_down =	right_down;
		input_out.up_down =		up_down;
		input_out.down_down =	down_down;
		input_out.B_down	=	B_down;
	}

	if(ui_interface->gamepadAttached())
	{
		// Since we don't have the shift key available, move a bit faster in flymode
		const float gamepad_move_speed_factor = player_physics.flyModeEnabled() ? 4.f : 2.f;
		const float gamepad_rotate_speed = 400;

		// Move vertically up or down in flymode.
		if(ui_interface->gamepadButtonL2() != 0) // Left trigger
		{	
			player_physics.processMoveUp(gamepad_move_speed_factor * -pow(ui_interface->gamepadButtonL2(), 3.f), SHIFT_down, this->cam_controller); move_key_pressed = true; last_cursor_movement_was_from_mouse = false;
		}
		input_out.left_trigger = ui_interface->gamepadButtonL2();

		if(ui_interface->gamepadButtonR2() != 0) // Right trigger
		{	
			player_physics.processMoveUp(gamepad_move_speed_factor * pow(ui_interface->gamepadButtonR2(), 3.f), SHIFT_down, this->cam_controller); move_key_pressed = true; last_cursor_movement_was_from_mouse = false;
		}
		input_out.right_trigger = ui_interface->gamepadButtonR2();

		const float axis_left_x = ui_interface->gamepadAxisLeftX();
		const float axis_left_y = ui_interface->gamepadAxisLeftY();
		if(axis_left_x != 0)
		{	
			player_physics.processStrafeRight(gamepad_move_speed_factor * pow(axis_left_x, 3.f), SHIFT_down, this->cam_controller); move_key_pressed = true; last_cursor_movement_was_from_mouse = false;
		}
		if(axis_left_y != 0)
		{	
			player_physics.processMoveForwards(gamepad_move_speed_factor * -pow(axis_left_y, 3.f), SHIFT_down, this->cam_controller); move_key_pressed = true; last_cursor_movement_was_from_mouse = false;
		}

		input_out.axis_left_x = axis_left_x;
		input_out.axis_left_y = axis_left_y;


		const float axis_right_x = ui_interface->gamepadAxisRightX();
		if(axis_right_x != 0)
		{
			this->cam_controller.updateRotation(/*pitch_delta=*/0, /*heading_delta=*/dt * gamepad_rotate_speed * pow(axis_right_x, 3.0f));
			
			if(std::fabs(axis_right_x) > 0.5f) // If definitely a player-initiated command (as opposed to stick drift)
				last_cursor_movement_was_from_mouse = false; // then last cursor movement is from gamepad
		}

		const float axis_right_y = ui_interface->gamepadAxisRightY();
		if(axis_right_y != 0)
		{
			this->cam_controller.updateRotation(/*pitch_delta=*/dt *  gamepad_rotate_speed * -pow(axis_right_y, 3.f), /*heading_delta=*/0);
		
			if(std::fabs(axis_right_y) > 0.5f) // If definitely a player-initiated command (as opposed to stick drift)
				last_cursor_movement_was_from_mouse = false; // then last cursor movement is from gamepad
		}

		hud_ui.setCrosshairDotVisible(!last_cursor_movement_was_from_mouse);
	}

	if(cam_controller.current_cam_mode == CameraController::CameraMode_FreeCamera)
	{
		this->cam_controller.setFreeCamMovementDesiredVel(player_physics.getMoveDesiredVel());
		player_physics.zeroMoveDesiredVel();
		input_out.clear();
	}

	if(move_key_pressed && (this->cam_controller.current_cam_mode == CameraController::CameraMode_Standard))
	{
		stopGesture();
		gesture_ui.stopAnyGesturePlaying();
	}
}


void GUIClient::setFlyModeEnabled(bool enabled)
{
	player_physics.setFlyModeEnabled(enabled);
	if(enabled)
	{
		// Jump off the ground a bit so it's clear that we started flying
		if(player_physics.onGroundRecently())
		{
			player_physics.processMoveUp(20.f, /*runpressed=*/false, this->cam_controller);
		}
	}
}


bool GUIClient::onlyLoadMostImportantObjectsDefaultValue()
{
	assert(opengl_engine);
#if EMSCRIPTEN
	return true;
#else
	if(opengl_engine && opengl_engine->openglDriverVendorIsIntel())
		return true;
#endif
	return false;
}


double GUIClient::getFOVSettingLensSensorDist()
{
	const int fov_degrees = myClamp(settings->getIntValue(/*MainOptionsDialog::FOVKey()=*/"setting/FOV", /*default value=*/defaultFOVDegrees(is_probably_touch_device)), minFOVDegrees(), maxFOVDegrees());

	// All main-view render paths (GlWidget, SDLClient) use a sensor width of 0.035.
	return CameraController::lensSensorDistForHorizontalFOV((double)fov_degrees, /*sensor_width=*/0.035);
}


void GUIClient::applyFOVSetting()
{
	cam_controller.lens_sensor_dist = getFOVSettingLensSensorDist();
}


void GUIClient::timerEvent(const MouseCursorState& mouse_cursor_state)
{
	ZoneScoped; // Tracy profiler
	Timer timer_event_timer;

	if(opengl_engine.isNull())
		return;

	updateVideoRecording();

	if((connection_state == ServerConnectionState_NotConnected) && (retry_connection_timer.elapsed() > 10.0))
	{
		// Try and connect
		connectToServer(last_url_parse_results);

		retry_connection_timer.reset();
	}


	if(world_state)
	{
		WorldStateLock lock(this->world_state->mutex);
		scripted_ob_proximity_checker.think(cam_controller.getPosition().toVec4fPoint(), lock);
	}


	timer_queue.think();

	if(lua_script_ui)
		lua_script_ui->think();

	if(lua_script_particles)
		lua_script_particles->think(); // Forget finished bursts.

	// Move the precipitation emitter to the camera.  Particles already born stay where they are, so they fall in world space.
	if(precipitation_emitter && opengl_engine)
	{
		ParticleEmitterSettings emitter_settings = precipitation_emitter->settings;
		emitter_settings.emitter_pos_ws = cam_controller.getPosition().toVec4fPoint();
		opengl_engine->getParticleRenderer().updateEmitter(*precipitation_emitter, emitter_settings);
	}


	// Do Lua timer callbacks
	{
		//Timer callbacks_timer;
		WorldStateLock lock(this->world_state->mutex);

		const double cur_time = total_timer.elapsed();
		script_timer_queue.update(cur_time, /*triggered_timers_out=*/temp_triggered_timers);

		for(size_t i=0; i<temp_triggered_timers.size(); ++i)
		{
			ScriptTimerQueueTimer& timer = temp_triggered_timers[i];
			
			SubstrataLuaScript* sub_lua_script = timer.sub_lua_script.getPtrIfAlive();
			if(sub_lua_script)
			{
				// Check timer is still valid (has not been destroyed by destroyTimer), by checking the timer id with the same index is still equal to our timer id.
				assert(timer.timer_index >= 0 && timer.timer_index < SubstrataLuaScript::MAX_NUM_TIMERS);
				if(timer.timer_id == sub_lua_script->timers[timer.timer_index].id)
				{
					sub_lua_script->doOnTimerEvent(timer.onTimerEvent_ref, lock); // Execute the Lua timer event callback function

					if(timer.repeating)
						script_timer_queue.reAddRepeatingTimer(cur_time, timer);
					else // Else if timer was a one-shot timer, 'destroy' it.
					{
						sub_lua_script->destroyTimer(timer.timer_index, timer.timer_id);
					}
				}
			}
		}
		//conPrint("Lua timer callbacks took " + callbacks_timer.elapsedStringMSWIthNSigFigs() + " (num: " + toString(temp_triggered_timers.size()));
	}


	if(gl_ui.nonNull())
		gl_ui->think();

	// If we are connected to a server, send a UDP packet to it occasionally, so the server can work out which UDP port
	// we are listening on.
#if !defined(EMSCRIPTEN)
	if(client_avatar_uid.valid())
	{
		if(discovery_udp_packet_timer.elapsed() > 2.0)
		{
			// conPrint("Sending discovery UDP packet to server");
			{
				scratch_packet.clear();
				scratch_packet.writeUInt32(2); // Packet type (discovery UDP packet)
				writeToStream(this->client_avatar_uid, scratch_packet);

				try
				{
					udp_socket->sendPacket(scratch_packet.buf.data(), scratch_packet.buf.size(), server_ip_addr, server_UDP_port);
				}
				catch(glare::Exception& e)
				{
					conPrint("Error while sending discovery UDP packet: " + e.what());
				}
			}
			discovery_udp_packet_timer.reset();
		}
	}
#endif


#if defined(EMSCRIPTEN)
	emscripten_resource_downloader.think();
#endif


	mesh_manager.trimMeshMemoryUsage();


	{
		Lock lock(particles_creation_buf_mutex);
		
		for(size_t i=0; i<this->particles_creation_buf.size(); ++i)
			this->particle_manager->addParticle(this->particles_creation_buf[i]);
		
		this->particles_creation_buf.clear();
	}



	processLoading(timer_event_timer);

	
	
	/*
	Flow of loading models, textures etc.
	Note on desktop Windows, loaded items are instead sent directly from LoadTextureTask and LoadModelTask to OpenGLUploadThread.
	-------------------------------------


	|
	|	load_item_queue.enqueueItem()
	|
	v
	load_item_queue
	|
	|	code immediately below: dequeue items, enqueue items to model_and_texture_loader_task_manager queue.
	|
	v
	model_and_texture_loader_task_manager
	|
	|	TaskManager queue code
	|
	v
	LoadTextureTask					LoadModelTask				etc..
	|
	|	Code in LoadTextureTask etc.. adds to main_window->msg_queue
	|
	v
	main_window->msg_queue
	|
	|	Code further below in timerEvent() reads messages from msg_queue, appends to texture_loaded_messages_to_process etc.
	|
	v
	model_loaded_messages_to_process, texture_loaded_messages_to_process, async_model_loaded_messages_to_process, async_texture_loaded_messages_to_process
	|
	|	Code to load OpenGL data to device mem, either via PBOPool and VBOPool, if supported, or synchronously in small chunks.
	|
	v

	*/

	TracyPlot("load_item_queue.size()", (int64)load_item_queue.size());
	TracyPlot("model_loaded_messages_to_process.size()", (int64)model_loaded_messages_to_process.size());
	TracyPlot("texture_loaded_messages_to_process.size()", (int64)texture_loaded_messages_to_process.size());
	TracyPlot("async_model_loaded_messages_to_process.size()", (int64)async_model_loaded_messages_to_process.size());
	TracyPlot("async_texture_loaded_messages_to_process.size()", (int64)async_texture_loaded_messages_to_process.size());

	const size_t max_in_flight_load_tasks = low_memory_mode ? 8 : 32;
	while(!load_item_queue.empty() &&  // While there are items to remove from the load item queue,
		(model_and_texture_loader_task_manager.getNumUnfinishedTasks() < max_in_flight_load_tasks) &&  // and we don't have too many tasks queued and ready to be executed by the task manager
		((msg_queue.size() + model_loaded_messages_to_process.size() + texture_loaded_messages_to_process.size() +
			async_model_loaded_messages_to_process.size() + async_texture_loaded_messages_to_process.size()) < max_in_flight_load_tasks) // And we don't have too many completed load tasks:
		)
	{
		// Pop a task from the load item queue, and pass it to the model_and_texture_loader_task_manager.
		LoadItemQueueItem item;
		load_item_queue.dequeueFront(/*item out=*/item); 

		// Discard task if it is now too far from the camera.  Do this so we don't load e.g. high detail models when we
		// are no longer close to them.
		const float dist_from_item = item.getDistanceToCamera(cam_controller.getPosition().toVec4fPoint());
		if(dist_from_item > item.task_max_dist)
		{
			if(dynamic_cast<const LoadTextureTask*>(item.task.ptr()))
			{
				const LoadTextureTask* task = static_cast<const LoadTextureTask*>(item.task.ptr());
				assert(textures_processing.count(task->path) > 0);
				textures_processing.erase(task->path);

				//conPrint("Discarding texture load task '" + task->path + "' as too far away. (dist_from_item: " + doubleToStringNSigFigs(dist_from_item, 4) + ", task max dist: " + doubleToStringNSigFigs(item.task_max_dist, 3) + ")");
			}
			else if(dynamic_cast<const MakeHypercardTextureTask*>(item.task.ptr()))
			{
				const MakeHypercardTextureTask* task = static_cast<const MakeHypercardTextureTask*>(item.task.ptr());
				assert(textures_processing.count(task->tex_key) > 0);
				textures_processing.erase(task->tex_key);

				//conPrint("Discarding MakeHypercardTextureTask '" + task->tex_key + "' as too far away. (dist_from_item: " + doubleToStringNSigFigs(dist_from_item, 4) + ", task max dist: " + doubleToStringNSigFigs(item.task_max_dist, 3) + ")");
			}
			else if(dynamic_cast<const LoadModelTask*>(item.task.ptr()))
			{
				const LoadModelTask* task = static_cast<const LoadModelTask*>(item.task.ptr());
				if(!task->lod_model_url.empty()) // Will be empty for voxel models
				{
					ModelProcessingKey key(task->lod_model_url, task->physics_shape_type);
					//assert(models_processing.count(key) > 0);
					models_processing.erase(key);
				}
				
				//conPrint("Discarding model load task '" + task->lod_model_url + "' as too far away. (dist_from_item: " + doubleToStringNSigFigs(dist_from_item, 4) + ", task max dist: " + doubleToStringNSigFigs(item.task_max_dist, 3) + ")");
			}
			else if(dynamic_cast<const LoadScriptTask*>(item.task.ptr()))
			{
				const LoadScriptTask* task = static_cast<const LoadScriptTask*>(item.task.ptr());
				assert(script_content_processing.count(task->script_content) > 0);
				script_content_processing.erase(task->script_content);
				
				//conPrint("Discarding LoadScriptTask as too far away. (dist_from_item: " + doubleToStringNSigFigs(dist_from_item, 4) + ", task max dist: " + doubleToStringNSigFigs(item.task_max_dist, 3) + ")");
			}
			else if(dynamic_cast<const LoadAudioTask*>(item.task.ptr()))
			{
				const LoadAudioTask* task = static_cast<const LoadAudioTask*>(item.task.ptr());
				assert(audio_processing.count(AudioProcessingKey(task->audio_url, task->mem_map_file)) > 0);
				audio_processing.erase(AudioProcessingKey(task->audio_url, task->mem_map_file));
				
				//conPrint("Discarding LoadAudioTask '" + task->audio_source_url + "' as too far away. (dist_from_item: " + doubleToStringNSigFigs(dist_from_item, 4) + ", task max dist: " + doubleToStringNSigFigs(item.task_max_dist, 3) + ")");
			}
		}
		else
		{
			model_and_texture_loader_task_manager.addTask(item.task);
		}
	}


	// Sort load_item_queue every now and then
	if(load_item_queue_sort_timer.elapsed() > 0.1)
	{
		this->load_item_queue.sortQueue(cam_controller.getPosition());
		load_item_queue_sort_timer.reset();
	}


	// Sort download queue every now and then
	if(download_queue_sort_timer.elapsed() > 2.0)
	{
		this->download_queue.sortQueue(cam_controller.getPosition());
		download_queue_sort_timer.reset();
	}

	if(connection_state == ServerConnectionState_Connected)
		checkForLODChanges(timer_event_timer);


	
	gesture_ui.think();
	hud_ui.think();
	if(photo_mode_ui)
		photo_mode_ui->think();
	if(gear_inventory_ui)
	{
		gear_inventory_ui->think();
		if(gear_inventory_ui->close_soon)
			gear_inventory_ui = nullptr;
	}
	if(minimap)
		minimap->think();

	updateObjectsWithDiagnosticVis();


	// Update info UI with stuff like drawing the URL for objects with target URLs, and showing the 'press [E] to enter vehicle' message.
	// Don't do this if the mouse cursor is hidden, because that implies we are click-dragging to change the camera orientation, and we don't want to show mouse over messages while doing that.
	if(!ui_interface->isCursorHidden())
	{
		//const QPoint widget_pos = ui->glWidget->mapFromGlobal(QCursor::pos());
		const bool use_mouse_cursor_as_cursor = last_cursor_movement_was_from_mouse;
		Vec2i cursor_pos;
		Vec2f cursor_gl_coords;
		if(use_mouse_cursor_as_cursor)
		{
			cursor_pos = mouse_cursor_state.cursor_pos;
			cursor_gl_coords = mouse_cursor_state.gl_coords;
		}
		else // Else use crosshair as cursor:
		{
			const float gl_w = (float)opengl_engine->getViewPortWidth();
			const float gl_h = (float)opengl_engine->getViewPortHeight();

			cursor_pos = Vec2i((int)(gl_w / 2), (int)(gl_h / 2));
			cursor_gl_coords = Vec2f(0.f);
		}

		updateInfoUIForMousePosition(cursor_pos, cursor_gl_coords, /*mouse_event=*/NULL, /*cursor_is_mouse_cursor=*/use_mouse_cursor_as_cursor);
	}

	// Update AABB visualisation, if we are showing one.  These are only shown for a single selected object.
	const WorldObjectRef selected_ob = (aabb_os_vis_gl_ob.nonNull() || aabb_ws_vis_gl_ob.nonNull()) ? getSingleSelectedOb() : WorldObjectRef();
	if(aabb_os_vis_gl_ob.nonNull() && selected_ob.nonNull())
	{
		aabb_os_vis_gl_ob->ob_to_world_matrix = selected_ob->obToWorldMatrix() * OpenGLEngine::AABBObjectTransform(selected_ob->getAABBOS().min_, selected_ob->getAABBOS().max_);
		opengl_engine->updateObjectTransformData(*aabb_os_vis_gl_ob);
	}
	if(aabb_ws_vis_gl_ob.nonNull() && selected_ob.nonNull())
	{
		aabb_ws_vis_gl_ob->ob_to_world_matrix = OpenGLEngine::AABBObjectTransform(selected_ob->getAABBWS().min_, selected_ob->getAABBWS().max_);
		opengl_engine->updateObjectTransformData(*aabb_ws_vis_gl_ob);
	}

	const double dt = time_since_last_timer_ev.elapsed();
	time_since_last_timer_ev.reset();

	const double FROZEN_TIME = 1000.0; // Render, animated texture and global time when freeze_time is true.
	if(world_state.nonNull())
		world_state->setFrozenGlobalTime(freeze_time ? FROZEN_TIME : -1.0);

	const double global_time = world_state.nonNull() ? this->world_state->getCurrentGlobalTime() : 0.0; // Used as input into script functions

	// Set current animation frame for objects with animated textures
	//double animated_tex_time = 0;
	if(world_state.nonNull())
	{
		ZoneScopedN("process animated textures"); // Tracy profiler
		Timer timer;
		//Timer tex_upload_timer;
		//tex_upload_timer.pause();

		int num_gif_textures_processed = 0;
		int num_mp4_textures_processed = 0;

		const double anim_time = freeze_time ? FROZEN_TIME : total_timer.elapsed();

		{
			Lock lock(this->world_state->mutex); // NOTE: This lock needed?

			for(auto it = this->obs_with_animated_tex.begin(); it != this->obs_with_animated_tex.end(); ++it)
			{
				WorldObject* ob = it->ptr();
				AnimatedTexObData& animation_data = *ob->animated_tex_data;

				try
				{
					const AnimatedTexObDataProcessStats stats = animation_data.process(*animated_texture_manager, this, opengl_engine.ptr(), device_manager, d3d_device, model_and_texture_loader_task_manager, ob, anim_time, dt);
					num_mp4_textures_processed += stats.num_mp4_textures_processed;
				}
				catch(glare::Exception& e)
				{
					logMessage("Excep while processing animation data: " + e.what());
				}
			}
		 } // End lock scope

		this->last_num_gif_textures_processed = num_gif_textures_processed;
		this->last_num_mp4_textures_processed = num_mp4_textures_processed;


		animated_texture_manager->think(this, opengl_engine.ptr(), anim_time, dt);


		// Process web-view objects
		for(auto it = web_view_obs.begin(); it != web_view_obs.end(); ++it)
		{
			WorldObject* ob = it->ptr();

			try
			{
				ob->web_view_data->process(this, opengl_engine.ptr(), ob, anim_time, dt);
			}
			catch(glare::Exception& e)
			{
				logMessage("Excep while processing webview: " + e.what());
			}
		}

		// Process browser vid player objects
		for(auto it = browser_vid_player_obs.begin(); it != browser_vid_player_obs.end(); ++it)
		{
			WorldObject* ob = it->ptr();

			try
			{
				ob->browser_vid_player->process(this, opengl_engine.ptr(), ob, anim_time, dt);
			}
			catch(glare::Exception& e)
			{
				logMessage("Excep while processing browser vid player: " + e.what());
			}
		}

		this->last_animated_tex_time = timer.elapsed();
	}

	// NOTE: goes after screenshot code, which might update campos.
	Vec4f campos = this->cam_controller.getFirstPersonPosition().toVec4fPoint();

	const double cur_time = Clock::getTimeSinceInit(); // Used for animation, interpolation etc..


	if((connection_state == ServerConnectionState_Connected) && (server_protocol_version >= 48) && (cur_time - last_ping_send_time) > 2.0) // Ping/pong messages were added in protocol version 48.
	{
		// Set last_ping_send_time in world_state
		{
			Lock lock(world_state->last_ping_send_time_mutex);
			world_state->last_ping_send_time = cur_time;
		}

		// Send ping message
		MessageUtils::initPacket(scratch_packet, Protocol::PingMessage);
		enqueueMessageToSend(*client_thread, scratch_packet);

		last_ping_send_time = cur_time;
	}


	//ui->indigoView->timerThink();

	updateNotifications(cur_time);

	if(script_message_ui)
		script_message_ui->think();

	updateGroundPlane();


	num_frames_since_fps_timer_reset++;
	if(fps_display_timer.elapsed() > 1.0)
	{
		last_fps = num_frames_since_fps_timer_reset / fps_display_timer.elapsed();
		//conPrint("FPS: " + doubleToStringNSigFigs(fps, 4));
		num_frames_since_fps_timer_reset = 0;
		fps_display_timer.reset();
	}

	handleMessages(global_time, cur_time);
	
	// Evaluate scripts on objects
	{
		ZoneScopedN("script eval"); // Tracy profiler

		Timer timer;
		object_scripts_evaluator->evaluateObjectScripts(this->obs_with_scripts, global_time, dt, world_state.ptr(), opengl_engine.ptr(), this->physics_world.ptr(), &this->audio_engine,
			this->high_priority_task_manager, /*num_scripts_processed_out=*/this->last_num_scripts_processed
		);
		this->last_eval_script_time = timer.elapsed();
	}

	if(opengl_engine)
		opengl_engine->setCurrentTime((float)(freeze_time ? FROZEN_TIME : cur_time));


	UpdateEvents physics_events;

	PlayerPhysicsInput physics_input;

	const bool world_render_has_keyboard_focus = gl_ui ? gl_ui->getKeyboardFocusWidget().isNull() : false;

	std::string touched_portal_target_URL;

	if((connection_state == ServerConnectionState_Connected) && received_world_settings_since_connect_or_world_change)
	{
		ZoneScopedN("processPlayerPhysicsInput"); // Tracy profiler
		processPlayerPhysicsInput((float)dt, world_render_has_keyboard_focus, /*input_out=*/physics_input); // sets player physics move impulse.
	}

	const bool our_move_impulse_zero = !player_physics.isMoveDesiredVelNonZero();

	// Advance physics sim and player physics with a maximum timestep size.
	// We advance both together, otherwise if there is a large dt, the physics engine can advance objects past what the player physics can keep up with.
	// This prevents stuff like the player falling off the back of a train when loading stutters occur.
	const double MAX_SUBSTEP_DT = 1.0 / 60.0;
	const int unclamped_num_substeps = (int)std::ceil(dt / MAX_SUBSTEP_DT); // May get very large.
	const int num_substeps  = myMin(unclamped_num_substeps, 500); // Only do up to N steps
	const double substep_dt = myMin(dt / num_substeps, MAX_SUBSTEP_DT); // Don't make the substep time > 1/60s.

	assert(substep_dt <= MAX_SUBSTEP_DT);
	//printVar(num_substeps);
	//conPrint("substep_dt: " + doubleToStringMaxNDecimalPlaces(substep_dt * 1000.0, 3) + " ms");

	{
		PERFORMANCEAPI_INSTRUMENT("physics sim");
		ZoneScopedN("physics sim"); // Tracy profiler
		Timer physics_sim_timer;

		for(int i=0; i<num_substeps; ++i)
		{
			if(physics_world && world_state)
			{
				// Do path controllers (which call MoveKinematic()), then player physics, then main physics update.
				// Path controller goes before player physics, so that the player velocity can match the newly computed platform velocity if standing on a kinematic platform.
				// Player physics goes before main physics update because that's what the Jolt example code does.  It also results in less spurious jumping in the air when moving on an upwards moving platform.
				//
				// Path controllers are updated in this substep-loop as well as player physics and the main physics engine.
				// This means if that many substeps need to be run at once, for example if there is a large stutter of e.g. 1 second, then the player won't fall off a moving platform.
				// The disadvantage however is that path-controlled objects can potentially get out of sync with the global time, for exmaple if the num_substeps limit is hit.

				// Run path controllers
				{
					ZoneScopedN("path_controllers eval"); // Tracy profiler
					Lock lock(this->world_state->mutex);
					if(!freeze_time) // Path controllers advance by the time step, and can't be updated with a zero time step (MoveKinematic() divides by it), so just don't update them when time is frozen.
						for(size_t z=0; z<path_controllers.size(); ++z)
							path_controllers[z]->update(*world_state, *physics_world, opengl_engine.ptr(), (float)substep_dt);

					// Run active scripted moveTo/rotateTo controllers, removing any that have finished from the active set.
					for(auto it = active_move_to_controllers.begin(); it != active_move_to_controllers.end(); ++it)
					{
						ObjectMoveToController* controller = it->ptr();
						const bool still_active = controller->update(*physics_world, opengl_engine.ptr(), (float)substep_dt);
						updateParticleEmitterForObject(*controller->controlled_ob); // Move the emitter of a particle emitter object to the object's new transform.  Does nothing for other objects.
						if(!still_active)
							temp_move_to_controllers.push_back(controller);
						// Leave the ObjectMoveToController alive and referenced from ob->move_to_controller, it can be reused for subsequent move messages.
					}

					// Remove any inactive controllers from active_move_to_controllers (now that we have finished iterating over active controller set)
					if(!temp_move_to_controllers.empty())
					{
						for(size_t z=0; z<temp_move_to_controllers.size(); ++z)
							active_move_to_controllers.erase(temp_move_to_controllers[z]);
						temp_move_to_controllers.clear();
					}
				}

				// Process player physics
				if(vehicle_controller_inside.nonNull()) // If we are inside a vehicle:
				{
					if(this->cur_seat_index == 0) // If we are driving it:
						vehicle_controller_inside->update(*this->physics_world, physics_input, (float)substep_dt);

					// Note that the player position and velocity is set later with player_physics.setCapsuleBottomPosition()
					player_physics.updateForInVehicle(*this->physics_world, physics_input, (float)substep_dt, /*vehicle body id=*/vehicle_controller_inside->getBodyID());
				}
				else
				{
					const UpdateEvents substep_physics_events = player_physics.update(*this->physics_world, physics_input, (float)substep_dt, cur_time, /*campos out=*/campos);
					physics_events.jumped = physics_events.jumped || substep_physics_events.jumped;
				}

				physics_world->think(substep_dt); // Advance physics simulation

				// Process contact events for objects that the player touched.
				if(!player_physics.contacted_events.empty())
				{
					WorldStateLock world_state_lock(this->world_state->mutex);

					for(size_t z=0; z<player_physics.contacted_events.size(); ++z)
					{
						PhysicsObject* physics_ob = player_physics.contacted_events[z].ob;
						if(physics_ob->userdata_type == 0 && physics_ob->userdata != 0) // If userdata type is WorldObject:
						{
							WorldObject* ob = (WorldObject*)physics_ob->userdata;

							// conPrint("Player contacted object " + ob->uid.toString());
						
							// Take physics ownership of any such object if needed.
							if(!isObjectPhysicsOwnedBySelf(*ob, global_time) && !isObjectVehicleBeingDrivenByOther(*ob))
							{
								// conPrint("==Taking ownership of physics object from avatar physics contact...==");
								takePhysicsOwnershipOfObject(*ob, global_time);
							}


							// Execute script events on any player contacted events.
							// These are events generated in PlayerPhysics::update() by contact between the virtual character controller and Jolt bodies.
							// Run script
							if(ob->event_handlers && ob->event_handlers->onUserTouchedObject_handlers.nonEmpty())
							{
								// Jolt creates contact added events very fast, so limit how often we call onUserTouchedObject.
								const double time_since_last_touch_event = cur_time - ob->last_touch_event_time;

								if(time_since_last_touch_event > 0.5)
								{
									ob->last_touch_event_time = cur_time;

									// Execute doOnUserTouchedObject event handler in any scripts that are listening for onUserTouchedObject for this object
									ob->event_handlers->executeOnUserTouchedObjectHandlers(this->client_avatar_uid, ob->uid, world_state_lock);

									// Send message to server to execute onUserTouchedObject on the server
									MessageUtils::initPacket(scratch_packet, Protocol::UserTouchedObjectMessage);
									writeToStream(ob->uid, scratch_packet);
									enqueueMessageToSend(*client_thread, scratch_packet);
								}
							}

							// Handle walking through portals
							if(ob->object_type == WorldObject::ObjectType_Portal)
							{
								JPH::SubShapeID remainder;
								const uint32 subshape = player_physics.contacted_events[z].sub_shape_id.PopID(/*num bits=*/1, remainder);
								if(subshape == 1) // If touched inner plane collider in portal:
								{
									// conPrint("Touched inner portal collider!");
									touched_portal_target_URL = ob->target_url;
								}
							}
						}
					}

					player_physics.contacted_events.resize(0);
				} // end if(!player_physics.contacted_events.empty())
				


				// Process vehicle controllers for any vehicles we are not driving:
				for(auto it = vehicle_controllers.begin(); it != vehicle_controllers.end(); ++it)
				{
					VehiclePhysics* controller = it->second.ptr();
					if((controller != vehicle_controller_inside.ptr()) || (this->cur_seat_index != 0)) // If this is not the controller for the vehicle we are inside of, or if we are not driving it:
					{
						PlayerPhysicsInput controller_physics_input;
						controller_physics_input.setFromBitFlags(controller->last_physics_input_bitflags);
						controller->update(*this->physics_world, controller_physics_input, (float)substep_dt);
					}
				}
			}
		}

		this->last_physics_sim_time = physics_sim_timer.elapsed();
	}

	if(hasPrefix(touched_portal_target_URL, "sub://"))
		visitSubURL(touched_portal_target_URL, /*push_cur_URL_on_nav_stack=*/true, /*adjust_cur_URL_pos_back=*/true);


	player_physics.zeroMoveDesiredVel();

	// Force player above terrain surface.
	// Useful to prevent player falling down to infinity if they fall below the terrain surface before it is loaded.
	// Skipped in noclip mode, where the player is allowed to move below the terrain surface.
	if(terrain_system.nonNull() && !player_physics.noClipEnabled())
	{
		const Vec3d player_pos = player_physics.getCapsuleBottomPosition();

		const float terrain_h = terrain_system->evalTerrainHeight((float)player_pos.x, (float)player_pos.y, 1.0);

		if((float)player_pos.z < (terrain_h - 0.5f))
		{
			// logMessage("Player was below terrain, moving up");
			Vec3d new_player_pos = player_pos;
			new_player_pos.z = terrain_h + player_physics.getEyeHeight() + 0.5f;

			Vec4f new_vel = player_physics.getLinearVel();
			new_vel[2] = 0; // Zero out vertical velocity.

			player_physics.setEyePosition(new_player_pos, /*new linear_vel=*/new_vel);
		}
	}


	// Compute Doppler-effect factor for vehicle controllers, also set wind audio source volume.
	if(physics_world.nonNull())
	{
		const Vec4f listener_linear_vel = vehicle_controller_inside.nonNull() ? vehicle_controller_inside->getLinearVel(*this->physics_world) : player_physics.getLinearVel();

		// The tracking camera is stationary, so the listener doesn't move with the avatar or vehicle.
		const Vec4f doppler_listener_linear_vel = (cam_controller.current_cam_mode == CameraController::CameraMode_TrackingCamera) ? Vec4f(0.f) : listener_linear_vel;

		for(auto it = vehicle_controllers.begin(); it != vehicle_controllers.end(); ++it)
		{
			VehiclePhysics* controller = it->second.ptr();
			controller->updateDopplerEffect(/*listener linear vel=*/doppler_listener_linear_vel, /*listener pos=*/cam_controller.getPosition().toVec4fPoint());
		}

		if(wind_audio_source)
		{
			const float old_volume = wind_audio_source->volume;

			// Increase wind volume as speed increases, but only once we exceed a certain speed, since we don't really want wind sounds playing when we run + jump around (approx < 20 m/s).
			// Some vehicles, such as snowboards, have wind sounds at lower speeds.
			const float WIND_VOLUME_FACTOR = 0.7f;
			const float wind_min_speed = vehicle_controller_inside ? vehicle_controller_inside->getWindSoundMinSpeed() : VehiclePhysics::DEFAULT_WIND_SOUND_MIN_SPEED;
			const float wind_max_speed = vehicle_controller_inside ? vehicle_controller_inside->getWindSoundMaxSpeed() : VehiclePhysics::DEFAULT_WIND_SOUND_MAX_SPEED;
			const float target_volume = myClamp((listener_linear_vel.length() - wind_min_speed) / (wind_max_speed - wind_min_speed), 0.f, 1.f) * WIND_VOLUME_FACTOR;

			// Fade out smoothly when the volume drops, for example when stopping suddenly or getting out of a vehicle.
			const float WIND_FADE_TIME_CONSTANT = 1.f; // s
			float new_volume = target_volume;
			if(target_volume < old_volume)
			{
				new_volume = target_volume + (old_volume - target_volume) * std::exp(-(float)dt / WIND_FADE_TIME_CONSTANT);
				if(new_volume - target_volume < 0.001f)
					new_volume = target_volume;
			}
			wind_audio_source->volume = new_volume;

			if(wind_audio_source->volume != old_volume)
				audio_engine.sourceVolumeUpdated(*wind_audio_source);
		}
	}


	updateSelectedObjectPlacementBeamAndGizmos();


	if(physics_world)
	{
		Lock world_state_lock(this->world_state->mutex);

		//--------------------------------------- Update transforms in OpenGL of objects the physics engine has moved. ---------------------------------------
		const JPH::BodyLockInterfaceNoLock& lock_interface = physics_world->physics_system->GetBodyLockInterfaceNoLock(); // No locking needed: called on the main thread, after Update(), with no other threads accessing bodies.
		const JPH::BodyID* const body_ids  = physics_world->physics_system->GetActiveBodiesUnsafe(JPH::EBodyType::RigidBody);
		const size_t num_body_ids          = physics_world->physics_system->GetNumActiveBodies(JPH::EBodyType::RigidBody);
		for(size_t i=0; i<num_body_ids; ++i)
		{
			JPH::Body* body = lock_interface.TryGetBody(body_ids[i]);
			const uint64 user_data = body->GetUserData();
			if(user_data == 0)
				continue;
			PhysicsObject* physics_ob = (PhysicsObject*)user_data;

			//conPrint("Setting active object " + toString(ob->jolt_body_id.GetIndex()) + " state from jolt: " + toString(pos.GetX()) + ", " + toString(pos.GetY()) + ", " + toString(pos.GetZ()));
			const Vec4f pos = toVec4fPos(body->GetPosition());
			physics_ob->pos = pos;
			physics_ob->rot = toQuat(body->GetRotation());

			if(physics_ob->userdata_type == 0 && physics_ob->userdata != 0) // If userdata type is WorldObject:
			{
#ifndef NDEBUG
				if(world_state->objects.find(physics_ob->ob_uid) == world_state->objects.end())
				{
					conPrint("Error: UID " + physics_ob->ob_uid.toString() + " not found for physics ob");
					assert(0);
				}
#endif
				WorldObject* ob = (WorldObject*)physics_ob->userdata;
				assert(ob->physics_object == physics_ob);

				// Scripted objects have their opengl transform set directly in evalObjectScript(), so we don't need to set it from the physics object.
				// We will set the opengl transform in Scripting::evalObjectScript() as it should be slightly more efficient (due to computing ob_to_world_inv_transpose directly).
				// There is also code in Scripting::evalObjectScript that computes a custom world space AABB that doesn't oscillate in size with animations.
				// For path-controlled objects, however, we will set the OpenGL transform from the physics engine with the code below.
				if(physics_ob->isDynamic() || (physics_ob->isKinematic() && ob->is_path_controlled))
				{
					// conPrint("Setting object state for ob " + ob->uid.toString() + " from jolt");

					const bool ob_picked_up = ob->is_selected && this->selected_ob_picked_up;

					if(!ob_picked_up || getPathControllerForOb(*ob)) // Don't update selected object with physics engine state, unless it is path controlled.
					{
						// Set object world state.  We want to do this for dynamic objects, so that if they are reloaded on LOD changes, the position is correct.
						// We will also reduce smooth_translation and smooth_rotation over time here.
						if(physics_ob->isDynamic())
						{
							Vec4f unit_axis;
							float angle;
							physics_ob->rot.toAxisAndAngle(unit_axis, angle);

							ob->pos = Vec3d(pos);
							ob->axis = Vec3f(unit_axis);
							ob->angle = angle;

							// Reduce smooth_translation and smooth_rotation over time to zero / identity rotation.  NOTE: This is deliberately before the getSmoothedObToWorldMatrix() call below,
							// so that getSmoothedObToWorldMatrix() result is unchanged over the rest of this frame.
							const float smooth_change_factor = (1 - PhysicsObject::SMOOTHING_DECAY_RATE * myMin(0.1f, (float)dt));
							assert(smooth_change_factor >= 0 && smooth_change_factor < 1);
							physics_ob->smooth_translation *= smooth_change_factor;
							physics_ob->smooth_rotation = Quatf::nlerp(Quatf::identity(), physics_ob->smooth_rotation, smooth_change_factor);
						}

						const Matrix4f ob_to_world = physics_ob->getSmoothedObToWorldMatrix();

						// Update OpenGL object
						if(ob->opengl_engine_ob)
						{
							ob->opengl_engine_ob->ob_to_world_matrix = ob_to_world;

							//const js::AABBox prev_gl_aabb_ws = ob->opengl_engine_ob->aabb_ws;
							opengl_engine->updateObjectTransformData(*ob->opengl_engine_ob);

							// For objects with instances (which will have a non-null instance_matrix_vbo), we want to use the AABB we computed in evalObjectScript(), which contains all the instance AABBs,
							// and will have been overwritten in updateObjectTransformData().
							//if(ob->opengl_engine_ob->instance_matrix_vbo.nonNull())
							//	ob->opengl_engine_ob->aabb_ws = prev_gl_aabb_ws;
							//else
							//{
								ob->doTransformChanged(ob_to_world, ob->scale.toVec4fVector()); // Update info used for computing LOD level.
							//}
						}

						// Update audio source for the object, if it has one.
						if(ob->audio_source)
						{
							ob->audio_source->pos = ob->getCentroidWS();
							audio_engine.sourcePositionUpdated(*ob->audio_source);
						}

						// Move the emitter of a particle emitter object with the object, using the same smoothed transform as the OpenGL object.
						if(ob->object_type == WorldObject::ObjectType_ParticleEmitter)
						{
							const Vec4f effective_pos = physics_ob->smooth_translation + physics_ob->pos;
							const Quatf effective_rot = physics_ob->smooth_rotation    * physics_ob->rot;
							updateParticleEmitterForObject(*ob, Vec3d(effective_pos[0], effective_pos[1], effective_pos[2]), effective_rot);
						}

						// For dynamic objects that we are physics-owner of, get some extra state needed for physics snapshots
						if(physics_ob->isDynamic() && isObjectPhysicsOwnedBySelf(*ob, global_time))
						{
							assert(!body->IsStatic());
							JPH::Vec3 linear_vel  = body->GetLinearVelocity();
							JPH::Vec3 angular_vel = body->GetAngularVelocity();

							if(!BitUtils::isBitSet(ob->from_remote_dirty, WorldObject::LINEAR_VEL_DIRTY)) // Don't overwrite a linear velocity from an ObjectLinearVelChanged message that hasn't been applied yet.
								ob->linear_vel = toVec4fVec(linear_vel);
							ob->angular_vel = toVec4fVec(angular_vel);

							// Mark as from-local-physics-dirty to send a physics transform updated message to the server
							ob->from_local_dirty |= WorldObject::PHYSICS_TRANSFORM_DIRTY;
							this->world_state->dirty_from_local_objects.insert(ob);

							// Check for sending of renewal of object physics ownership message
							checkRenewalOfPhysicsOwnershipOfObject(*ob, global_time);
						}
					}
				}
			}
			// Note that for instances, their OpenGL ob transform has effectively been set when instance_matrices was updated when evaluating scripts.
			// So we don't need to set it from the physics object.
		}

		{
			Lock lock(physics_world->newly_activated_obs_mutex);
			// Process newly activated physics objects
			for(auto it = physics_world->newly_activated_obs.begin(); it != physics_world->newly_activated_obs.end(); ++it)
			{
				PhysicsObject* physics_ob = *it;
				if(physics_ob->userdata_type == 0 && physics_ob->userdata != 0) // If userdata type is WorldObject:
				{
#ifndef NDEBUG
					if(world_state->objects.find(physics_ob->ob_uid) == world_state->objects.end())
					{
						conPrint("Error: UID " + physics_ob->ob_uid.toString() + " not found for physics ob");
						assert(0);
					}
#endif
					WorldObject* ob = (WorldObject*)physics_ob->userdata;

					if(ob->isDynamic())
					{
						// If this object is already owned by another user, let them continue to own it. 
						// If it is unowned, however, take ownership of it.
						if(!isObjectPhysicsOwned(*ob, global_time) && !isObjectVehicleBeingDrivenByOther(*ob))
						{
							// conPrint("==Taking ownership of physics object...==");
							takePhysicsOwnershipOfObject(*ob, global_time);
						}
					}

					// If the showPhysicsObOwnershipCheckBox is checked, show an AABB visualisation.
					if(ui_interface->showPhysicsObOwnershipEnabled())
						obs_with_diagnostic_vis.insert(ob);
				}
				physics_ob->newly_activated_obs_index = std::numeric_limits<uint32>::max(); // Mark as removed from newly_activated_obs as newly_activated_obs is about to be cleared.
			}
			physics_world->newly_activated_obs.clear();

		} // End newly_activated_obs_mutex scope


		// Get camera position, if we are in a vehicle.
		if(vehicle_controller_inside) // If we are inside a vehicle:
		{
			// If we are driving the vehicle, use local physics transform, otherwise use smoothed network transformation, so that camera position is consistent with the vehicle model.
			const bool use_smoothed_network_transform = cur_seat_index != 0;
			campos = vehicle_controller_inside->getFirstPersonCamPos(*this->physics_world, cur_seat_index, use_smoothed_network_transform);

			const Vec4f linear_vel = vehicle_controller_inside->getLinearVel(*this->physics_world);

			player_physics.setCapsuleBottomPosition(Vec3d(campos) + Vec3d(0,0,-0.75f), linear_vel); // Hack an approximate sitting position
		}
		else if(seat_sitting_on)
		{
			const Matrix4f ob_to_world = obToWorldMatrix(*seat_sitting_on);
			const Vec4f seat_pos_os = Vec4f(0.0f, 0.0f, 0.6f, 1.0f);
			const Vec4f seat_pos_ws = ob_to_world * seat_pos_os;
			campos = seat_pos_ws;

			player_physics.setCapsuleBottomPosition(Vec3d(campos) + Vec3d(0,0,-0.75f), Vec4f(0,0,0,0));
		}

		this->cam_controller.setFirstPersonPosition(toVec3d(campos));

		// Show vehicle speed on UI
		if(vehicle_controller_inside ) // || (player_physics.getLinearVel().length() > 50.f)) // If we are inside a vehicle:
		{
			const Vec4f vel = vehicle_controller_inside ? vehicle_controller_inside->getLinearVel(*this->physics_world) : player_physics.getLinearVel();
			const float speed_km_h = vel.length() * (3600.0f / 1000.f);
			misc_info_ui.showVehicleSpeed(speed_km_h);
			//misc_info_ui.showVehicleInfo(vehicle_controller_inside->getUIInfoMsg());
		}
		else
			misc_info_ui.hideVehicleSpeed();

		// Update debug player-physics visualisation spheres
		if(ui_interface->showPlayerPhysicsVisEnabled())
		{
			std::vector<js::BoundingSphere> spheres;
			player_physics.debugGetCollisionSpheres(campos, spheres);

			player_phys_debug_spheres.resize(spheres.size());
			
			for(size_t i=0; i<spheres.size(); ++i)
			{
				if(!player_phys_debug_spheres[i])
				{
					player_phys_debug_spheres[i] = opengl_engine->allocateObject();
					player_phys_debug_spheres[i]->ob_to_world_matrix = Matrix4f::identity();
					player_phys_debug_spheres[i]->mesh_data = opengl_engine->getSphereMeshData();

					OpenGLMaterial material;
					material.albedo_linear_rgb = (i < 3) ? Colour3f(0.3f, 0.8f, 0.3f) : Colour3f(0.8f, 0.3f, 0.3f);
					
					material.alpha = 0.5f;
					material.transparent = true;
					/*if(i >= 4)
					{
						material.albedo_rgb = Colour3f(0.1f, 0.1f, 0.9f);
						material.transparent = false;
					}*/

					player_phys_debug_spheres[i]->setSingleMaterial(material);

					opengl_engine->addObject(player_phys_debug_spheres[i]);
				}

				player_phys_debug_spheres[i]->ob_to_world_matrix = Matrix4f::translationMatrix(spheres[i].getCenter()) * Matrix4f::uniformScaleMatrix(spheres[i].getRadius());
				opengl_engine->updateObjectTransformData(*player_phys_debug_spheres[i]);
			}
		}
		else
		{
			// Remove any existing vis spheres
			if(!player_phys_debug_spheres.empty())
			{
				for(size_t i=0; i<player_phys_debug_spheres.size(); ++i)
				{
					if(player_phys_debug_spheres[i])
						opengl_engine->removeObject(player_phys_debug_spheres[i]);
				}
				player_phys_debug_spheres.resize(0);
			}
		}


		// Update debug visualisations on vehicle controllers. NOTE: needs to go after physics update or vis will lag behind.
		for(auto it = vehicle_controllers.begin(); it != vehicle_controllers.end(); ++it)
			it->second->updateDebugVisObjects();


		// Set some basic 3rd person cam variables that will be updated below if we are connected to a server
		if(false)
		{
			const Vec3d cam_back_dir = cam_controller.getForwardsVec() * -3.0 + cam_controller.getUpVec() * 0.2;
			this->cam_controller.setThirdPersonCamPosition(toVec3d(campos) + Vec3d(cam_back_dir));
		}


		// TODO: If we are using 3rd person can, use animation events from the walk/run cycle animations to trigger sounds.
		// Adapted from AvatarGraphics::setOverallTransform():
		// Only consider speed in x-y plane when deciding whether to play walk/run anim etc..
		// This is because the stair-climbing code may make jumps in the z coordinate which means a very high z velocity.
		const Vec3f xyplane_vel = player_physics.getLastXYPlaneVelRelativeToGround();
		float xyplane_speed = xyplane_vel.length();

		if(player_physics.onGroundRecently() && our_move_impulse_zero && !player_physics.flyModeEnabled()) // Suppress footsteps when on ground and not trying to move (walk anims should not be played in this case)
			xyplane_speed = 0;

		if((xyplane_speed > 0.1f) && vehicle_controller_inside.isNull()) // Don't play footstep sounds if sitting in vehicle.
		{
			const float walk_run_cycle_period = player_physics.isRunPressed() ? AvatarGraphics::runCyclePeriod() : AvatarGraphics::walkCyclePeriod();
			if(player_physics.onGroundRecently() && (last_footstep_timer.elapsed() > (walk_run_cycle_period * 0.5f)))
			{
				last_foostep_side = (last_foostep_side + 1) % 2;

				// 4cm left/right, 40cm forwards.
				const Vec4f on_ground_forwards = normalise(xyplane_vel).toVec4fVector();
				const Vec4f on_ground_right = normalise(crossProduct(on_ground_forwards, Vec4f(0,0,1,0)));
				const Vec4f footstrike_pos = campos - Vec4f(0, 0, PlayerPhysics::getEyeHeight(), 0) +
					on_ground_forwards * 0.4f +
					on_ground_right * 0.04f * (last_foostep_side == 1 ? 1.f : -1.f);
				
				// conPrint("footstrike_pos: " + footstrike_pos.toStringNSigFigs(3) + ", playing " + last_footstep_timer.elapsedStringNSigFigs(3) + " after last footstep");

				playFootstepSound(footstrike_pos);

				// Our avatar model isn't loaded in first person, so there are no animated feet to make footprints with.  See updateAvatarGraphics() for the other case.
				if(snow_track_map && !cam_controller.thirdPersonEnabled())
				{
					const float heading = (float)cam_controller.getAngles().x;
					const Vec4f half_foot_vec = Vec4f(std::cos(heading), std::sin(heading), 0, 0) * 0.07f;
					snow_track_map->addCapsuleTrack(footstrike_pos - half_foot_vec, footstrike_pos + half_foot_vec, FOOTPRINT_HALF_WIDTH, FOOTPRINT_DEPTH);
				}

				last_footstep_timer.reset();
			}
		}

		if(physics_events.jumped)
		{
			const Vec4f jump_sound_pos = campos - Vec4f(0, 0, 0.1f, 0) +
				cam_controller.getForwardsVec().toVec4fVector() * 0.1f;

			const int rnd_src_i = rng.nextUInt(4);
			audio_engine.playOneShotSound(resources_dir_path + "/sounds/jump" + toString(rnd_src_i) + ".wav", jump_sound_pos);
		}
	}
	proximity_loader.updateCamPos(campos);

	

	const Vec3d avatar_cam_angles = this->cam_controller.getAvatarAngles();

	// Find out which parcel we are in, if any.
	ParcelID new_in_parcel_id = ParcelID::invalidParcelID();
	bool mute_outside_audio = false;
	if(world_state.nonNull())
	{
		//Timer timer;
		const Vec3d campos_vec3d = this->cam_controller.getFirstPersonPosition();
		WorldStateLock lock(world_state->mutex);
		const Parcel* parcel = world_state->getParcelPointIsIn(campos_vec3d, /*guess parcel id=*/this->cur_in_parcel_id);
		if(parcel)
		{
			// Set audio source room effects
			audio_engine.setCurentRoomDimensions(js::AABBox(
				Vec4f((float)parcel->aabb_min.x, (float)parcel->aabb_min.y, (float)parcel->aabb_min.z, 1.f),
				Vec4f((float)parcel->aabb_max.x, (float)parcel->aabb_max.y, (float)parcel->aabb_max.z, 1.f)));

			new_in_parcel_id = parcel->id;

			if(BitUtils::isBitSet(parcel->flags, Parcel::MUTE_OUTSIDE_AUDIO_FLAG))
				mute_outside_audio = true;
		}

		audio_engine.setRoomEffectsEnabled(parcel != NULL);

		//conPrint("Setting room effects took " + timer.elapsedStringNSigFigs(4));

		// Check to see if we have changed the current parcel, and run any onUserEnteredParcel and onUserExitedParcel events
		// for objects in those parcels
		// cur_in_parcel_id is the id of the parcel we were in previously.
		if(new_in_parcel_id != this->cur_in_parcel_id) // If we moved to a new parcel (or out of any parcel)
		{
			// Execute onUserExitedParcel events for any objects in parcel we just left
			if(this->cur_in_parcel_id.valid())
			{
				// conPrint("User exited parcel: " + cur_in_parcel_id.toString());
				auto res = world_state->parcels.find(this->cur_in_parcel_id);
				if(res != world_state->parcels.end())
				{
					const Parcel* cur_parcel = res->second.ptr();
					WorldObjectRef* const objects_data = scripted_ob_proximity_checker.objects.vector.data();
					const size_t objects_size          = scripted_ob_proximity_checker.objects.vector.size();
					for(size_t i=0; i<objects_size; ++i)
					{
						WorldObject* ob = objects_data[i].ptr();
						if(cur_parcel->pointInParcel(ob->getCentroidWS())) // If object is in parcel we just left:
						{
							if(ob->event_handlers && ob->event_handlers->onUserExitedParcel_handlers.nonEmpty())
							{
								// Execute onUserExitedParcel event handler in any scripts that are listening for onUserExitedParcel for this object
								ob->event_handlers->executeOnUserExitedParcelHandlers(this->client_avatar_uid, ob->uid, cur_in_parcel_id, lock);

								// Send msg to server to execute on server as well.
								MessageUtils::initPacket(scratch_packet, Protocol::UserExitedParcelMessage);
								writeToStream(ob->uid, scratch_packet);
								writeToStream(cur_in_parcel_id, scratch_packet);
								enqueueMessageToSend(*client_thread, scratch_packet);
							}
						}
					}
				}
			}

			if(parcel)
			{
				// conPrint("User entered new parcel: " + parcel->id.toString());
				WorldObjectRef* const objects_data = scripted_ob_proximity_checker.objects.vector.data();
				const size_t objects_size          = scripted_ob_proximity_checker.objects.vector.size();
				for(size_t i=0; i<objects_size; ++i)
				{
					WorldObject* ob = objects_data[i].ptr();
					if(parcel->pointInParcel(ob->getCentroidWS())) // If object is in parcel we just entered:
					{
						if(ob->event_handlers && ob->event_handlers->onUserEnteredParcel_handlers.nonEmpty())
						{
							// Execute onUserEnteredParcel event handler in any scripts that are listening for onUserEnteredParcel for this object
							ob->event_handlers->executeOnUserEnteredParcelHandlers(this->client_avatar_uid, ob->uid, new_in_parcel_id, lock);

							// Send msg to server to execute on server as well.
							MessageUtils::initPacket(scratch_packet, Protocol::UserEnteredParcelMessage);
							writeToStream(ob->uid, scratch_packet);
							writeToStream(parcel->id, scratch_packet);
							enqueueMessageToSend(*client_thread, scratch_packet);
						}
					}
				}

				// Send UserEnteredParcelMessage without an object UID.  This will be used for adding the user to social event attendee lists.
				MessageUtils::initPacket(scratch_packet, Protocol::UserEnteredParcelMessage);
				writeToStream(UID::invalidUID(), scratch_packet);
				writeToStream(parcel->id, scratch_packet);
				enqueueMessageToSend(*client_thread, scratch_packet);
			}

			this->cur_in_parcel_id = new_in_parcel_id;
		}
	}

	//printVar(in_parcel_id.value());

	// Set audio source occlusions and check for muting audio sources not in current parcel.
	if(physics_world.nonNull())
	{
		PERFORMANCEAPI_INSTRUMENT("audio occlusions");
		ZoneScopedN("audio occlusions"); // Tracy profiler

		Lock lock(audio_engine.mutex);
		for(auto it = audio_engine.audio_sources.begin(); it != audio_engine.audio_sources.end(); ++it)
		{
			glare::AudioSource* source = it->ptr();

			const float dist = source->pos.getDist(campos); // Dist from camera to source position
			if(dist < maxAudioDistForSourceVolFactor(source->volume)) // Only do tracing for nearby objects
			{
				const Vec4f trace_dir = (dist == 0) ? Vec4f(1,0,0,0) : ((source->pos - campos) / dist); // Trace from camera to source position
				assert(trace_dir.isUnitLength());

				const float max_trace_dist = 60.f; // Limit the distance we trace, so that very loud sources very far away don't do expensive traces right through the world.

				const float trace_dist = myClamp(dist - 1.f, 0.f, max_trace_dist); // Ignore intersections with x metres of the source.  This is so meshes that contain the source (e.g. speaker models)
				// don't occlude the source.

				const Vec4f trace_start = campos;

				const bool hit_object = physics_world->doesRayHitAnything(trace_start, trace_dir, trace_dist, /*ignore body id=*/JPH::BodyID(source->occlusion_ignore_body_id));
				if(hit_object)
				{
					//conPrint("hit aabb: " + results.hit_object->aabb_ws.toStringNSigFigs(4));
					//printVar(results.hit_object->userdata_type);
					source->num_occlusions = 1;
				}
				else
					source->num_occlusions = 0;

				//conPrint("source: " + toString((uint64)source) + ", hit_object: " + boolToString(hit_object) + ", source parcel: " + toString(source->userdata_1));

				
				const bool source_is_one_shot = (source->type == glare::AudioSource::SourceType_NonStreaming) && !source->looping;
				if(!source_is_one_shot) // We won't be muting footsteps etc.
				{
					const float old_mute_volume_factor = source->getMuteVolumeFactor();
					if(mute_outside_audio) // If we are in a parcel, which has the mute-outside-audio option enabled:
					{
						if(source->userdata_1 != new_in_parcel_id.value()) // And the source is in another parcel (or not in any parcel):
							source->startMuting(cur_time, 1);
						else
							source->startUnmuting(cur_time, 1);
					}
					else
						source->startUnmuting(cur_time, 1);

					source->updateCurrentMuteVolumeFactor(cur_time);

					if(old_mute_volume_factor != source->getMuteVolumeFactor())
						audio_engine.sourceVolumeUpdated(*source);
				}


				// printVar(source->num_occlusions);
				audio_engine.sourceNumOcclusionsUpdated(*source);
			}
		}
	}


	updateAvatarGraphics(cur_time, dt, avatar_cam_angles, our_move_impulse_zero);


	// Set camera controller target transform (used for tracking and fixed-angle camera modes)
	if(vehicle_controller_inside)
	{
		const Quatf model_to_y_forward_quat = vehicle_controller_inside->getSettings().model_to_y_forwards_rot_2 * vehicle_controller_inside->getSettings().model_to_y_forwards_rot_1;
		const Matrix4f y_forward_to_model_space_rot = (model_to_y_forward_quat.conjugate()).toMatrix();

		cam_controller.setTargetObjectTransform(vehicle_controller_inside->getControlledObject()->opengl_engine_ob->ob_to_world_matrix, y_forward_to_model_space_rot);
	}
	else
	{
		cam_controller.setTargetObjectTransform(Matrix4f::translationMatrix(cam_controller.getFirstPersonPosition().toVec4fVector()), /*y_forward_to_model_space_rot=*/Matrix4f::identity());
	}



	cam_controller.think(dt);


	// Set third-person camera position.  NOTE: this goes after updateAvatarGraphics since it depends on where the player's avatar is,
	// which can depend on interpolated vehicle physics etc.
	setThirdPersonCameraPosition(dt);




	// Resonance seems to want a to-world transformation
	// It also seems to use the OpenGL camera convention (x = right, y = up, -z = forwards)

	const Vec3d cam_angles = this->cam_controller.getAngles();
	const Quatf z_axis_rot_q = Quatf::fromAxisAndAngle(Vec3f(0,0,1), (float)cam_angles.x - Maths::pi_2<float>());
	const Quatf x_axis_rot_q = Quatf::fromAxisAndAngle(Vec3f(1,0,0), Maths::pi<float>() - (float)cam_angles.y);
	const Quatf q = z_axis_rot_q * x_axis_rot_q;
	audio_engine.setHeadTransform(this->cam_controller.getPosition().toVec4fPoint(), q);


	// Send a AvatarEnteredVehicle to server with renewal bit set, occasionally.
	// This is so any new player joining the world after we entered the vehicle can receive the information that we are inside it.
	if(vehicle_controller_inside.nonNull() && ((cur_time - last_vehicle_renewal_msg_time) > 4.0))
	{
		// conPrint("sending AvatarEnteredVehicle renewal msg");

		// Send AvatarEnteredVehicle message to server
		MessageUtils::initPacket(scratch_packet, Protocol::AvatarEnteredVehicle);
		writeToStream(this->client_avatar_uid, scratch_packet);
		writeToStream(this->vehicle_controller_inside->getControlledObject()->uid, scratch_packet); // Write vehicle object UID
		scratch_packet.writeUInt32(this->cur_seat_index); // Seat index.
		scratch_packet.writeUInt32(1); // Write flags.  Set renewal bit.
		enqueueMessageToSend(*this->client_thread, scratch_packet);

		last_vehicle_renewal_msg_time = cur_time;
	}

	

	//TEMP
#if 0
	for(size_t i=0; i<test_avatars.size(); ++i)
	{
		AvatarRef test_avatar = test_avatars[i];
		
		/*double phase_speed = 0.5;
		if((int)(cur_time * 0.2) % 2 == 0)
		{
			phase_speed = 0;
		}*/
		//double phase_speed = 0;


		PoseConstraint pose_constraint;
		pose_constraint.sitting = false;
		pose_constraint.seat_to_world = Matrix4f::translationMatrix(0,0,1.7f);

		AnimEvents anim_events;
		//test_avatar_phase += phase_speed * dt;
		const double r = 5 + (i % 10);
		//Vec3d pos(0, 0, 1.67);//cos(test_avatar_phase) * r, sin(test_avatar_phase) * r, 1.67);
		const double phase = Maths::get2Pi<double>() * i / test_avatars.size() + cur_time * 0.1;
		Vec3d pos(r * cos(phase), r * sin(phase), 1.67);//cos(test_avatar_phase) * r, sin(test_avatar_phase) * r, 1.67);
		const int anim_state = 0;
		float xyplane_speed_rel_ground = 0;
		test_avatar->graphics.setOverallTransform(*opengl_engine, pos, 
			Vec3f(0, /*pitch=*/Maths::pi_2<float>(), (float)phase + Maths::pi_2<float>()), 
			/*use_xyplane_speed_rel_ground_override=*/false, xyplane_speed_rel_ground, test_avatar->avatar_settings.pre_ob_to_world_matrix, anim_state, cur_time, dt, pose_constraint, anim_events);
	}
#endif
	
	const Vec4f first_or_third_person_campos = this->cam_controller.getPosition().toVec4fPoint();

	// Update world object graphics and physics models that have been marked as from-server-dirty based on incoming network messages from server.
	// Only do this once connected, to avoid a race condition where we start adding objects without first receiving the server capabilities in the ClientConnectedToServerMessage.
	if(world_state && (connection_state == ServerConnectionState_Connected))
	{
		ZoneScopedN("processing dirty_from_remote_objects"); // Tracy profiler

		try
		{
			WorldStateLock lock(this->world_state->mutex);

			// Make sure server_using_lod_chunks is set before we start calling shouldDisplayLODChunk() below
			if(!this->world_state->lod_chunks.empty() && LOD_CHUNK_SUPPORT)
				this->server_using_lod_chunks = true;

			for(auto it = this->world_state->dirty_from_remote_objects.begin(); it != this->world_state->dirty_from_remote_objects.end(); ++it)
			{
				WorldObject* ob = it->ptr();

				assert((this->world_state->objects.find(ob->uid) != this->world_state->objects.end()) && (this->world_state->objects.find(ob->uid).getValue().ptr() == ob)); // Make sure this object in the dirty set is in our set of objects.

				// conPrint("Processing dirty object.");

				if(BitUtils::isBitSet(ob->from_remote_dirty, WorldObject::OTHER_DIRTY | WorldObject::MODEL_URL_DIRTY))
				{
					// The processing here also handles lightmap URL and content changes, so the other dirty bits don't need processing below.
					if(ob->state == WorldObject::State_Dead)
					{
						removeAndDeleteGLAndPhysicsObjectsForOb(*ob);

						//proximity_loader.removeObject(ob);

						// ui->indigoView->objectRemoved(*ob);

						ob->web_view_data = NULL;
						ob->browser_vid_player = NULL;

						if(ob->audio_source.nonNull())
						{
							audio_engine.removeSource(ob->audio_source);
							ob->audio_source = NULL;
							ob->audio_state = WorldObject::AudioState_NotLoaded;
						}

						removeInstancesOfObject(ob);
						//removeObScriptingInfo(ob);

						this->world_state->objects.erase(ob->uid);

						ui_interface->objectDeleted(ob->uid);

						active_objects.erase(ob);
						obs_with_animated_tex.erase(ob);
						web_view_obs.erase(ob);
						browser_vid_player_obs.erase(ob);
						audio_obs.erase(ob);
						obs_with_scripts.erase(ob);
						obs_with_diagnostic_vis.erase(ob);

						// Remove any scripted moveTo/rotateTo controller for this object.
						if(ob->move_to_controller)
						{
							this->active_move_to_controllers.erase(ob->move_to_controller);
							ob->move_to_controller = nullptr; // Break reference cycle (the ObjectMoveToController has a ref to the object)
						}

						scripted_ob_proximity_checker.removeObject(ob);
					}
					else // Else if not dead:
					{
						if(ob->state == WorldObject::State_JustCreated)
							ob->was_just_created = true;
						else if(ob->state == WorldObject::State_InitialSend)
							ob->was_just_created = false;

						// Decompress voxel group
						//ob->decompressVoxels();

						//proximity_loader.checkAddObject(ob); // Calls loadModelForObject() and loadAudioForObject() if it is within load distance.

						if(ob->state == WorldObject::State_JustCreated)
							enableMaterialisationEffectOnOb(*ob); // Enable materialisation effect before we call loadModelForObject() below.

						// Make sure lod level is set before calling loadModelForObject(), which will start downloads based on the lod level.
						ob->current_lod_level = getObjectLODLevel(*ob, cam_controller.getPosition());

						ob->in_proximity = ob->getCentroidWS().getDist2(campos) < this->load_distance2;
						if(this->server_using_lod_chunks && shouldDisplayLODChunk(ob->getCentroidWS(), first_or_third_person_campos, lod_chunk_dist_threshold2_chunk_coords) && !ob->exclude_from_lod_chunk_mesh)
							ob->in_proximity = false;
						assert(ob->exclude_from_lod_chunk_mesh == BitUtils::isBitSet(ob->flags, WorldObject::EXCLUDE_FROM_LOD_CHUNK_MESH));

						if(ob->in_proximity)
						{
							loadModelForObject(ob, lock);
							loadAudioForObject(ob, /*loaded buffer=*/nullptr);
						}
						
						if(!ob->audio_source_url.empty() || ob->object_type == WorldObject::ObjectType_WebView || ob->object_type == WorldObject::ObjectType_Video)
							this->audio_obs.insert(ob);

						const bool ob_just_created_or_initially_sent = (ob->state == WorldObject::State_JustCreated) || (ob->state == WorldObject::State_InitialSend);

						if(!ob_just_created_or_initially_sent) // Don't reload materials when we just created the object locally.
						{
							// Update transform for object and object materials in OpenGL engine
							if(ob->opengl_engine_ob.nonNull() && !selected_obs.contains(ob)) // Don't update the selected object based on network messages, we will consider the local transform for it authoritative.
							{
								GLObjectRef opengl_ob = ob->opengl_engine_ob;

								// Update transform
								opengl_ob->ob_to_world_matrix = ob->obToWorldMatrix();
								opengl_engine->updateObjectTransformData(*opengl_ob);

								// Update materials in opengl engine.
								glare::ArenaFrame frame(arena_allocator);
								const int ob_lod_level = getObjectLODLevel(*ob, cam_controller.getPosition());
								for(size_t i=0; i<ob->materials.size(); ++i)
									if(i < opengl_ob->materials.size())
										ModelLoading::setGLMaterialFromWorldMaterial(*ob->materials[i], ob_lod_level, ob->lightmap_url, /*tex_format_prefs=*/this->tex_format_prefs, *this->resource_manager, &arena_allocator, opengl_ob->materials[i]);

								opengl_engine->objectMaterialsUpdated(*opengl_ob);

								if(ob->object_type == WorldObject::ObjectType_Spotlight)
									updateSpotlightGraphicsEngineData(opengl_ob->ob_to_world_matrix, ob);

								//updateInstancedCopiesOfObject(ob);
							}

							// Particle emitter objects have no OpenGL object, so update their emitter here.  As above, the selected object's local state is authoritative.
							if(!selected_obs.contains(ob))
								updateParticleEmitterForObject(*ob);

							if(selected_obs.contains(ob))
								ui_interface->objectModelURLUpdated(*ob); // Update model URL in UI if we have selected the object.


							if(ob->object_type == WorldObject::ObjectType_Text)
							{
								if(BitUtils::isBitSet(ob->changed_flags, WorldObject::CONTENT_CHANGED))
								{
									BitUtils::zeroBit(ob->changed_flags, WorldObject::CONTENT_CHANGED);
									recreateTextGraphicsAndPhysicsObs(ob);
								}
							}

							loadAudioForObject(ob, /*loaded buffer=*/nullptr); // Check for re-loading audio if audio URL changed.

							// Reload the script if it changed, e.g. when another user or an MCP tool edited it.  The script is otherwise only loaded along with the model,
							// so if the model isn't loaded yet, leave it to be loaded then.
							if(BitUtils::isBitSet(ob->changed_flags, WorldObject::SCRIPT_CHANGED) && ob->opengl_engine_ob)
							{
								try
								{
									loadScriptForObject(ob, lock);
								}
								catch(glare::Exception& e)
								{
									conPrint("Error loading changed script for object " + ob->uid.toString() + ": " + e.what());
								}
							}

							// Update audio volume if the audio_source has been created
							if(ob->audio_source && (ob->audio_source->volume != ob->audio_volume))
							{
								ob->audio_source->volume = ob->audio_volume;
								audio_engine.sourceVolumeUpdated(*ob->audio_source);
							}
						}

						// If we just created an object, and there are pending event handlers for the object, assign to the object, and remove from the pending event handler map.
						if(ob_just_created_or_initially_sent)
						{
							auto res = world_state->pending_event_handlers.find(ob->uid);
							if(res != world_state->pending_event_handlers.end())
							{
								ob->event_handlers = res->second; // Assign handlers to object

								world_state->pending_event_handlers.erase(ob->uid);

								// TEMP Just add to scripted_ob_proximity_checker for all event types for now.
								scripted_ob_proximity_checker.addObject(ob);
							}
						}


						if(ob->state == WorldObject::State_JustCreated)
						{
							// Got just created object

							if(ob->uid == this->last_created_ob_UID) // If this object is the last object explicitly created by the user:
								selectObject(ob, /*selected_mat_index=*/0); // select it
							else
								addCreatedObjectToSelectionIfPending(ob);


							ob->state = WorldObject::State_Alive;
						}
						else if(ob->state == WorldObject::State_InitialSend)
						{
							ob->state = WorldObject::State_Alive;
						}
					}
				}
				else
				{
					if(BitUtils::isBitSet(ob->from_remote_dirty, WorldObject::LIGHTMAP_URL_DIRTY))
					{
						// Try and download any resources we don't have for this object
						const int ob_lod_level = getObjectLODLevel(*ob, cam_controller.getPosition());
						startDownloadingResourcesForObject(ob, ob_lod_level);

						// Update materials in opengl engine, so it picks up the new lightmap URL
						GLObjectRef opengl_ob = ob->opengl_engine_ob;
						if(opengl_ob.nonNull())
						{
							glare::ArenaFrame frame(arena_allocator);
							for(size_t i=0; i<ob->materials.size(); ++i)
								if(i < opengl_ob->materials.size())
									ModelLoading::setGLMaterialFromWorldMaterial(*ob->materials[i], ob_lod_level, ob->lightmap_url, /*tex_format_prefs=*/this->tex_format_prefs, *this->resource_manager, &arena_allocator, opengl_ob->materials[i]);
							opengl_engine->objectMaterialsUpdated(*opengl_ob);
						}

						ob->lightmap_baking = false; // Since the lightmap URL has changed, we will assume that means the baking is done for this object.

						if(selected_obs.contains(ob))
							ui_interface->objectLightmapURLUpdated(*ob); // Update lightmap URL in UI if we have selected the object.
					}

					if(BitUtils::isBitSet(ob->from_remote_dirty, WorldObject::CONTENT_DIRTY))
					{
						// conPrint("GUICLIENT: timerEvent(): handling content dirty..");

						if(ob->object_type == WorldObject::ObjectType_Text)
						{
							recreateTextGraphicsAndPhysicsObs(ob);
							BitUtils::zeroBit(ob->changed_flags, WorldObject::CONTENT_CHANGED);
						}
						// TODO: handle non-text objects.  Also move this code into some kind of objectChanged() function?
					}

					if(BitUtils::isBitSet(ob->from_remote_dirty, WorldObject::PHYSICS_OWNERSHIP_DIRTY))
					{
						if(ui_interface->showPhysicsObOwnershipEnabled())
							obs_with_diagnostic_vis.insert(ob);
					}
				}

				if(BitUtils::isBitSet(ob->from_remote_dirty, WorldObject::TRANSFORM_DIRTY))
				{
					active_objects.insert(ob); // Add to active_objects: objects that have moved recently and so need interpolation done on them.
				}

				if(BitUtils::isBitSet(ob->from_remote_dirty, WorldObject::PHYSICS_TRANSFORM_DIRTY))
				{
					active_objects.insert(ob); // Add to active_objects: objects that have moved recently and so need interpolation done on them.
				}

				if(BitUtils::isBitSet(ob->from_remote_dirty, WorldObject::SUMMONED_DIRTY))
				{
					enableMaterialisationEffectOnOb(*ob);

					// Set physics and object transforms here explicitly instead of relying on interpolation or whatever.
					// This is because summoning moves objects discontinuously, so we don't want to interpolate.
					if(ob->physics_object)
					{
						physics_world->setNewObToWorldTransform(*ob->physics_object, ob->pos.toVec4fVector(), Quatf::fromAxisAndAngle(normalise(ob->axis), ob->angle), 
							Vec4f(0), Vec4f(0));

						ob->physics_object->smooth_rotation = Quatf::identity(); // We don't want to smooth the transformation change.
						ob->physics_object->smooth_translation = Vec4f(0);
					}

					if(ob->opengl_engine_ob.nonNull())
					{
						ob->opengl_engine_ob->ob_to_world_matrix = obToWorldMatrix(*ob);
						opengl_engine->updateObjectTransformData(*ob->opengl_engine_ob);
					}

					updateSplatObjectTransform(*ob);
					updateParticleEmitterForObject(*ob);
				}

				if(BitUtils::isBitSet(ob->from_remote_dirty, WorldObject::LINEAR_VEL_DIRTY))
				{
					if(ob->physics_object)
					{
						if(ob->physics_object->isDynamic())
							physics_world->setLinearVelocity(*ob->physics_object, ob->linear_vel);
					}
					else
						ob->linear_vel_pending = true; // Apply when the physics object is created.
				}

				ob->from_remote_dirty = 0;
			}

			this->world_state->dirty_from_remote_objects.clear();
		}
		catch(glare::Exception& e)
		{
			print("Error while Updating object graphics: " + e.what());
		}


		updateParcelGraphics();

		updateLODChunkGraphics();
	}

	if(world_state)
	{
		// Interpolate any active objects (Objects that have moved recently and so need interpolation done on them.)
		{
			Lock lock(this->world_state->mutex);
			for(auto it = active_objects.begin(); it != active_objects.end();)
			{
				WorldObject* ob = it->ptr();

				// See if object should be removed from the active set - an object should be removed if it has been a while since the last transform snapshot has been received.
				const uint32 last_snapshot_mod_i = Maths::intMod(ob->next_snapshot_i - 1, WorldObject::HISTORY_BUF_SIZE);
				const bool inactive = (cur_time - ob->snapshots[last_snapshot_mod_i].local_time) > 1.0;
				if(inactive)
				{
					// conPrint("------Removing inactive object-------");
					// Object is not active any more, remove from active_objects set.
					auto to_erase = it;
					it++;
					active_objects.erase(to_erase);
				}
				else
				{
					if(ob->isDynamic() && isObjectPhysicsOwnedBySelf(*ob, global_time)) // If this is a dynamic physics object that we are the current physics owner of:
					{
						// Don't update its transform from physics snapshots, let the physics engine set it directly.
						// conPrint("Skipping interpolation of dynamic ob - we own it");
					}
					else
					{
						if(ob->snapshots_are_physics_snapshots)
						{
							// See if it's time to feed a physics snapshot into the physics system.  See 'docs\networked physics.txt' for more details.
							const double padding_delay = 0.1;

							// conPrint("next_insertable_snapshot_i: " + toString(ob->next_insertable_snapshot_i) + ", next_snapshot_i: " + toString(ob->next_snapshot_i));

							if(ob->next_insertable_snapshot_i < ob->next_snapshot_i) // If we have at least one snapshot that has not been inserted:
							{
								const uint32 next_insertable_snapshot_mod_i = Maths::intMod(ob->next_insertable_snapshot_i, WorldObject::HISTORY_BUF_SIZE);
								const WorldObject::Snapshot& snapshot = ob->snapshots[next_insertable_snapshot_mod_i];
								const double desired_insertion_time = snapshot.client_time + ob->transmission_time_offset + padding_delay;
								// conPrint("------------------------------------");
								// conPrint("snapshot.client_time: " + toString(snapshot.client_time));
								// conPrint("ob->transmission_time_offset: " + toString(ob->transmission_time_offset));
								// conPrint("desired_insertion_time: " + toString(desired_insertion_time) + ", global_time: " + toString(global_time) + "(" + toString(desired_insertion_time - global_time) + " s in future)");
								if(global_time >= desired_insertion_time)
								{
									// conPrint("Inserting physics snapshot " + toString(ob->next_insertable_snapshot_i) + " into physics system at time " + toString(global_time));
									if(ob->physics_object)
									{
										const Vec4f old_effective_pos = ob->physics_object->smooth_translation + ob->physics_object->pos;
										const Quatf old_effective_rot = ob->physics_object->smooth_rotation    * ob->physics_object->rot;
										physics_world->setNewObToWorldTransform(*ob->physics_object, snapshot.pos, snapshot.rotation, snapshot.linear_vel, snapshot.angular_vel);

										// Compute smoothing translation and rotation transforms that will map the snapshot position to the current effective position.
										ob->physics_object->smooth_translation = old_effective_pos - snapshot.pos;
										ob->physics_object->smooth_rotation    = old_effective_rot * snapshot.rotation.conjugate();
									}

									ob->next_insertable_snapshot_i++;
								}
							}
						}
						else
						{
							// conPrint("Getting interpolated transform");
							Vec3d pos;
							Quatf rot;
							ob->getInterpolatedTransform(cur_time, pos, rot);

							if(ob->opengl_engine_ob.nonNull())
							{
								ob->opengl_engine_ob->ob_to_world_matrix = Matrix4f::translationMatrix((float)pos.x, (float)pos.y, (float)pos.z) *
									rot.toMatrix() *
									Matrix4f::scaleMatrix(ob->scale.x, ob->scale.y, ob->scale.z);

								opengl_engine->updateObjectTransformData(*ob->opengl_engine_ob);
							}

							updateSplatObjectTransform(*ob, Vec4f((float)pos.x, (float)pos.y, (float)pos.z, 1.f), rot);
							updateParticleEmitterForObject(*ob, pos, rot);

							if(ob->physics_object)
							{
								// Update in physics engine
								physics_world->setNewObToWorldTransform(*ob->physics_object, Vec4f((float)pos.x, (float)pos.y, (float)pos.z, 0.f), rot, useScaleForWorldOb(ob->scale).toVec4fVector());
							}

							if(ob->audio_source.nonNull())
							{
								// Update in audio engine
								ob->audio_source->pos = ob->getCentroidWS();
								audio_engine.sourcePositionUpdated(*ob->audio_source);
							}
						}

						if(ui_interface->showPhysicsObOwnershipEnabled())
							obs_with_diagnostic_vis.insert(ob);
					}
					it++;
				}
			}
		}
	} // end if(world_state)


	// Move selected objects if they are picked up, based on direction camera is currently facing.
	if(selected_obs.nonEmpty() && selected_ob_picked_up)
	{
		const bool allow_modification = allSelectedObjectsModifiable("move");
		if(allow_modification)
		{
			// Get direction for current mouse cursor position
			const Vec4f origin = this->cam_controller.getPosition().toVec4fPoint();
			const Vec4f forwards = cam_controller.getForwardsVec().toVec4fVector();
			const Vec4f right = cam_controller.getRightVec().toVec4fVector();
			const Vec4f up = cam_controller.getUpVec().toVec4fVector();

			// Convert selection vector from camera space to world space
			const Vec4f selection_vec_ws = right*selection_vec_cs[0] + forwards*selection_vec_cs[1] + up*selection_vec_cs[2];

			// Get the target position for the new selection point in world space.
			const Vec4f new_sel_point_ws = origin + selection_vec_ws;

			const Vec4f translation = new_sel_point_ws - this->selection_point_ws;

			assert(translation.isFinite());

			tryToMoveSelectedObjects(translation); // Moves selection_point_ws as well.
		}
	}

	updateVoxelEditMarkers(mouse_cursor_state);

	

	// Send an AvatarTransformUpdate packet to the server if needed.
	if(client_thread.nonNull() && (time_since_update_packet_sent.elapsed() > 0.1))
	{
		PERFORMANCEAPI_INSTRUMENT("sending packets");
		ZoneScopedN("sending packets"); // Tracy profiler

		// Send AvatarTransformUpdate packet
		{
			const uint32 anim_state = 
				(player_physics.onGroundRecently() ? 0 : AvatarGraphics::ANIM_STATE_IN_AIR) | 
				(player_physics.flyModeEnabled() ? AvatarGraphics::ANIM_STATE_FLYING : 0) |
				(our_move_impulse_zero ? AvatarGraphics::ANIM_STATE_MOVE_IMPULSE_ZERO : 0);

			const uint32 input_bitmask = physics_input.toBitFlags();

			MessageUtils::initPacket(scratch_packet, Protocol::AvatarTransformUpdate);
			writeToStream(this->client_avatar_uid, scratch_packet);
			writeToStream(Vec3d(this->cam_controller.getFirstPersonPosition()), scratch_packet);
			writeToStream(Vec3f(0, (float)avatar_cam_angles.y, (float)avatar_cam_angles.x), scratch_packet);
			scratch_packet.writeUInt32(anim_state | (input_bitmask << 16));

			enqueueMessageToSend(*this->client_thread, scratch_packet);
		}

		
		if(world_state.nonNull())
		{
			Lock lock(this->world_state->mutex);

			//============ Send any object updates needed ===========
			for(auto it = this->world_state->dirty_from_local_objects.begin(); it != this->world_state->dirty_from_local_objects.end(); ++it)
			{
				WorldObject* world_ob = it->getPointer();
				if(BitUtils::isBitSet(world_ob->from_local_dirty, WorldObject::OTHER_DIRTY))
				{
					// Enqueue ObjectFullUpdate.  This sends all information, including the transform, so the other dirty bits don't need processing.
					MessageUtils::initPacket(scratch_packet, Protocol::ObjectFullUpdate);
					world_ob->writeToNetworkStream(scratch_packet);

					enqueueMessageToSend(*this->client_thread, scratch_packet);
				}
				else if(BitUtils::isBitSet(world_ob->from_local_dirty, WorldObject::TRANSFORM_DIRTY))
				{
					// Enqueue ObjectTransformUpdate
					MessageUtils::initPacket(scratch_packet, Protocol::ObjectTransformUpdate);
					writeToStream(world_ob->uid, scratch_packet);
					writeToStream(Vec3d(world_ob->pos), scratch_packet);
					writeToStream(Vec3f(world_ob->axis), scratch_packet);
					scratch_packet.writeFloat(world_ob->angle);
					writeToStream(Vec3f(world_ob->scale), scratch_packet);

					enqueueMessageToSend(*this->client_thread, scratch_packet);
				}
				else if(BitUtils::isBitSet(world_ob->from_local_dirty, WorldObject::PHYSICS_TRANSFORM_DIRTY))
				{
					// Send ObjectPhysicsTransformUpdate packet
					MessageUtils::initPacket(scratch_packet, Protocol::ObjectPhysicsTransformUpdate);
					writeToStream(world_ob->uid, scratch_packet);
					writeToStream(world_ob->pos, scratch_packet);

					const Quatf rot = Quatf::fromAxisAndAngle(world_ob->axis, world_ob->angle);
					scratch_packet.writeData(&rot.v.x, sizeof(float) * 4);

					scratch_packet.writeData(world_ob->linear_vel.x, sizeof(float) * 3);
					scratch_packet.writeData(world_ob->angular_vel.x, sizeof(float) * 3);

					scratch_packet.writeDouble(global_time); // Write last_transform_client_time

					enqueueMessageToSend(*this->client_thread, scratch_packet);
				}

				world_ob->from_local_dirty = 0;
			}

			this->world_state->dirty_from_local_objects.clear();

			//============ Send any parcel updates needed ===========
			for(auto it = this->world_state->dirty_from_local_parcels.begin(); it != this->world_state->dirty_from_local_parcels.end(); ++it)
			{
				const Parcel* parcel= it->getPointer();
			
				// Enqueue ParcelFullUpdate
				MessageUtils::initPacket(scratch_packet, Protocol::ParcelFullUpdate);
				writeParcelToNetworkStream(*parcel, scratch_packet, /*peer_protocol_version=*/Protocol::CyberspaceProtocolVersion);

				enqueueMessageToSend(*this->client_thread, scratch_packet);
			}

			this->world_state->dirty_from_local_parcels.clear();
		}


		time_since_update_packet_sent.reset();
	}


	// Send WorldSettingsUpdate message to server if we made a local change to the world settings in the UI.
	if(world_settings_locally_dirty && (world_settings_local_change_timer.elapsed() >= 1.0) && client_thread)
	{
		MessageUtils::initPacket(scratch_packet, Protocol::WorldSettingsUpdate);
		connected_world_settings.writeToStream(scratch_packet);
		enqueueMessageToSend(*client_thread, scratch_packet);

		world_settings_locally_dirty = false;
	}



	{
		// Show a decibel level: http://msp.ucsd.edu/techniques/v0.08/book-html/node6.html
		// cur_level = 0.01 gives log_10(0.01 / 0.01) = 0.
		// cur_level = 1 gives log_10(1 / 0.01) = 2.  We want to map this to 1 so multiply by 0.5.
		const float a_0 = 1.0e-2f;
		const float d = 0.5f * std::log10(mic_read_status.cur_level / a_0);
		const float display_level = myClamp(d, 0.f, 1.f);
		gesture_ui.setCurrentMicLevel(mic_read_status.cur_level, display_level);
	}

	
	if(frame_num % 8 == 0)
		checkForAudioRangeChanges();

	if(terrain_system.nonNull())
		terrain_system->updateCampos(this->cam_controller.getPosition(), stack_allocator);

	if(terrain_mask_painting_enabled)
	{
		TerrainEditor* editor = getOrCreateTerrainEditor();
		if(editor)
		{
			// While not mid-stroke, CTRL selects add mode and ALT selects remove mode, shown by the brush cursor colour.
			if(!editor->isStrokeActive() && (mouse_cursor_state.ctrl_key_down || mouse_cursor_state.alt_key_down))
				terrain_mask_brush.target_value = mouse_cursor_state.ctrl_key_down ? 1.f : 0.f;
			const bool paint_mode_active = editor->isStrokeActive() || mouse_cursor_state.ctrl_key_down || mouse_cursor_state.alt_key_down;

			// Update the brush cursor every frame, since the camera may move while the mouse is still.
			if(ui_interface->isCursorHidden())
				editor->hideCursor();
			else
				editor->updateCursor(cam_controller.getPosition().toVec4fPoint(), getDirForPixelTrace(mouse_cursor_state.cursor_pos.x, mouse_cursor_state.cursor_pos.y), terrain_mask_brush, paint_mode_active);

			editor->think(terrain_mask_brush, (float)dt);
		}
	}

	if(terrain_decal_manager.nonNull())
		terrain_decal_manager->think((float)dt);
	if(snow_track_map)
		snow_track_map->think(cam_controller.getPosition(), /*snow enabled=*/opengl_engine->isSnowDrawnInScene(*opengl_engine->getCurrentScene()));
	if(particle_manager.nonNull())
		particle_manager->think((float)dt);

	if(opengl_engine.nonNull())
	{
		opengl_engine->getCurrentScene()->wind_strength = (float)(0.25 * (1.0 + std::sin(global_time * 0.1234) + std::sin(global_time * 0.23543)));
	}


	assert(arena_allocator.currentOffset() == 0);
	arena_allocator.clear();

	frame_num++;
}


void GUIClient::setGLWidgetContextAsCurrent()
{
	ui_interface->setGLWidgetContextAsCurrent();
}


Vec2i GUIClient::getGlWidgetPosInGlobalSpace()
{
	return ui_interface->getGlWidgetPosInGlobalSpace();
}


void GUIClient::webViewDataLinkHovered(const std::string& text)
{
	ui_interface->webViewDataLinkHovered(text);
}


void GUIClient::updateParcelGraphics()
{
	// Update parcel graphics and physics models that have been marked as from-server-dirty based on incoming network messages from server.
	try
	{
		PERFORMANCEAPI_INSTRUMENT("parcel graphics");
		ZoneScopedN("parcel graphics"); // Tracy profiler

		Lock lock(this->world_state->mutex);

		for(auto it = this->world_state->dirty_from_remote_parcels.begin(); it != this->world_state->dirty_from_remote_parcels.end(); ++it)
		{
			Parcel* parcel = it->getPointer();
			if(parcel->from_remote_dirty)
			{
				if(parcel->state == Parcel::State_Dead)
				{
					print("Removing Parcel.");
					
					// Remove any OpenGL object for it
					checkRemoveObAndSetRefToNull(opengl_engine, parcel->opengl_engine_ob);
					
					// Remove physics object
					checkRemoveObAndSetRefToNull(physics_world, parcel->physics_object);

					this->world_state->parcels.erase(parcel->id);
				}
				else
				{
					const Vec4f aabb_min((float)parcel->aabb_min.x, (float)parcel->aabb_min.y, (float)parcel->aabb_min.z, 1.0f);
					const Vec4f aabb_max((float)parcel->aabb_max.x, (float)parcel->aabb_max.y, (float)parcel->aabb_max.z, 1.0f);

					if(ui_interface->isShowParcelsEnabled())
					{
						if(parcel->opengl_engine_ob.isNull())
						{
							// Make OpenGL model for parcel:
							const bool write_perms = parcel->userHasWritePerms(this->logged_in_user_id);

							bool use_write_perms = write_perms;
							if(ui_interface->inScreenshotTakingMode()) // If we are in screenshot-taking mode, don't highlight writable parcels.
								use_write_perms = false;

							parcel->opengl_engine_ob = parcel->makeOpenGLObject(opengl_engine, use_write_perms);
							parcel->opengl_engine_ob->materials[0].shader_prog = this->parcel_shader_prog;
							parcel->opengl_engine_ob->materials[0].auto_assign_shader = false;
							opengl_engine->addObject(parcel->opengl_engine_ob);

							// Make physics object for parcel:
							assert(parcel->physics_object.isNull());
							parcel->physics_object = parcel->makePhysicsObject(this->parcel_cube_shape);
							physics_world->addObject(parcel->physics_object);
						}
						else // else if opengl ob is not null:
						{
							// Update transform for object in OpenGL engine.  See OpenGLEngine::makeAABBObject() for transform details.
							//const Vec4f span = aabb_max - aabb_min;
							//parcel->opengl_engine_ob->ob_to_world_matrix.setColumn(0, Vec4f(span[0], 0, 0, 0));
							//parcel->opengl_engine_ob->ob_to_world_matrix.setColumn(1, Vec4f(0, span[1], 0, 0));
							//parcel->opengl_engine_ob->ob_to_world_matrix.setColumn(2, Vec4f(0, 0, span[2], 0));
							//parcel->opengl_engine_ob->ob_to_world_matrix.setColumn(3, aabb_min); // set origin
							//opengl_engine->updateObjectTransformData(*parcel->opengl_engine_ob);
							//
							//// Update in physics engine
							//parcel->physics_object->ob_to_world = parcel->opengl_engine_ob->ob_to_world_matrix;
							//physics_world->updateObjectTransformData(*parcel->physics_object);
						}
					}

					// If we want to move to this parcel based on the URL entered:
					if(this->url_parcel_uid == (int)parcel->id.value())
					{
						cam_controller.setFirstAndThirdPersonPositions(parcel->getVisitPosition());
						player_physics.setEyePosition(parcel->getVisitPosition());
						this->url_parcel_uid = -1;

						showInfoNotification("Jumped to parcel " + parcel->id.toString());
					}


					parcel->from_remote_dirty = false;
				}
			} // end if(parcel->from_remote_dirty)
		}

		this->world_state->dirty_from_remote_parcels.clear();
	}
	catch(glare::Exception& e)
	{
		print("Error while updating parcel graphics: " + e.what());
	}
}


void GUIClient::assignLODChunkSubMeshPlaceholderToOb(const LODChunk* chunk, WorldObject* const ob)
{
	assert(chunk->graphics_ob);
	if(!ob->opengl_engine_ob && !BitUtils::isBitSet(ob->flags, WorldObject::EXCLUDE_FROM_LOD_CHUNK_MESH))
	{
		// We will use part of the chunk geometry as the placeholder graphics for this object, while it is loading.
		// Use the sub-range of the indices from the LOD chunk geometry that correspond to this object.
		const bool ob_batch0_nonempty = ob->chunk_batch0_end > ob->chunk_batch0_start;
		const bool ob_batch1_nonempty = ob->chunk_batch1_end > ob->chunk_batch1_start;
		if(ob_batch0_nonempty || ob_batch1_nonempty) // If object has a chunk sub-range set:
		{
			const uint32 index_type_size_B = chunk->graphics_ob->mesh_data->getIndexTypeSize();

			runtimeCheck(chunk->graphics_ob->mesh_data->batches.size() >= 1);
			const size_t chunk_batch_0_start_index = chunk->graphics_ob->mesh_data->batches[0].prim_start_offset_B / index_type_size_B;
			const size_t chunk_batch_0_end_index   = chunk_batch_0_start_index + chunk->graphics_ob->mesh_data->batches[0].num_indices;

			const size_t chunk_batch_1_start_index = (chunk->graphics_ob->mesh_data->batches.size() >= 2) ? (chunk->graphics_ob->mesh_data->batches[1].prim_start_offset_B / index_type_size_B) : 0;
			const size_t chunk_batch_1_end_index   = (chunk->graphics_ob->mesh_data->batches.size() >= 2) ? (chunk_batch_1_start_index + chunk->graphics_ob->mesh_data->batches[1].num_indices) : 0;

			// If the object sub-chunk vertex indices ranges are valid (e.g. in bounds of original chunk mesh): (Note that an empty range is considered valid)
			const bool batch0_valid = !ob_batch0_nonempty || ((ob->chunk_batch0_start >= chunk_batch_0_start_index) && (ob->chunk_batch0_end <= chunk_batch_0_end_index));
			const bool batch1_valid = !ob_batch1_nonempty || ((ob->chunk_batch1_start >= chunk_batch_1_start_index) && (ob->chunk_batch1_end <= chunk_batch_1_end_index));

			if(batch0_valid && batch1_valid)
			{
				ob->opengl_engine_ob = opengl_engine->allocateObject();
				ob->opengl_engine_ob->mesh_data = chunk->graphics_ob->mesh_data; // Share the chunk's mesh data
				ob->opengl_engine_ob->ob_to_world_matrix = Matrix4f::identity();
						
				ob->opengl_engine_ob->materials = chunk->graphics_ob->materials;

				int new_num_batches = 0;
				if(ob->chunk_batch0_end > ob->chunk_batch0_start) // If batch 0 range is non-empty:
					new_num_batches++;
				if(ob->chunk_batch1_end > ob->chunk_batch1_start) // If batch 1 range is non-empty:
					new_num_batches++;
				assert(new_num_batches > 0);

				ob->opengl_engine_ob->use_batches.resizeNoCopy(new_num_batches);

				if(ob_batch0_nonempty) // If batch 0 range is non-empty:
				{
					ob->opengl_engine_ob->use_batches[0].material_index = 0;
					ob->opengl_engine_ob->use_batches[0].prim_start_offset_B = ob->chunk_batch0_start * index_type_size_B;
					ob->opengl_engine_ob->use_batches[0].num_indices         = ob->chunk_batch0_end - ob->chunk_batch0_start;
				}

				if(ob_batch1_nonempty) // If batch 1 range is non-empty:
				{
					ob->opengl_engine_ob->use_batches.back().material_index = 1;
					ob->opengl_engine_ob->use_batches.back().prim_start_offset_B = ob->chunk_batch1_start * index_type_size_B;
					ob->opengl_engine_ob->use_batches.back().num_indices         = ob->chunk_batch1_end - ob->chunk_batch1_start;
				}

				opengl_engine->addObject(ob->opengl_engine_ob);

				ob->using_placeholder_model = true;
			}
			else
			{
				// conPrint("ERROR: invalid chunk sub-range");
			}
		}
	}
}


static inline Vec4i chunkCoordsVec4iForObCentroid(const Vec4f& centroid)
{
	return floorToVec4i(centroid * Vec4f(recip_chunk_w));
}


void GUIClient::updateLODChunkGraphics()
{
	const Vec4f campos = this->cam_controller.getPosition().toVec4fPoint();

	Lock lock(this->world_state->mutex);
	
	// Set chunk visibility based on distance from camera
	for(auto it = world_state->lod_chunks.begin(); it != world_state->lod_chunks.end(); ++it)
	{
		LODChunk* chunk = it->second.ptr();
		if(chunk->graphics_ob)
		{
			const bool should_show = shouldDisplayLODChunk(chunk->coords, campos, lod_chunk_dist_threshold2);
			if(!should_show)
			{
				// Hide the chunk graphics object
				if(chunk->graphics_ob_in_engine)
				{
					opengl_engine->removeObject(chunk->graphics_ob);

					if(chunk->diagnostics_gl_ob)
						opengl_engine->removeObject(chunk->diagnostics_gl_ob);

					chunk->graphics_ob_in_engine = false;

					// Iterate over all objects, if they are in the chunk we just hid, then assign chunk placeholder sub-meshes to them.
					{
						//Timer timer;
						const Vec4i chunk_coords = Vec4i(chunk->coords.x, chunk->coords.y, chunk->coords.z, 0);

						glare::FastIterMapValueInfo<UID, WorldObjectRef>* const objects_data = this->world_state->objects.vector.data();
						const size_t objects_size                                            = this->world_state->objects.vector.size();

						for(size_t i = 0; i<objects_size; ++i)
						{
							if(i + 16 < objects_size)
								_mm_prefetch((const char*)(&objects_data[i + 16].value->centroid_ws), _MM_HINT_T0);

							WorldObject* const ob = objects_data[i].value.ptr();

							// Get the chunk this object is in, if any
							const Vec4f centroid = ob->getCentroidWS();
							const Vec4i ob_chunk_coords = chunkCoordsVec4iForObCentroid(centroid);
							if(ob_chunk_coords == chunk_coords)
								assignLODChunkSubMeshPlaceholderToOb(chunk, ob);
						}
						//conPrint("updateLODChunkGraphics(): assigning chunk placeholders took " + timer.elapsedStringMS());
					}
				}
			}
			else
			{
				// Show the chunk graphics object
				if(!chunk->graphics_ob_in_engine)
				{
					if(this->draw_chunks)
						opengl_engine->addObject(chunk->graphics_ob);

					if(chunk->diagnostics_gl_ob)
						opengl_engine->addObject(chunk->diagnostics_gl_ob);

					chunk->graphics_ob_in_engine = true;
				}
			}
		}
	}



	// Update LOD chunk graphics that have been marked as from-server-dirty based on incoming network messages from server.
	try
	{
		ZoneScopedN("LODChunk graphics"); // Tracy profiler

		for(auto it = this->world_state->dirty_from_remote_lod_chunks.begin(); it != this->world_state->dirty_from_remote_lod_chunks.end(); ++it)
		{
			LODChunk* chunk = it->getPointer();

			const Vec4f centroid_ws((chunk->coords.x + 0.5f) * chunk_w, (chunk->coords.y + 0.5f) * chunk_w, 0.f, 1.f);

			URLString use_mesh_url;
			if(!chunk->getMeshURL().empty())
				use_mesh_url = chunk->computeMeshURL(this->server_has_optimised_meshes, this->server_opt_mesh_version);

			if(!use_mesh_url.empty())
			{
				DownloadingResourceInfo info;
				info.pos = Vec3d(centroid_ws);
				info.size_factor = LoadItemQueueItem::sizeFactorForAABBWS(chunk_w, /*importance_factor=*/1.f);
				info.build_physics_ob = false;
				info.used_by_other = true;
				startDownloadingResource(use_mesh_url, centroid_ws, chunk_w, info);

				this->loading_mesh_URL_to_chunk_coords_map[use_mesh_url] = chunk->coords; // Loading will begin when mesh is downloaded, so set this now.
			}

			if(!chunk->combined_array_texture_url.empty())
			{
				DownloadingResourceInfo info;
				info.pos = Vec3d(centroid_ws);
				info.size_factor = LoadItemQueueItem::sizeFactorForAABBWS(chunk_w, /*importance_factor=*/1.f);
				info.used_by_other = true;
				startDownloadingResource(chunk->combined_array_texture_url, centroid_ws, chunk_w, info);
			}

			//----------------------------- Start loading model and texture, if the resource is already present on disk -----------------------------
			if(!use_mesh_url.empty())
			{
				ResourceRef resource = this->resource_manager->getExistingResourceForURL(use_mesh_url);
				if(resource && (resource->getState() == Resource::State_Present))
				{
					const std::string path = resource_manager->getLocalAbsPathForResource(*resource);

					Reference<LoadModelTask> load_model_task = new LoadModelTask();
					
					load_model_task->resource = resource;
					load_model_task->lod_model_url = use_mesh_url;
					load_model_task->model_lod_level = 0;
					load_model_task->opengl_engine = this->opengl_engine;
					load_model_task->result_msg_queue = &this->msg_queue;
					load_model_task->resource_manager = resource_manager;
					load_model_task->build_physics_ob = false;
					load_model_task->physics_shape_type = PhysicsObject::ShapeType_tri_mesh; // not used
					load_model_task->worker_allocator = worker_allocator;
					load_model_task->upload_thread = opengl_upload_thread;

					const LoadItemQueueKey queue_key(use_mesh_url, LoadItemQueueKey::Type_Model, PhysicsObject::ShapeType_tri_mesh);
					load_item_queue.enqueueItem(queue_key, centroid_ws, chunk_w, 
						load_model_task, 
						/*max_dist_for_ob_lod_level=*/std::numeric_limits<float>::max(), /*importance_factor=*/1.f);
				}
			}


			// Discard any staged combined array texture from a previous update of this chunk that we are now superseding.
			chunk->loading_combined_array_texture = NULL;
			chunk->loading_combined_array_texture_path.clear();

			if(!chunk->combined_array_texture_url.empty())
			{
				this->loading_texture_URL_to_chunk_coords_map[chunk->combined_array_texture_url] = chunk->coords;

				ResourceRef resource = this->resource_manager->getOrCreateResourceForURL(chunk->combined_array_texture_url);
				
				const OpenGLTextureKey path = OpenGLTextureKey(resource_manager->getLocalAbsPathForResource(*resource));
				chunk->loading_combined_array_texture_path = path; // Becomes combined_array_texture_path when the new graphics object is swapped in.

				if(resource->getState() == Resource::State_Present)
				{
					TextureParams tex_params;
					const LoadItemQueueKey queue_key(chunk->combined_array_texture_url, LoadItemQueueKey::Type_Texture);
					load_item_queue.enqueueItem(queue_key, centroid_ws, chunk_w, 
						new LoadTextureTask(opengl_engine, resource_manager, &this->msg_queue, path, resource, tex_params, /*is terrain map=*/false, worker_allocator, texture_loaded_msg_allocator, opengl_upload_thread, getMaxTextureDim()), 
						/*max_dist_for_ob_lod_level=*/std::numeric_limits<float>::max(), /*importance_factor=*/1.f);
				}
			}

			if(LOD_CHUNK_SUPPORT)
				this->server_using_lod_chunks = true;
		}

		this->world_state->dirty_from_remote_lod_chunks.clear();
	}
	catch(glare::Exception& e)
	{
		print("Error while updating LODChunk graphics: " + e.what());
	}
}


// Make the graphics object that has been built in chunk->loading_graphics_ob the displayed graphics object for the chunk, removing any existing one.
void GUIClient::swapInLoadedLODChunkGraphics(LODChunk* chunk)
{
	assert(chunk->loading_graphics_ob.nonNull());
	if(chunk->loading_graphics_ob.isNull())
		return;

	// Only re-add the diagnostics object below if it is currently being displayed.  Note that diagnostics_gl_ob is left non-null when the LOD chunk diagnostics
	// visualisation is turned off, so its non-nullness alone doesn't mean it should be shown.
	const bool diagnostics_ob_in_engine = chunk->diagnostics_gl_ob.nonNull() && opengl_engine->isObjectAdded(chunk->diagnostics_gl_ob);

	if(chunk->graphics_ob && chunk->graphics_ob_in_engine)
	{
		opengl_engine->removeObject(chunk->graphics_ob);

		if(diagnostics_ob_in_engine)
			opengl_engine->removeObject(chunk->diagnostics_gl_ob);
	}
	chunk->graphics_ob_in_engine = false;

	chunk->graphics_ob                 = chunk->loading_graphics_ob;
	chunk->mesh_manager_data           = chunk->loading_mesh_manager_data; // Dropping the reference to the previous mesh data calls meshDataBecameUnused() on it.
	chunk->combined_array_texture_path = chunk->loading_combined_array_texture_path;

	chunk->loading_graphics_ob = NULL;
	chunk->loading_mesh_manager_data = NULL;
	chunk->loading_combined_array_texture = NULL;
	chunk->loading_combined_array_texture_path.clear();

	const Vec4f campos = this->cam_controller.getPosition().toVec4fPoint();
	if(shouldDisplayLODChunk(chunk->coords, campos, lod_chunk_dist_threshold2))
	{
		opengl_engine->addObject(chunk->graphics_ob);

		if(diagnostics_ob_in_engine)
			opengl_engine->addObject(chunk->diagnostics_gl_ob);

		chunk->graphics_ob_in_engine = true;
	}
}


void GUIClient::handleLODChunkMeshLoaded(const URLString& mesh_URL, Reference<MeshData> mesh_data, WorldStateLock& lock)
{
	auto loading_res = loading_mesh_URL_to_chunk_coords_map.find(mesh_URL);
	if(loading_res != loading_mesh_URL_to_chunk_coords_map.end())
	{
		const Vec3i chunk_coords = loading_res->second;

		// Look up chunk
		auto chunk_res = world_state->lod_chunks.find(chunk_coords);
		if(chunk_res != world_state->lod_chunks.end())
		{
			LODChunk* chunk = chunk_res->second.ptr();

			// If the chunk has been rebuilt on the server since this mesh load was started, this is a stale load of a previous chunk mesh, so ignore it.
			if(mesh_URL != chunk->computeMeshURL(this->server_has_optimised_meshes, this->server_opt_mesh_version))
				return;

			// If we are already displaying graphics for this chunk, then this is a rebuilt chunk mesh.  In that case keep displaying the existing
			// graphics_ob until the new combined array texture has loaded as well, so the chunk doesn't flash untextured.
			const bool building_replacement = chunk->graphics_ob.nonNull();

			try
			{
				{
					GLObjectRef new_graphics_ob;

					mesh_data->meshDataBecameUsed();
					chunk->loading_mesh_manager_data = mesh_data;// Hang on to a reference to the mesh data, so when object-uses of it are removed, it can be removed from the MeshManager with meshDataBecameUnused().

					new_graphics_ob = opengl_engine->allocateObject();
					new_graphics_ob->mesh_data = mesh_data->gl_meshdata;
					new_graphics_ob->ob_to_world_matrix = Matrix4f::identity();

					new_graphics_ob->materials.resize(myMax<size_t>(1, mesh_data->gl_meshdata->num_materials_referenced));
					new_graphics_ob->materials[0].combined = true;

					const OpenGLTextureKey& use_array_texture_path = chunk->loading_combined_array_texture_path;

					// The combined array texture may have finished loading before the mesh did, in which case handleLODChunkTextureLoaded() will have stored it in
					// loading_combined_array_texture.  If not, it may still be loaded in the OpenGL engine, e.g. if the rebuilt chunk uses the same texture as before.
					if(chunk->loading_combined_array_texture.isNull() && !use_array_texture_path.empty())
						chunk->loading_combined_array_texture = opengl_engine->getTextureIfLoaded(use_array_texture_path);

					new_graphics_ob->materials[0].combined_array_texture = this->default_array_tex;
					if(chunk->loading_combined_array_texture)
					{
						if(chunk->loading_combined_array_texture->getTextureTarget() != GL_TEXTURE_2D_ARRAY)
							conPrint("Error, loaded chunk combined texture is not a GL_TEXTURE_2D_ARRAY (path: " + std::string(use_array_texture_path) + ")");

						new_graphics_ob->materials[0].combined_array_texture = chunk->loading_combined_array_texture;
					}

					// If the chunk has no combined array texture, treat it as loaded, so we don't wait for it below.
					const bool array_texture_loaded = use_array_texture_path.empty() || chunk->loading_combined_array_texture.nonNull();


				
					//--------------------------- Get decompressed mat info ---------------------------
					const uint64 decompressed_size = ZSTD_getFrameContentSize(chunk->compressed_mat_info.data(), chunk->compressed_mat_info.size());
					if(decompressed_size == ZSTD_CONTENTSIZE_UNKNOWN || decompressed_size == ZSTD_CONTENTSIZE_ERROR)
						throw glare::Exception(std::string("ZSTD_getFrameContentSize failed: ") + ZSTD_getErrorName(decompressed_size));

					// sanity check size
					if(decompressed_size > 1000000)
						throw glare::Exception("Invalid decompressed mat info size.");

					js::Vector<uint8> decompressed(decompressed_size);

					const size_t res = ZSTD_decompress(/*dest=*/decompressed.begin(), /*dest capacity=*/decompressed.size(), /*src=*/chunk->compressed_mat_info.data(), /*compressed size=*/chunk->compressed_mat_info.size());
					if(ZSTD_isError(res))
						throw glare::Exception(std::string("Decompression of index buffer failed: ") + ZSTD_getErrorName(res));
					//-------------------------------------------------------------------------------

					const size_t num_floats = decompressed.size() / sizeof(float);
					checkProperty(num_floats > 0, "invalid mat_info num floats");
					checkProperty((num_floats % 12) == 0, "invalid mat_info num floats");

					ImageMapFloatRef map = new ImageMapFloat(128, /*height=*/Maths::roundedUpDivide<size_t>(num_floats, 128), /*N=*/1, /*allocator=*/NULL);

					std::memcpy(map->getData(), decompressed.data(), decompressed.dataSizeBytes());

					TextureParams mat_info_tex_params;
					mat_info_tex_params.allow_compression = false;
					mat_info_tex_params.use_sRGB = false;
					mat_info_tex_params.filtering = OpenGLTexture::Filtering::Filtering_Nearest;
					mat_info_tex_params.use_mipmaps = false;

					// Hash data to get a unique texture key
					const uint64 hash = XXH64(decompressed.data(), decompressed.size(), /*seed=*/1);

					const OpenGLTextureKey use_mat_info_path = OpenGLTextureKey("mat_info_") + OpenGLTextureKey(toString(hash));
					new_graphics_ob->materials[0].backface_albedo_texture = opengl_engine->getOrLoadOpenGLTextureForMap2D(use_mat_info_path, *map, mat_info_tex_params);
					if(opengl_engine->runningInRenderDoc())
						new_graphics_ob->materials[0].backface_albedo_texture->setDebugName(std::string(use_mat_info_path));

					if(new_graphics_ob->materials.size() >= 2)
					{
						new_graphics_ob->materials[1].combined = true;
						new_graphics_ob->materials[1].transparent = true;
					}

					chunk->loading_graphics_ob = new_graphics_ob;

					// If we don't have existing graphics for this chunk, show the new object right away, even if the combined array texture hasn't loaded yet
					// (it will be assigned by handleLODChunkTextureLoaded() when it arrives).  Otherwise wait for the texture, so we don't replace the
					// currently displayed chunk graphics with an untextured object.
					if(!building_replacement || array_texture_loaded)
						swapInLoadedLODChunkGraphics(chunk);
				}
			}
			catch(glare::Exception& e)
			{
				conPrint("Error while loading LOD chunk graphics: " + e.what());
			}
		}
	}
}


void GUIClient::playFootstepSound(const Vec4f& pos)
{
	const bool snow_enabled = opengl_engine && opengl_engine->isSnowDrawnInScene(*opengl_engine->getCurrentScene());
	const int rnd_src_i = rng.nextUInt(4);
	audio_engine.playOneShotSound(resources_dir_path + "/sounds/" + (snow_enabled ? "footstep_snow_mono" : "footstep_mono") + toString(rnd_src_i) + ".wav", pos);
}


// Update avatar graphics (transform, animation pose etc.) for all avatars.
void GUIClient::updateAvatarGraphics(double cur_time, double dt, const Vec3d& our_cam_angles, bool our_move_impulse_zero)
{
	// Update avatar graphics
	temp_av_positions.clear();
	if(world_state.nonNull())
	{
		PERFORMANCEAPI_INSTRUMENT("avatar graphics");
		ZoneScopedN("avatar graphics"); // Tracy profiler

		try
		{
			WorldStateLock lock(this->world_state->mutex);

			for(auto it = this->world_state->avatars.begin(); it != this->world_state->avatars.end();)
			{
				Avatar* avatar = it->second.getPointer();
				const bool our_avatar = avatar->isOurAvatar();

				if(avatar->state == Avatar::State_Dead)
				{
					print("Removing avatar.");

					ui_interface->appendChatMessage("<i><span style=\"color:rgb(" + 
						toString(avatar->name_colour.r * 255) + ", " + toString(avatar->name_colour.g * 255) + ", " + toString(avatar->name_colour.b * 255) + ")\">" + 
						web::Escaping::HTMLEscape(avatar->getUseName()) + "</span> left.</i>");

					chat_ui.appendMessage(avatar->getUseName(), avatar->name_colour, " left.");

					// If the avatar was in a vehicle, take it out, so that the vehicle controller doesn't stay occupied.
					if(avatar->entered_vehicle.nonNull() && (avatar->pending_vehicle_transition != Avatar::EnterVehicle)) // If the transition is still pending, userEnteredVehicle() hasn't been called.
					{
						const auto controller_res = vehicle_controllers.find(avatar->entered_vehicle.ptr());
						if(controller_res != vehicle_controllers.end())
							controller_res->second->userExitedVehicle(avatar->vehicle_seat_index);
						avatar->entered_vehicle = NULL;
					}

					// Remove any OpenGL object for it
					avatar->graphics.destroy(*opengl_engine, *physics_world, /*destroy gear models=*/true);

					// Remove nametag OpenGL object
					checkRemoveObAndSetRefToNull(opengl_engine, avatar->nametag_gl_ob);
					checkRemoveObAndSetRefToNull(opengl_engine, avatar->speaker_gl_ob);

					hud_ui.removeMarkerForAvatar(avatar); // Remove any marker for the avatar from the HUD
					if(minimap)
						minimap->removeMarkerForAvatar(avatar); // Remove any marker for the avatar from the minimap

					// Remove avatar from avatar map
					auto old_avatar_iterator = it;
					it++;
					this->world_state->avatars.erase(old_avatar_iterator);

					ui_interface->updateOnlineUsersList();

					world_state->avatars_changed = 1;
				}
				else
				{
					bool reload_opengl_model = false; // load or reload model?

					if(avatar->state == Avatar::State_JustCreated)
					{
						enableMaterialisationEffectOnAvatar(*avatar); // Enable materialisation effect before we call loadModelForAvatar() below.

						//// Add audio source for voice chat
						//if(!our_avatar)
						//{
						//	avatar->audio_source = new glare::AudioSource();
						//	avatar->audio_source->type = glare::AudioSource::SourceType_Streaming;
						//	avatar->audio_source->pos = avatar->pos.toVec4fPoint();

						//	audio_engine.addSource(avatar->audio_source);
						//}
					}

					if(avatar->other_dirty)
					{
						reload_opengl_model = true;

						ui_interface->updateOnlineUsersList();
					}

					if((cam_controller.thirdPersonEnabled() || !our_avatar) && reload_opengl_model) // Don't load graphics for our avatar unless we are in third-person cam view mode
					{
						print("(Re)Loading avatar model. model URL: " + toStdString(avatar->avatar_settings.model_url) + ", Avatar name: " + avatar->name);

						// Remove any existing model and nametag
						avatar->graphics.destroy(*opengl_engine, *physics_world, /*destroy gear models=*/true);
						
						checkRemoveObAndSetRefToNull(opengl_engine, avatar->nametag_gl_ob); // Remove nametag ob
						checkRemoveObAndSetRefToNull(opengl_engine, avatar->speaker_gl_ob);

						hud_ui.removeMarkerForAvatar(avatar); // Remove any marker for the avatar from the HUD
						if(minimap)
							minimap->removeMarkerForAvatar(avatar); // Remove any marker for the avatar from the minimap

						print("Adding Avatar to OpenGL Engine, UID " + toString(avatar->uid.value()));

						loadModelForAvatar(avatar);

						if(!our_avatar)
						{
							// Add nametag object for avatar
							avatar->nametag_gl_ob = makeNameTagGLObject(avatar->getUseName());

							// Set transform to be above avatar.  This transform will be updated later.
							avatar->nametag_gl_ob->ob_to_world_matrix = Matrix4f::translationMatrix(avatar->pos.toVec4fVector());

							avatar->nametag_gl_ob->draw_snow = false;
							opengl_engine->addObject(avatar->nametag_gl_ob); // Add to 3d engine

							// Play entry teleport sound
							audio_engine.playOneShotSound(resources_dir_path + "/sounds/462089__newagesoup__ethereal-woosh_normalised_mono.mp3", avatar->pos.toVec4fVector());
						}
					} // End if reload_opengl_model


					// Update transform if we have an avatar or placeholder OpenGL model.
					Vec3d pos;
					Vec3f rotation;
					avatar->getInterpolatedTransform(cur_time, pos, rotation);

					bool use_xyplane_speed_rel_ground_override = false;
					float xyplane_speed_rel_ground_override = 0;

					// Override some variables for our avatar:
					if(our_avatar)
					{
						pos = cam_controller.getFirstPersonPosition();
						rotation = Vec3f(0, (float)our_cam_angles.y, (float)our_cam_angles.x);

						use_xyplane_speed_rel_ground_override = true;
						xyplane_speed_rel_ground_override = player_physics.getLastXYPlaneVelRelativeToGround().length();

						avatar->anim_state = 
							(player_physics.onGroundRecently() ? 0 : AvatarGraphics::ANIM_STATE_IN_AIR) | 
							(player_physics.flyModeEnabled() ? AvatarGraphics::ANIM_STATE_FLYING : 0) | 
							(our_move_impulse_zero ? AvatarGraphics::ANIM_STATE_MOVE_IMPULSE_ZERO : 0);
					}

					{
						// Seat to world = object to world * seat to object
						PoseConstraint pose_constraint;
						pose_constraint.sitting = false;
						if(our_avatar)
						{
							// Handle seat sitting
							if(seat_sitting_on.nonNull())
							{
								// Compute seat transform without scale (like vehicles do) to prevent avatar squashing
								Matrix4f ob_to_world = Matrix4f::rotationMatrix(normalise(seat_sitting_on->axis.toVec4fVector()), seat_sitting_on->angle);
								ob_to_world.setColumn(3, Vec4f((float)seat_sitting_on->pos.x, (float)seat_sitting_on->pos.y, (float)seat_sitting_on->pos.z, 1.f) + seat_sitting_on->translation);
								pose_constraint.sitting = true;
								pose_constraint.seat_to_world = ob_to_world * Matrix4f::translationMatrix(0.0f, -0.1f, 0.1f);
								pose_constraint.upper_leg_rot_angle = seat_sitting_on->type_data.seat_data.upper_leg_angle;
								pose_constraint.lower_leg_rot_angle = -std::fabs(seat_sitting_on->type_data.seat_data.lower_leg_angle);
								pose_constraint.arm_down_angle = seat_sitting_on->type_data.seat_data.upper_arm_angle;
								pose_constraint.arm_out_angle = 0.55f;
								// Use default values for other pose parameters
								pose_constraint.model_to_y_forwards_rot_1 = Quatf::identity();
								pose_constraint.model_to_y_forwards_rot_2 = Quatf::identity();
								pose_constraint.upper_body_rot_angle = 0.15f;
								pose_constraint.upper_leg_rot_around_thigh_bone_angle = 0.0f;
								pose_constraint.upper_leg_apart_angle = 0.15f;
								pose_constraint.lower_leg_apart_angle = 0.0f;
								pose_constraint.rotate_foot_out_angle = 0.0f;
								pose_constraint.upper_arm_shoulder_lift_angle = 0.0f;
								pose_constraint.lower_arm_up_angle = seat_sitting_on->type_data.seat_data.lower_arm_angle;
								const float k_disable_ik = std::numeric_limits<float>::quiet_NaN();
								pose_constraint.left_hand_hold_point_ws = Vec4f(k_disable_ik, 0, 0, 1);
								pose_constraint.right_hand_hold_point_ws = Vec4f(k_disable_ik, 0, 0, 1);
							}
							else if(vehicle_controller_inside.nonNull())
							{
								if(cur_seat_index < vehicle_controller_inside->getSettings().seat_settings.size())
								{
									// If we are driving the vehicle, use local physics transform, otherwise use smoothed network transformation, so that the avatar position is consistent with the vehicle model.
									const bool use_smoothed_network_transform = cur_seat_index != 0;
									const Matrix4f ob_to_world = vehicle_controller_inside->getObjectToWorldTransformNoScale(*this->physics_world, use_smoothed_network_transform);
									pose_constraint.sitting = true;
									pose_constraint.seat_to_world							= vehicle_controller_inside->getSeatToWorldTransformNoScale(*this->physics_world, cur_seat_index, use_smoothed_network_transform);
									pose_constraint.model_to_y_forwards_rot_1				= vehicle_controller_inside->getSettings().model_to_y_forwards_rot_1;
									pose_constraint.model_to_y_forwards_rot_2				= vehicle_controller_inside->getSettings().model_to_y_forwards_rot_2;
									pose_constraint.upper_body_rot_angle					= vehicle_controller_inside->getSettings().seat_settings[cur_seat_index].upper_body_rot_angle;
									pose_constraint.upper_leg_rot_angle						= vehicle_controller_inside->getSettings().seat_settings[cur_seat_index].upper_leg_rot_angle;
									pose_constraint.upper_leg_rot_around_thigh_bone_angle	= vehicle_controller_inside->getSettings().seat_settings[cur_seat_index].upper_leg_rot_around_thigh_bone_angle;
									pose_constraint.upper_leg_apart_angle					= vehicle_controller_inside->getSettings().seat_settings[cur_seat_index].upper_leg_apart_angle;
									pose_constraint.lower_leg_rot_angle						= vehicle_controller_inside->getSettings().seat_settings[cur_seat_index].lower_leg_rot_angle;
									pose_constraint.lower_leg_apart_angle					= vehicle_controller_inside->getSettings().seat_settings[cur_seat_index].lower_leg_apart_angle;
									pose_constraint.rotate_foot_out_angle					= vehicle_controller_inside->getSettings().seat_settings[cur_seat_index].rotate_foot_out_angle;
									pose_constraint.arm_down_angle							= vehicle_controller_inside->getSettings().seat_settings[cur_seat_index].arm_down_angle;
									pose_constraint.arm_out_angle							= vehicle_controller_inside->getSettings().seat_settings[cur_seat_index].arm_out_angle;
									pose_constraint.upper_arm_shoulder_lift_angle			= vehicle_controller_inside->getSettings().seat_settings[cur_seat_index].upper_arm_shoulder_lift_angle;
									pose_constraint.lower_arm_up_angle						= vehicle_controller_inside->getSettings().seat_settings[cur_seat_index].lower_arm_up_angle;
									pose_constraint.left_hand_hold_point_ws					= ob_to_world * vehicle_controller_inside->getSettings().seat_settings[cur_seat_index].left_hand_hold_point_os;
									pose_constraint.right_hand_hold_point_ws				= ob_to_world * vehicle_controller_inside->getSettings().seat_settings[cur_seat_index].right_hand_hold_point_os;
									vehicle_controller_inside->updateRiderPose(pose_constraint);
								}
								else
								{
									assert(0); // Invalid seat index
								}
							}
						}
						else
						{
							// Handle seat sitting transitions
							if(avatar->pending_seat_transition == Avatar::SitOnSeat)
							{
								// Try and find seat object (object may not exist yet as client may not have finished querying it from the server yet)
								auto res = this->world_state->objects.find(avatar->pending_seat_uid);
								if(res != this->world_state->objects.end())
								{
									avatar->sitting_on_seat = res.getValue();
									avatar->pending_seat_transition = Avatar::SeatNoChange;
								}
							}

							// Handle seat sitting pose
							if(avatar->sitting_on_seat.nonNull())
							{
								// Compute seat transform without scale (like vehicles do) to prevent avatar squashing
								Matrix4f ob_to_world = Matrix4f::rotationMatrix(normalise(avatar->sitting_on_seat->axis.toVec4fVector()), avatar->sitting_on_seat->angle);
								ob_to_world.setColumn(3, Vec4f((float)avatar->sitting_on_seat->pos.x, (float)avatar->sitting_on_seat->pos.y, (float)avatar->sitting_on_seat->pos.z, 1.f) + avatar->sitting_on_seat->translation);
								pose_constraint.sitting = true;
								// Use no-scale matrix to prevent avatar squashing, position lower and back
								pose_constraint.seat_to_world = ob_to_world * Matrix4f::translationMatrix(0.0f, -0.1f, 0.1f);
								pose_constraint.upper_leg_rot_angle = avatar->sitting_on_seat->type_data.seat_data.upper_leg_angle;
								pose_constraint.lower_leg_rot_angle = -std::fabs(avatar->sitting_on_seat->type_data.seat_data.lower_leg_angle);
								pose_constraint.arm_down_angle = avatar->sitting_on_seat->type_data.seat_data.upper_arm_angle;
								pose_constraint.arm_out_angle = 0.55f;
								pose_constraint.model_to_y_forwards_rot_1 = Quatf::identity();
								pose_constraint.model_to_y_forwards_rot_2 = Quatf::identity();
								pose_constraint.upper_body_rot_angle = 0.15f;
								pose_constraint.upper_leg_rot_around_thigh_bone_angle = 0.0f;
								pose_constraint.upper_leg_apart_angle = 0.15f;
								pose_constraint.lower_leg_apart_angle = 0.0f;
								pose_constraint.rotate_foot_out_angle = 0.0f;
								pose_constraint.upper_arm_shoulder_lift_angle = 0.0f;
								pose_constraint.lower_arm_up_angle = avatar->sitting_on_seat->type_data.seat_data.lower_arm_angle;
								const float k_disable_ik = std::numeric_limits<float>::quiet_NaN();
								pose_constraint.left_hand_hold_point_ws = Vec4f(k_disable_ik, 0, 0, 1);
								pose_constraint.right_hand_hold_point_ws = Vec4f(k_disable_ik, 0, 0, 1);
							}

							if(avatar->pending_seat_transition == Avatar::GetUpFromSeat)
							{
								// TODO: trigger getUpFromSeat script event

								avatar->sitting_on_seat = nullptr;
								avatar->pending_seat_transition = Avatar::SeatNoChange;
							}

							if(avatar->pending_vehicle_transition == Avatar::EnterVehicle)
							{
								assert(avatar->entered_vehicle.nonNull());
								if(avatar->entered_vehicle.nonNull()) // If the other avatar is, or should be in a vehicle:
								{
									// If the physics object, opengl object and script are all loaded:
									if(avatar->entered_vehicle->physics_object.nonNull() && avatar->entered_vehicle->opengl_engine_ob.nonNull() && avatar->entered_vehicle->vehicle_script.nonNull())
									{
										const auto controller_res = vehicle_controllers.find(avatar->entered_vehicle.ptr());
										if(controller_res == vehicle_controllers.end()) // if there is no vehicle controller for this object :
										{
											// Create Vehicle controller
											Reference<VehiclePhysics> new_controller = createVehicleControllerForScript(avatar->entered_vehicle.ptr());
											vehicle_controllers.insert(std::make_pair(avatar->entered_vehicle.ptr(), new_controller));

											new_controller->userEnteredVehicle(avatar->vehicle_seat_index);

											conPrint("Avatar entered vehicle with new physics controller in seat " + toString(avatar->vehicle_seat_index));
										}
										else // Else if there is already a vehicle controller for the object:
										{
											conPrint("Avatar entered vehicle with existing physics controller in seat " + toString(avatar->vehicle_seat_index));

											VehiclePhysics* controller = controller_res->second.ptr();
											controller->userEnteredVehicle(avatar->vehicle_seat_index);
										}

										// Execute event handlers in any scripts that are listening for the onUserEnteredVehicle event from this object.
										if(avatar->entered_vehicle->event_handlers)
											avatar->entered_vehicle->event_handlers->executeOnUserEnteredVehicleHandlers(avatar->uid, avatar->entered_vehicle->uid, lock);

										avatar->pending_vehicle_transition = Avatar::VehicleNoChange;
									}
								}
							}


							if(avatar->entered_vehicle.nonNull()) // If the other avatar is, or should be in a vehicle:
							{
								const auto controller_res = vehicle_controllers.find(avatar->entered_vehicle.ptr()); // Find a vehicle controller for the avatar 'entered_vehicle' object.
								if(controller_res != vehicle_controllers.end())
								{
									VehiclePhysics* controller = controller_res->second.ptr();

									if(avatar->vehicle_seat_index == 0) // If avatar is driving vehicle:
										controller->last_physics_input_bitflags = avatar->last_physics_input_bitflags; // Pass last physics input flags to the controller.

									if(avatar->vehicle_seat_index < controller->getSettings().seat_settings.size())
									{
										const Matrix4f ob_to_world = controller->getObjectToWorldTransformNoScale(*this->physics_world, /*use_smoothed_network_transform=*/true);
										pose_constraint.sitting = true;
										pose_constraint.seat_to_world							= controller->getSeatToWorldTransformNoScale(*this->physics_world, avatar->vehicle_seat_index, /*use_smoothed_network_transform=*/true);
										pose_constraint.model_to_y_forwards_rot_1				= controller->getSettings().model_to_y_forwards_rot_1;
										pose_constraint.model_to_y_forwards_rot_2				= controller->getSettings().model_to_y_forwards_rot_2;
										pose_constraint.upper_body_rot_angle					= controller->getSettings().seat_settings[avatar->vehicle_seat_index].upper_body_rot_angle;
										pose_constraint.upper_leg_rot_angle						= controller->getSettings().seat_settings[avatar->vehicle_seat_index].upper_leg_rot_angle;
										pose_constraint.upper_leg_rot_around_thigh_bone_angle	= controller->getSettings().seat_settings[avatar->vehicle_seat_index].upper_leg_rot_around_thigh_bone_angle;
										pose_constraint.upper_leg_apart_angle					= controller->getSettings().seat_settings[avatar->vehicle_seat_index].upper_leg_apart_angle;
										pose_constraint.lower_leg_rot_angle						= controller->getSettings().seat_settings[avatar->vehicle_seat_index].lower_leg_rot_angle;
										pose_constraint.lower_leg_apart_angle					= controller->getSettings().seat_settings[avatar->vehicle_seat_index].lower_leg_apart_angle;
										pose_constraint.rotate_foot_out_angle					= controller->getSettings().seat_settings[avatar->vehicle_seat_index].rotate_foot_out_angle;
										pose_constraint.arm_down_angle							= controller->getSettings().seat_settings[avatar->vehicle_seat_index].arm_down_angle;
										pose_constraint.arm_out_angle							= controller->getSettings().seat_settings[avatar->vehicle_seat_index].arm_out_angle;
										pose_constraint.upper_arm_shoulder_lift_angle			= controller->getSettings().seat_settings[avatar->vehicle_seat_index].upper_arm_shoulder_lift_angle;
										pose_constraint.lower_arm_up_angle						= controller->getSettings().seat_settings[avatar->vehicle_seat_index].lower_arm_up_angle;
										pose_constraint.left_hand_hold_point_ws					= ob_to_world * controller->getSettings().seat_settings[avatar->vehicle_seat_index].left_hand_hold_point_os;
										pose_constraint.right_hand_hold_point_ws				= ob_to_world * controller->getSettings().seat_settings[avatar->vehicle_seat_index].right_hand_hold_point_os;
										controller->updateRiderPose(pose_constraint);
									}
									else
									{
										assert(0); // Seat index was invalid.
									}
								}


								if(avatar->pending_vehicle_transition == Avatar::ExitVehicle)
								{
									conPrint("Avatar exited vehicle from seat " + toString(avatar->vehicle_seat_index));
									if(controller_res != vehicle_controllers.end())
									{
										VehiclePhysics* controller = controller_res->second.ptr();
										controller->userExitedVehicle(avatar->vehicle_seat_index);

										// Execute event handlers in any scripts that are listening for the onUserExitedVehicle event from this object.
										WorldObject* vehicle_ob = controller->getControlledObject();
										if(vehicle_ob->event_handlers)
											vehicle_ob->event_handlers->executeOnUserExitedVehicleHandlers(avatar->uid, vehicle_ob->uid, lock);
									}
									avatar->entered_vehicle = NULL;
									avatar->pending_vehicle_transition = Avatar::VehicleNoChange;
								}
							}
						}
						 
						AnimEvents anim_events;
						avatar->graphics.setOverallTransform(*opengl_engine, *physics_world, *particle_manager, pos, rotation, use_xyplane_speed_rel_ground_override, xyplane_speed_rel_ground_override,
							avatar->avatar_settings.pre_ob_to_world_matrix, avatar->anim_state, cur_time, dt, pose_constraint, anim_events);
						
						// Play footstep sounds for other avatars.  Footstep sounds for our avatar are played in timerEvent().
						if(anim_events.foot_planted && !our_avatar &&
							(anim_events.planted_heel_pos.getDist(cam_controller.getPosition().toVec4fPoint()) < MAX_FOOTSTEP_SOUND_DIST))
						{
							playFootstepSound(anim_events.planted_heel_pos);
						}

						if(anim_events.foot_planted && snow_track_map)
							snow_track_map->addCapsuleTrack(anim_events.planted_heel_pos, anim_events.planted_toe_pos, FOOTPRINT_HALF_WIDTH, FOOTPRINT_DEPTH);

						for(int i=0; i<anim_events.num_blobs; ++i)
							temp_av_positions.push_back(anim_events.blob_sphere_positions[i]);
					}

					
					// If the avatar is in a vehicle, use the vehicle transform, which can be somewhat different from the avatar location due to different interpolation methods.
					// Use the last head position (animated) for the nametag position.  Matches better for animations with root motion and shorter avatars etc.
					Vec4f use_nametag_pos = avatar->graphics.getLastHeadPosition(); // Also used for red dot in HeadUpDisplay
					if(avatar->entered_vehicle)
					{
						const auto controller_res = vehicle_controllers.find(avatar->entered_vehicle.ptr()); // Find a vehicle controller for the avatar 'entered_vehicle' object.
						if(controller_res != vehicle_controllers.end())
						{
							VehiclePhysics* controller = controller_res->second.ptr();
							const Matrix4f seat_to_world = controller->getSeatToWorldTransformNoScale(*this->physics_world, avatar->vehicle_seat_index, /*use_smoothed_network_transform=*/true);

							use_nametag_pos = seat_to_world * Vec4f(0,0,1.0f,1);
						}
					}

					// Update nametag transform also
					if(avatar->nametag_gl_ob.nonNull())
					{
						// We want to rotate the nametag towards the camera.
						Vec4f to_cam = normalise(use_nametag_pos - this->cam_controller.getPosition().toVec4fPoint());
						if(!isFinite(to_cam[0]))
							to_cam = Vec4f(1, 0, 0, 0); // Handle case where to_cam was zero.

						const Vec4f axis_k = Vec4f(0, 0, 1, 0);
						if(std::fabs(dot(to_cam, axis_k)) > 0.999f) // Make vectors linearly independent.
							to_cam[0] += 0.1;

						const Vec4f axis_j = normalise(removeComponentInDir(to_cam, axis_k));
						const Vec4f axis_i = crossProduct(axis_j, axis_k);
						const Matrix4f rot_matrix(axis_i, axis_j, axis_k, Vec4f(0, 0, 0, 1));

						const float ws_height = 0.2f; // world space height of nametag in metres
						const float ws_width = ws_height * avatar->nametag_gl_ob->mesh_data->aabb_os.axisLength(0) / avatar->nametag_gl_ob->mesh_data->aabb_os.axisLength(2);

						const float total_w = ws_width + (avatar->speaker_gl_ob.nonNull() ? (0.05f + ws_height) : 0.f); // Width of nametag and speaker icon (and spacing between them).

						// If avatar is flying (e.g playing floating anim) move nametag up so it isn't blocked by the avatar head, which is higher in floating anim.
						const float flying_z_offset = ((avatar->anim_state & AvatarGraphics::ANIM_STATE_IN_AIR) != 0) ? 0.3f : 0.f;

						// Blend in new z offset, don't immediately jump to it.
						const float blend_speed = 0.1f;
						avatar->nametag_z_offset = avatar->nametag_z_offset * (1 - blend_speed) + flying_z_offset * blend_speed;

						// Rotate around z-axis, then translate to just above the avatar's head.
						avatar->nametag_gl_ob->ob_to_world_matrix = Matrix4f::translationMatrix(use_nametag_pos + Vec4f(0, 0, 0.45f + avatar->nametag_z_offset, 0)) *
							rot_matrix * Matrix4f::translationMatrix(-total_w/2, 0.f, 0.f) * Matrix4f::uniformScaleMatrix(ws_width);

						assert(isFinite(avatar->nametag_gl_ob->ob_to_world_matrix.e[0]));
						opengl_engine->updateObjectTransformData(*avatar->nametag_gl_ob); // Update transform in 3d engine

						// Set speaker icon transform and colour
						if(avatar->speaker_gl_ob.nonNull())
						{
							const float vol_padding_frac = 0.f;
							const float vol_h = ws_height * (1 - vol_padding_frac * 2);
							const float vol_padding = ws_height * vol_padding_frac;
							avatar->speaker_gl_ob->ob_to_world_matrix = Matrix4f::translationMatrix(use_nametag_pos + Vec4f(0, 0, 0.45f + avatar->nametag_z_offset, 0)) *
								rot_matrix * Matrix4f::translationMatrix(-total_w/2 + ws_width + 0.05f, 0.f, vol_padding) * Matrix4f::scaleMatrix(vol_h, 1, vol_h);

							opengl_engine->updateObjectTransformData(*avatar->speaker_gl_ob); // Update transform in 3d engine

							if(avatar->audio_source.nonNull())
							{
								const float a_0 = 1.0e-2f;
								const float d = 0.5f * std::log10(avatar->audio_source->smoothed_cur_level / a_0);
								const float display_level = myClamp(d, 0.f, 1.f);

								// Show a white/grey icon that changes to green when the user is speaking, and changes to red if the amplitude gets too close to 1.
								const Colour3f default_col = toLinearSRGB(Colour3f(0.8f));
								const Colour3f green       = toLinearSRGB(Colour3f(0, 54.5f/100, 8.6f/100));
								const Colour3f red         = toLinearSRGB(Colour3f(78.7f / 100, 0, 0));

								const Colour3f col = Maths::uncheckedLerp(
									Maths::uncheckedLerp(default_col, green, display_level),
									red,
									Maths::smoothStep(0.97f, 1.f, avatar->audio_source->smoothed_cur_level)
								);

								avatar->speaker_gl_ob->materials[0].albedo_linear_rgb = col;
								opengl_engine->objectMaterialsUpdated(*avatar->speaker_gl_ob);
							}
						}
					}

					// Make foam decal if object just entered water
					if(BitUtils::isBitSet(this->connected_world_settings.terrain_spec.flags, TerrainSpec::WATER_ENABLED_FLAG) &&
						(pos.z - PlayerPhysics::getEyeHeight()) < this->connected_world_settings.terrain_spec.water_z)
					{
						// Avatar is partially or completely in water

						const float foam_width = myClamp((float)avatar->graphics.getLastVel().length() * 0.1f, 0.5f, 3.f);

						if(!avatar->underwater) // If just entered water:
						{
							// Create a big 'splash' foam decal
							Vec4f foam_pos = pos.toVec4fPoint();
							foam_pos[2] = this->connected_world_settings.terrain_spec.water_z;

							terrain_decal_manager->addFoamDecal(foam_pos, foam_width, /*opacity=*/1.f, TerrainDecalManager::DecalType_ThickFoam);

							// Add splash particle(s)
							for(int i=0; i<10; ++i)
							{
								Particle particle;
								particle.pos = foam_pos;
								particle.area = 0.000001f;
								const float xy_spread = 1.f;
								const float splash_particle_speed = myClamp((float)avatar->graphics.getLastVel().length() * 0.1f, 1.f, 6.f);
								particle.vel = Vec4f(xy_spread * (-0.5f + rng.unitRandom()), xy_spread * (-0.5f + rng.unitRandom()), rng.unitRandom() * 2, 0) * splash_particle_speed;
								particle.colour = Colour3f(1.f);
								particle.particle_type = Particle::ParticleType_Foam;
								particle.theta = rng.unitRandom() * Maths::get2Pi<float>();
								particle.width = 0.5f;
								particle.dwidth_dt = 1.f;
								particle.die_when_hit_surface = true;
								particle_manager->addParticle(particle);
							}

							avatar->underwater = true;
						}

						if(pos.z + 0.1 > this->connected_world_settings.terrain_spec.water_z) // If avatar intersects the surface (approximately)
						{
							if(vehicle_controller_inside.isNull() && // If avatar is not inside a vehicle:
								(avatar->graphics.getLastVel().length() > 5)) // If avatar is roughly going above walking speed: walking speed is ~2.9 m/s, running ~14 m/s
							{
								if(avatar->last_foam_decal_creation_time + 0.02 < cur_time)
								{
									Vec4f foam_pos = pos.toVec4fPoint();
									foam_pos[2] = this->connected_world_settings.terrain_spec.water_z;

									terrain_decal_manager->addFoamDecal(foam_pos, 0.75f, /*opacity=*/0.4f, TerrainDecalManager::DecalType_ThickFoam);


									// Add splash particle(s)
									Particle particle;
									particle.pos = foam_pos;
									particle.area = 0.000001f;
									const float xy_spread = 1.f;
									particle.vel = Vec4f(xy_spread * (-0.5f + rng.unitRandom()), xy_spread * (-0.5f + rng.unitRandom()), rng.unitRandom() * 2, 0) * 2.f;
									particle.colour = Colour3f(0.7f);
									particle.particle_type = Particle::ParticleType_Foam;
									particle.theta = rng.unitRandom() * Maths::get2Pi<float>();
									particle.width = 0.5f;
									particle.dwidth_dt = 1.f;
									particle.die_when_hit_surface = true;
									particle_manager->addParticle(particle);


									avatar->last_foam_decal_creation_time = cur_time;
								}
							}
						}
					}
					else
					{
						if(avatar->underwater)
							avatar->underwater = false;
					}

					// Update avatar audio source position
					if(avatar->audio_source.nonNull())
					{
						avatar->audio_source->pos = avatar->pos.toVec4fPoint();
						audio_engine.sourcePositionUpdated(*avatar->audio_source);
					}

					// Update selected object beam for the avatar, if it has an object selected
					// TEMP: Disabled this code as it was messing with objects being edited.
					/*if(avatar->selected_object_uid.valid())
					{
						auto selected_it = world_state->objects.find(avatar->selected_object_uid);
						if(selected_it != world_state->objects.end())
						{
							WorldObject* their_selected_ob = selected_it->second.getPointer();
							Vec3d selected_pos;
							Vec3f axis;
							float angle;
							their_selected_ob->getInterpolatedTransform(cur_time, selected_pos, axis, angle);

							// Replace pos with the centre of the AABB (instead of the object space origin)
							if(their_selected_ob->opengl_engine_ob.nonNull())
							{
								their_selected_ob->opengl_engine_ob->ob_to_world_matrix = Matrix4f::translationMatrix((float)selected_pos.x, (float)selected_pos.y, (float)selected_pos.z) *
									Matrix4f::rotationMatrix(normalise(axis.toVec4fVector()), angle) *
									Matrix4f::scaleMatrix(their_selected_ob->scale.x, their_selected_ob->scale.y, their_selected_ob->scale.z);

								opengl_engine->updateObjectTransformData(*their_selected_ob->opengl_engine_ob);

								selected_pos = toVec3d(their_selected_ob->opengl_engine_ob->aabb_ws.centroid());
							}

							avatar->graphics.setSelectedObBeam(*opengl_engine, selected_pos);
						}
					}
					else
					{
						avatar->graphics.hideSelectedObBeam(*opengl_engine);
					}*/


					if(!our_avatar)
					{
						hud_ui.updateMarkerForAvatar(avatar, Vec3d(use_nametag_pos)); // Update marker on HUD
						if(minimap)
							minimap->updateMarkerForAvatar(avatar, Vec3d(use_nametag_pos)); // Update marker on minimap


						// Send UserMovedNearToAvatar/UserMovedAwayFromAvatar messages to server if needed.  Used by chatbot code.
						if(server_protocol_version >= 46) // UserMovedNearToAvatar, UserMovedAwayFromAvatar messages were added in protocol version 46.
						{
							const double AVATAR_NEARBY_DIST = 6;
							const bool near_avatar = avatar->pos.getDist2(this->cam_controller.getFirstPersonPosition()) < Maths::square(AVATAR_NEARBY_DIST);
							if(near_avatar)
							{
								if(!avatar->in_proximity)
								{
									// Send UserMovedNearToAvatar message to server
									MessageUtils::initPacket(scratch_packet, Protocol::UserMovedNearToAvatar);
									::writeToStream(avatar->uid, scratch_packet);
									enqueueMessageToSend(*this->client_thread, scratch_packet);

									avatar->in_proximity = true;
								}
							}
							else
							{
								if(avatar->in_proximity)
								{
									// Send UserMovedAwayFromAvatar message to server
									MessageUtils::initPacket(scratch_packet, Protocol::UserMovedAwayFromAvatar);
									::writeToStream(avatar->uid, scratch_packet);
									enqueueMessageToSend(*this->client_thread, scratch_packet);

									avatar->in_proximity = false;
								}
							}
						}
					}




					avatar->other_dirty = false;
					avatar->transform_dirty = false;

					assert(avatar->state == Avatar::State_JustCreated || avatar->state == Avatar::State_Alive);
					if(avatar->state == Avatar::State_JustCreated)
					{
						avatar->state = Avatar::State_Alive;

						world_state->avatars_changed = 1;
					}

					++it;
				} // End if avatar state != dead.
			} // end for each avatar

			// Sort avatar positions based on distance from camera
			CloserToCamComparator comparator(cam_controller.getPosition().toVec4fPoint());
			std::sort(temp_av_positions.begin(), temp_av_positions.end(), comparator);

			const size_t use_num_av_positions = myMin((size_t)8, temp_av_positions.size());
			opengl_engine->getCurrentScene()->blob_shadow_locations.resize(use_num_av_positions);
			for(size_t i=0; i<use_num_av_positions; ++i)
				opengl_engine->getCurrentScene()->blob_shadow_locations[i] = temp_av_positions[i];

			opengl_engine->getCurrentScene()->grass_pusher_sphere_pos = cam_controller.getFirstPersonPosition().toVec4fPoint() + Vec4f(0, 0, -PlayerPhysics::getEyeHeight(), 0);
		}
		catch(glare::Exception& e)
		{
			print("Error while Updating avatar graphics: " + e.what());
		}
	}
}


void GUIClient::setThirdPersonCameraPosition(double dt)
{
	if(cam_controller.thirdPersonEnabled())
	{
		const bool selfie_mode = this->cam_controller.selfieModeEnabled();

		Vec4f head_pos;
		Vec4f left_eye_pos, right_eye_pos;
		head_pos = cam_controller.getFirstPersonPosition().toVec4fPoint(); // default
		if(world_state)
		{
			WorldStateLock lock(this->world_state->mutex);
			const Avatar* avatar = getOurAvatar(lock);
			if(avatar)
			{
				head_pos = avatar->graphics.getLastHeadPosition();
				left_eye_pos = avatar->graphics.getLastLeftEyePosition();
				right_eye_pos = avatar->graphics.getLastRightEyePosition();
			}
		}
		
		Vec4f use_target_pos;
		if(selfie_mode)
		{
			// Search avatars for our avatar, get its last head position, which will be our target position.
			// This differs from the cam controller first person position due to animations, like sitting animations, which move the head a lot.

			use_target_pos = head_pos;
		}
		else
		{
			const Vec4f offset = vehicle_controller_inside.nonNull() ? vehicle_controller_inside->getThirdPersonCamTargetTranslation() : Vec4f(0);
			use_target_pos = cam_controller.getFirstPersonPosition().toVec4fPoint() + offset;
		}
		
		Vec4f cam_back_dir;
		if(selfie_mode)
		{
			// Slowly blend towards use_target_pos as in selfie mode it comes from getLastHeadPosition() which can vary rapidly frame to frame.
			const float target_lerp_frac = myMin(0.2f, (float)dt * 20);
			cam_controller.current_third_person_target_pos = cam_controller.current_third_person_target_pos * (1 - target_lerp_frac) + Vec3d(use_target_pos) * target_lerp_frac;
		
			cam_back_dir = (cam_controller.getForwardsVec() * -cam_controller.getThirdPersonCamDist()).toVec4fVector();
		}
		else
		{
			cam_controller.current_third_person_target_pos = Vec3d(use_target_pos);
		
			cam_back_dir = (cam_controller.getForwardsVec() * -cam_controller.getThirdPersonCamDist() + cam_controller.getUpVec() * 0.2).toVec4fVector();
		}
		
		// Don't start tracing the ray back immediately or we may hit the vehicle.
		const float initial_ignore_dist = vehicle_controller_inside.nonNull() ? myMin(cam_controller.getThirdPersonCamDist(), vehicle_controller_inside->getThirdPersonCamTraceSelfAvoidanceDist()) : 0.f;
		// We want to make sure the 3rd-person camera view is not occluded by objects behind the avatar's head (walls etc..)
		// So trace a ray backwards, and position the camera on the ray path before it hits the wall.
		// Only trace against collidable objects: non-collidable objects (holograms, other avatars' picking capsules, and in particular
		// Gaussian splat clouds, whose physics shape is just a bounding box around the cloud) shouldn't pull the camera in.
		RayTraceResult trace_results;
		if(physics_world)
			physics_world->traceRayAgainstCollidableObs(/*origin=*/use_target_pos + normalise(cam_back_dir) * initial_ignore_dist,
				/*dir=*/normalise(cam_back_dir), /*max_t=*/cam_back_dir.length() - initial_ignore_dist + 1.f, /*ignore body id=*/JPH::BodyID(), trace_results);
		else
			trace_results.hit_object = NULL;

		
		if(trace_results.hit_object)
		{
			const float use_dist = myClamp(initial_ignore_dist + trace_results.hit_t - 0.05f, 0.5f, myMax(0.5f, cam_back_dir.length()));
			cam_back_dir = normalise(cam_back_dir) * use_dist;
		}
		
		//cam_controller.setThirdPersonCamTranslation(Vec3d(cam_back_dir));
		if(cam_controller.current_cam_mode != CameraController::CameraMode_FreeCamera && cam_controller.current_cam_mode != CameraController::CameraMode_TrackingCamera)
			cam_controller.setThirdPersonCamPosition(cam_controller.current_third_person_target_pos + Vec3d(cam_back_dir));


		if(cam_controller.autofocus_mode == CameraController::AutofocusMode_Eye)
		{
			const float cam_eye_dist = myMin(
				cam_controller.getPosition().toVec4fPoint().getDist(left_eye_pos),
				cam_controller.getPosition().toVec4fPoint().getDist(right_eye_pos)
			);

			opengl_engine->getCurrentScene()->dof_blur_focus_distance = myMax(0.01f, cam_eye_dist - 0.015f);

			if(photo_mode_ui)
				photo_mode_ui->autofocusDistSet(cam_eye_dist);
		}
	}
}


// Handle any messages (chat messages etc..)
void GUIClient::toggleBuilderAIPanel()
{
	if(!builder_ai_ui)
		return;

	// The Builder AI uses the normal server connection, so there is no separate connection to open or close; just
	// show/hide the panel.  The server creates its session lazily when the first message arrives.
	if(builder_ai_ui->isVisible())
		builder_ai_ui->setVisible(false);
	else
	{
		if(this->connection_state != ServerConnectionState_Connected)
		{
			showErrorNotification("You must be connected to a server to use the Builder AI.");
			return;
		}
		builder_ai_ui->setVisible(true);
	}
}


void GUIClient::sendBuilderAIMessage(const std::string& text)
{
	if(this->connection_state != ServerConnectionState_Connected)
		return;

	// Capture the spatial context the message was sent in, so the server can resolve "here".
	BuilderAIContext context;
	const Vec3d cam_pos      = cam_controller.getFirstPersonPosition();
	const Vec3d cam_forwards = cam_controller.getForwardsVec();
	context.cam_pos = cam_pos;
	context.cam_forwards = cam_forwards;

	// Trace a ray from the camera along its forwards vector to find what the user is pointing at.
	context.crosshair_pos_valid = 0;
	if(physics_world.nonNull())
	{
		RayTraceResult trace_results;
		physics_world->traceRay(cam_pos.toVec4fPoint(), cam_forwards.toVec4fVector(), /*max_t=*/1.0e3f, /*ignore body id=*/JPH::BodyID(), trace_results);
		if(trace_results.hit_object)
		{
			const Vec4f hit_pos = cam_pos.toVec4fPoint() + cam_forwards.toVec4fVector() * trace_results.hit_t;
			context.crosshair_pos_valid = 1;
			context.crosshair_pos = Vec3d(hit_pos[0], hit_pos[1], hit_pos[2]);
		}
	}

	const WorldObjectRef selected_ob = getSingleSelectedOb();
	context.have_selected_ob = selected_ob.nonNull() ? 1 : 0;
	context.selected_ob_uid  = selected_ob.nonNull() ? selected_ob->uid.value() : 0;

	MessageUtils::initPacket(scratch_packet, Protocol::BuilderAIUserMessage);
	scratch_packet.writeStringLengthFirst(text);
	scratch_packet.writeData(&context, sizeof(context));
	enqueueMessageToSend(*client_thread, scratch_packet);
}


void GUIClient::cancelBuilderAI()
{
	if(this->connection_state != ServerConnectionState_Connected)
		return;

	MessageUtils::initPacket(scratch_packet, Protocol::BuilderAICancel);
	enqueueMessageToSend(*client_thread, scratch_packet);
}


// The server is generating the resource.  For a texture, record its path, and reassign textures for the objects that are waiting for it, so they show
// the placeholder (see checkAssignBestOpenGLTexture()).
void GUIClient::handleResourceBeingProcessedOnServer(const URLString& URL)
{
	if(world_state && ImageDecoding::hasSupportedImageExtension(URL))
	{
		// conPrint("GUIClient::handleResourceBeingProcessedOnServer: Adding '" + toStdString(URL) + "' to tex_paths_being_server_processed...");

		tex_paths_being_server_processed.insert(OpenGLTextureKey(resource_manager->pathForURL(URL)));

		auto res = URL_to_downloading_info.find(URL);
		if(res != URL_to_downloading_info.end())
		{
			const DownloadingResourceInfo& info = res->second;

			Lock lock(this->world_state->mutex);
			for(size_t i=0; i<info.using_objects.using_object_uids.size(); ++i)
			{
				auto ob_res = world_state->objects.find(info.using_objects.using_object_uids[i]);
				if(ob_res != world_state->objects.end())
					assignLoadedOpenGLTexturesToMats(ob_res.getValue().ptr());
			}
		}
	}
}


template <class SubClass>
inline static SubClass* checkedDowncastPtr(ThreadMessage* msg)
{
#ifndef NDEBUG
	assert(dynamic_cast<SubClass*>(msg) != nullptr);
#endif
	return static_cast<SubClass*>(msg);
}

// Enable error on implicit fallthrough in switch statement.  We want to catch this error because it's a bad bug that could cause a crash.
#ifdef _WIN32
#pragma warning(push)
#pragma warning(error:5262)
#endif


void GUIClient::handleMessages(double global_time, double cur_time)
{
	PERFORMANCEAPI_INSTRUMENT("handle msgs");
	ZoneScopedN("handle msgs"); // Tracy profiler

	Timer handle_messages_timer;

	const size_t max_num_msgs = this->msg_queue.size();
	for(size_t z=0; (z<max_num_msgs) && (handle_messages_timer.elapsed() < 0.002); ++z)
	{
		ThreadMessageRef msg_ref = this->msg_queue.dequeue();
		ThreadMessage* const msg = msg_ref.ptr();

		switch((GuiClientThreadMessages)msg->id)
		{
		case Msg_ModelLoadedThreadMessage:
		{
			ModelLoadedThreadMessage* loaded_msg = checkedDowncastPtr<ModelLoadedThreadMessage>(msg);

			if(loaded_msg->splat_data) // If this is a Gaussian splat cloud, there is no geometry to upload, so it takes its own path:
				splat_loaded_messages_to_process.push_back(loaded_msg);
			else if(vbo_pool && (loaded_msg->total_geom_size_B <= vbo_pool->getLargestVBOSize()))
				async_model_loaded_messages_to_process.push_back(loaded_msg);
			else
				model_loaded_messages_to_process.push_back(loaded_msg);
		}
		break;
		case Msg_TextureLoadedThreadMessage:
		{
			Reference<TextureLoadedThreadMessage> loaded_msg = /*temp_msgs[msg_i]*/msg_ref.downcast<TextureLoadedThreadMessage>();
			
			if(loaded_msg->texture_data.isNull() && loaded_msg->terrain_map.nonNull())
			{
				// CPU-only terrain map (e.g. 1-bit PNG tree mask loaded as ImageMapUInt1) — no GPU upload needed.
				if(terrain_system)
					terrain_system->handleTextureLoaded(loaded_msg->tex_path, loaded_msg->terrain_map);
				textures_processing.erase(loaded_msg->tex_path);
			}
			else if(opengl_upload_thread)
			{
				// If we are using an OpenGLUploadThread, then LoadTextureTask etc will pass messages directly to the OpenGLUploadThread, instead 
				// of sending a TextureLoadedThreadMessage back to this thread.
				assert(0);
			}
			else
			{
				if(pbo_pool && (loaded_msg->texture_data->frame_size_B <= pbo_pool->getLargestPBOSize()))
					async_texture_loaded_messages_to_process.push_back(loaded_msg);
				else
					texture_loaded_messages_to_process.push_back(loaded_msg);
			}
		}
		break;
		case Msg_AudioLoadedThreadMessage:
		{
			AudioLoadedThreadMessage* loaded_msg = checkedDowncastPtr<AudioLoadedThreadMessage>(msg);

			// conPrint("AudioLoadedThreadMessage: loaded_msg->audio_source_url: " + loaded_msg->audio_source_url);

			// Assign the loaded sound file or mem-mapped file to all objects waiting for it:
			if(world_state)
			{
				Lock lock(this->world_state->mutex);

				const AudioProcessingKey key(loaded_msg->audio_url, /*mem_map_file=*/loaded_msg->mapped_file.nonNull());
				auto res = this->loading_audio_URL_to_world_ob_UID_map.find(key);
				if(res != this->loading_audio_URL_to_world_ob_UID_map.end())
				{
					const std::set<UID>& waiting_obs = res->second;
					for(auto it = waiting_obs.begin(); it != waiting_obs.end(); ++it)
					{
						const UID waiting_uid = *it;
						auto res2 = this->world_state->objects.find(waiting_uid);
						if(res2 != this->world_state->objects.end())
						{
							WorldObject* ob = res2.getValue().ptr();
							try
							{
								if(ob->audio_source_url == loaded_msg->audio_url)
								{
									// Remove any existing audio source for the object
									if(ob->audio_source)
									{
										audio_engine.removeSource(ob->audio_source);
										ob->audio_source = nullptr;
									}

									if(loaded_msg->mapped_file)
									{
										// Make a new audio source
										glare::AudioEngine::AddSourceFromStreamingSoundFileParams params;
										params.sound_file_path = resource_manager->pathForURL(ob->audio_source_url);
										params.mem_mapped_sound_file = loaded_msg->mapped_file;
										//params.sound_data_source = data_source;
										params.source_volume = ob->audio_volume;
										params.global_time = this->world_state->getCurrentGlobalTime();
										params.looping =  BitUtils::isBitSet(ob->flags, WorldObject::AUDIO_LOOP);
										params.paused = !BitUtils::isBitSet(ob->flags, WorldObject::AUDIO_AUTOPLAY);

										glare::AudioSourceRef source = audio_engine.addSourceFromStreamingSoundFile(params, ob->pos.toVec4fPoint());

										const Parcel* parcel = world_state->getParcelPointIsIn(ob->pos);
										source->userdata_1 = parcel ? parcel->id.value() : ParcelID::invalidParcelID().value(); // Save the ID of the parcel the object is in, in userdata_1 field of the audio source.

										ob->audio_source = source;
										ob->audio_state = WorldObject::AudioState_Loaded;

										//---------------- Mute audio sources outside the parcel we are in, if required ----------------
										// Find out which parcel we are in, if any.
										ParcelID in_parcel_id = ParcelID::invalidParcelID(); // Which parcel camera is in
										bool mute_outside_audio = false; // Does the parcel the camera is in have 'mute outside audio' set?
										const Parcel* cam_parcel = world_state->getParcelPointIsIn(this->cam_controller.getFirstPersonPosition());
										if(cam_parcel)
										{
											in_parcel_id = cam_parcel->id;
											if(BitUtils::isBitSet(cam_parcel->flags, Parcel::MUTE_OUTSIDE_AUDIO_FLAG))
												mute_outside_audio = true;
										}

										if(mute_outside_audio && // If we are in a parcel, which has the mute-outside-audio option enabled:
											(source->userdata_1 != in_parcel_id.value())) // And the source is in another parcel (or not in any parcel):
										{
											source->setMuteVolumeFactorImmediately(0.f); // Mute it (set mute volume factor)
											audio_engine.sourceVolumeUpdated(*source); // Tell audio engine to mute it.
										}
										//----------------------------------------------------------------------------------------------

									}
									else if(loaded_msg->sound_file && loaded_msg->sound_file->buf->buffer.size() > 0) // Avoid divide by zero.
									{
										// Timer timer;
										// Add a non-streaming audio source
										ob->audio_source = new glare::AudioSource();
										ob->audio_source->type = glare::AudioSource::SourceType_NonStreaming;
										ob->audio_source->looping = BitUtils::isBitSet(ob->flags, WorldObject::AUDIO_LOOP);
										ob->audio_source->paused = !BitUtils::isBitSet(ob->flags, WorldObject::AUDIO_AUTOPLAY);
										ob->audio_source->shared_buffer = loaded_msg->sound_file->buf;
										ob->audio_source->sampling_rate = loaded_msg->sound_file->sample_rate;
										ob->audio_source->pos = ob->getCentroidWS();
										ob->audio_source->volume = ob->audio_volume;
										const double audio_len_s = loaded_msg->sound_file->buf->buffer.size() / (double)loaded_msg->sound_file->sample_rate;
										const double source_time_offset = Maths::doubleMod(global_time, audio_len_s);
										ob->audio_source->cur_read_i = Maths::intMod((int)(source_time_offset * loaded_msg->sound_file->sample_rate), (int)loaded_msg->sound_file->buf->buffer.size());
										ob->audio_source->debugname = ob->audio_source_url;

										const Parcel* parcel = world_state->getParcelPointIsIn(ob->pos);
										ob->audio_source->userdata_1 = parcel ? parcel->id.value() : ParcelID::invalidParcelID().value(); // Save the ID of the parcel the object is in, in userdata_1 field of the audio source.

										audio_engine.addSource(ob->audio_source);

										ob->audio_state = WorldObject::AudioState_Loaded;
										//ob->loaded_audio_source_url = ob->audio_source_url;

										// conPrint("Added AudioSource " + loaded_msg->audio_source_url + ".  loaded_msg->data.size(): " + toString(loaded_msg->audio_buffer->buffer.size()) + " (Elapsed: " + timer.elapsedStringNSigFigs(4) + ")");
									}
								}

								// If we (pre-)loaded a script audio resource:
								if(loaded_msg->sound_file && ob->sub_lua_script && ob->sub_lua_script->isResourceURLDeclared(loaded_msg->audio_url))
								{
									// Insert the sound into audio engine so we can play it immediately when playSound is called.
									audio_engine.insertSoundFile(resource_manager->pathForURL(loaded_msg->audio_url), loaded_msg->sound_file);
								}
							}
							catch(glare::Exception& e)
							{
								print("Error while loading object: " + e.what());
							}
						}
					}

					loading_audio_URL_to_world_ob_UID_map.erase(res);
				}
			}

			// Now that this audio is loaded, removed from audio_processing set.
			// If the audio is unloaded, then this will allow it to be reprocessed and reloaded.
			audio_processing.erase(AudioProcessingKey(loaded_msg->audio_url, /*mem_map_file=*/loaded_msg->mapped_file.nonNull()));
		}
		break;
		case Msg_ScriptLoadedThreadMessage:
		{
			ScriptLoadedThreadMessage* loaded_msg = checkedDowncastPtr<ScriptLoadedThreadMessage>(msg);

			// conPrint("ScriptLoadedThreadMessage");

			if(world_state)
			{
				// Iterate over objects and assign the script evaluator for any object using this script.
				{
					Lock lock(this->world_state->mutex);

					auto res = loading_script_contents_to_world_ob_UID_map.find(loaded_msg->script);
					if(res != loading_script_contents_to_world_ob_UID_map.end())
					{
						const std::set<UID>& waiting_uids = res->second;
						for(auto it = waiting_uids.begin(); it != waiting_uids.end(); ++it)
						{
							auto res2 = this->world_state->objects.find(*it);
							if(res2 != this->world_state->objects.end())
							{
								WorldObject* ob = res2.getValue().ptr();

								if(ob->script == loaded_msg->script)
									handleScriptLoadedForObUsingScript(loaded_msg, ob);
							}
						}

						loading_script_contents_to_world_ob_UID_map.erase(res); // Now that this script has been loaded, remove from map
					}
				}
			}

			// Now that this script is loaded, removed from script_content_processing set.
			// If the script is unloaded, then this will allow it to be reprocessed and reloaded.
			script_content_processing.erase(loaded_msg->script);
		}
		break;
		case Msg_ClientConnectingToServerMessage:
		{
			this->connection_state = ServerConnectionState_Connecting;
			//ui_interface->updateStatusBar();

			this->server_ip_addr = checkedDowncastPtr<const ClientConnectingToServerMessage>(msg)->server_ip;

			// Now that we have the server IP address, start UDP thread.
			try
			{
#if !defined(EMSCRIPTEN)
				logAndConPrintMessage("Creating UDP socket...");

				udp_socket = new UDPSocket();
				udp_socket->createClientSocket(/*use_IPv6=*/server_ip_addr.getVersion() == IPAddress::Version_6);

				// Send dummy packet to server to make the OS bind the socket to a local port.
				uint32 dummy_type = 6;
				udp_socket->sendPacket(&dummy_type, sizeof(dummy_type), server_ip_addr, server_UDP_port);


				//const int local_UDP_port = udp_socket->getThisEndPort(); // UDP socket should be bound now; get port.
				//logAndConPrintMessage("Created UDP socket, local_UDP_port: " + toString(local_UDP_port));

				// Create ClientUDPHandlerThread for handling incoming UDP messages from server
				Reference<ClientUDPHandlerThread> udp_handler_thread = new ClientUDPHandlerThread(udp_socket, server_hostname, this->world_state.ptr(), &this->audio_engine);
				client_udp_handler_thread_manager.addThread(udp_handler_thread);

				// Send ClientUDPSocketOpen message
				MessageUtils::initPacket(scratch_packet, Protocol::ClientUDPSocketOpen);
				scratch_packet.writeUInt32(0/*local_UDP_port*/);
				enqueueMessageToSend(*this->client_thread, scratch_packet);
#endif
			}
			catch(glare::Exception& e)
			{
				logAndConPrintMessage(e.what());
				//QMessageBox msgBox;
				//msgBox.setText(QtUtils::toQString(e.what()));
				//msgBox.exec();
				//return;
			}
		}
		break;
		case Msg_ClientConnectedToServerMessage:
		{
			ClientConnectedToServerMessage* connected_msg = checkedDowncastPtr<ClientConnectedToServerMessage>(msg);

			this->connection_state = ServerConnectionState_Connected;
			//updateStatusBar();

			this->client_avatar_uid       = connected_msg->client_avatar_uid;
			this->server_protocol_version = connected_msg->server_protocol_version;
			this->server_capabilities     = connected_msg->server_capabilities;
			this->server_opt_mesh_version = connected_msg->server_mesh_optimisation_version;

			logMessage("Connected to server.  server_protocol_version: " + toString(server_protocol_version) + ", server_capabilities: " + toString(server_capabilities) + ", server_opt_mesh_version: " + toString(server_opt_mesh_version));

			TracyMessageL("ClientConnectedToServerMessage received");
			
			this->server_has_basis_textures             = BitUtils::isBitSet(this->server_capabilities, Protocol::OBJECT_TEXTURE_BASISU_SUPPORT);
			this->server_has_bc13_ktx2_textures         = BitUtils::isBitSet(this->server_capabilities, Protocol::TEXTURE_BC13_KTX2_SUPPORT);
			updateTextureFormatPreferences();
			this->server_has_basisu_terrain_detail_maps = BitUtils::isBitSet(this->server_capabilities, Protocol::TERRAIN_DETAIL_MAPS_BASISU_SUPPORT);
			this->server_has_optimised_meshes           = BitUtils::isBitSet(this->server_capabilities, Protocol::OPTIMISED_MESH_SUPPORT);

			ui_interface->clientConnectedToServer();

			// NOTE: Any automatic LogInMessage is sent from connectToServer(), so that the server handles it before QueryObjectsInAABB.

			// Send CreateAvatar packet for this client's avatar
			{
				MessageUtils::initPacket(scratch_packet, Protocol::CreateAvatar);

				const Vec3d cam_angles = this->cam_controller.getAvatarAngles();
				Avatar avatar;
				avatar.uid = this->client_avatar_uid;
				avatar.pos = Vec3d(this->cam_controller.getFirstPersonPosition());
				avatar.rotation = Vec3f(0, (float)cam_angles.y, (float)cam_angles.x);
				writeAvatarToNetworkStream(avatar, scratch_packet);

				enqueueMessageToSend(*this->client_thread, scratch_packet);

				// If we are not automatically logging in, create our avatar locally now so we can start loading its model, instead of waiting for the server to send back AvatarCreated,
				// which will only arrive after the initial objects have been sent.  (If we are logging in, our avatar is created when we receive the LoggedInMessage.)
				if(getAutoLoginUsername(server_hostname).empty() && world_state)
				{
					WorldStateLock lock(this->world_state->mutex);
					if(this->world_state->avatars.count(this->client_avatar_uid) == 0)
					{
						avatar.name = "Anonymous"; // The server uses this name for clients that are not logged in.
						createOurAvatarLocally(avatar, lock);
					}
				}
			}

			audio_engine.playOneShotSound(resources_dir_path + "/sounds/462089__newagesoup__ethereal-woosh_normalised_mono.mp3", 
				(this->cam_controller.getFirstPersonPosition() + Vec3d(0, 0, -1)).toVec4fPoint());
		}
		break;
		case Msg_AudioStreamToServerStartedMessage:
		{
			// Sent by MicReadThread to indicate that streaming audio to the server has started.   Also sent periodically during streaming as well.

			const AudioStreamToServerStartedMessage* m = checkedDowncastPtr<const AudioStreamToServerStartedMessage>(msg);

			// Make AudioStreamToServerStarted packet and enqueue to send
			MessageUtils::initPacket(scratch_packet, Protocol::AudioStreamToServerStarted);
			scratch_packet.writeUInt32(m->sampling_rate);
			scratch_packet.writeUInt32(m->flags);
			scratch_packet.writeUInt32(m->stream_id);

			enqueueMessageToSend(*this->client_thread, scratch_packet);
		}
		break;
		case Msg_AudioStreamToServerEndedMessage:
		{
			// Sent by MicReadThread to indicate that streaming audio to the server has ended.

			// Make AudioStreamToServerEnded packet and enqueue to send
			MessageUtils::initPacket(scratch_packet, Protocol::AudioStreamToServerEnded);

			enqueueMessageToSend(*this->client_thread, scratch_packet);
		}
		break;
		case Msg_RemoteClientAudioStreamToServerStarted:
		{
			// Sent by ClientThread to this GUIClient after receiving AudioStreamToServerStarted message from server.
			// Indicates a client has started streaming audio to the server.
			// Create an audio source to play spatial audio from the avatar, if there isn't one already.

			const RemoteClientAudioStreamToServerStarted* m = checkedDowncastPtr<const RemoteClientAudioStreamToServerStarted>(msg);

			if(m->flags == 0)
				conPrint("Received RemoteClientAudioStreamToServerStarted, avatar_uid: " + m->avatar_uid.toString() + ", sampling_rate: " + toString(m->sampling_rate) + ", flags: " + toString(m->flags) + ", stream_id: " + toString(m->stream_id));

			if((m->sampling_rate == 8000) || (m->sampling_rate == 12000) || (m->sampling_rate == 16000) || (m->sampling_rate == 24000) || (m->sampling_rate == 48000)) // Sampling rates Opus encoder supports
			{
				if(world_state.nonNull())
				{
					Lock lock(this->world_state->mutex);

					auto res = this->world_state->avatars.find(m->avatar_uid);
					if(res != this->world_state->avatars.end())
					{
						Avatar* avatar = res->second.getPointer();

						if(avatar->audio_source.isNull() && !avatar->isOurAvatar())
						{
							avatar->audio_stream_sampling_rate = m->sampling_rate;
							avatar->audio_stream_id = m->stream_id;

							// Add audio source for voice chat
							avatar->audio_source = new glare::AudioSource();
							avatar->audio_source->type = glare::AudioSource::SourceType_Streaming;
							avatar->audio_source->pos = avatar->pos.toVec4fPoint();
							avatar->audio_source->sampling_rate = m->sampling_rate;

							audio_engine.addSource(avatar->audio_source);

							world_state->avatars_changed = 1; // Inform ClientUDPHandlerThread

							if(avatar->speaker_gl_ob.isNull())
							{
								avatar->speaker_gl_ob = makeSpeakerGLObject();
								avatar->speaker_gl_ob->draw_snow = false;
								opengl_engine->addObject(avatar->speaker_gl_ob); // Add to 3d engine
							}
						}
					}
				}
			}
			else
				conPrint("Invalid sampling rate, ignoring RemoteClientAudioStreamToServerStarted message");
		}
		break;
		case Msg_RemoteClientAudioStreamToServerEnded:
		{
			// Sent by ClientThread to this GUIClient after receiving AudioStreamToServerEnded message from server.
			// Indicates a client has finished streaming audio to the server.

			const RemoteClientAudioStreamToServerEnded* m = checkedDowncastPtr<const RemoteClientAudioStreamToServerEnded>(msg);

			conPrint("Received RemoteClientAudioStreamToServerEnded, avatar_uid: " + m->avatar_uid.toString());

			if(world_state.nonNull())
			{
				Lock lock(this->world_state->mutex);

				auto res = this->world_state->avatars.find(m->avatar_uid);
				if(res != this->world_state->avatars.end())
				{
					Avatar* avatar = res->second.getPointer();

					// Remove audio source for voice chat, if it exists
					if(avatar->audio_source.nonNull() && !avatar->isOurAvatar())
					{
						audio_engine.removeSource(avatar->audio_source);
						avatar->audio_source = NULL;

						world_state->avatars_changed = 1; // Inform ClientUDPHandlerThread
					}

					// Remove speaker icon by nametag.
					checkRemoveObAndSetRefToNull(opengl_engine, avatar->speaker_gl_ob);
				}
			}
		}
		break;
		case Msg_ClientProtocolTooOldMessage:
		{
			ui_interface->showHTMLMessageBox("Client too old", "<p>Sorry, your Substrata client is too old.</p><p>Please download and install an updated client from <a href=\"https://substrata.info/\">substrata.info</a></p>");
		}
		break;
		case Msg_ClientDisconnectedFromServerMessage:
		{
			const ClientDisconnectedFromServerMessage* m = checkedDowncastPtr<const ClientDisconnectedFromServerMessage>(msg);
			if(!m->error_message.empty() && !m->closed_gracefully)
			{
				showErrorNotification(m->error_message);
			}
			logMessage("Client disconnected from server " + (m->closed_gracefully ? std::string("gracefully") : std::string("ungracefully")) + ": " + m->error_message);
			this->connection_state = ServerConnectionState_NotConnected;

			this->logged_in_user_id = UserID::invalidUserID();
			this->logged_in_user_name = "";
			this->logged_in_user_flags = 0;
			this->logged_in_avatar_settings = AvatarSettings();
			this->logged_in_equipped_gear = GearItems();

			ui_interface->setTextAsNotLoggedIn();

			ui_interface->updateWorldSettingsControlsEditable();

			//updateStatusBar();
		}
		break;
		case Msg_AvatarIsHereMessage:
		{
			const AvatarIsHereMessage* m = checkedDowncastPtr<const AvatarIsHereMessage>(msg);

			if(world_state)
			{
				Lock lock(this->world_state->mutex);

				auto res = this->world_state->avatars.find(m->avatar_uid);
				if(res != this->world_state->avatars.end())
				{
					const Avatar* avatar = res->second.getPointer();

					if(!avatar->isChatBotAvatar()) // Don't announce that Chatbots are here.
					{
						const std::string use_name = avatar->getUseName();

						ui_interface->appendChatMessage("<i><span style=\"color:rgb(" + 
							toString(avatar->name_colour.r * 255) + ", " + toString(avatar->name_colour.g * 255) + ", " + toString(avatar->name_colour.b * 255) +
							")\">" + web::Escaping::HTMLEscape(use_name) + "</span> is here.</i>");
						ui_interface->updateOnlineUsersList();

						chat_ui.appendMessage(use_name, avatar->name_colour, " is here.");
					}
				}
			}
		}
		break;
		case Msg_AvatarCreatedMessage:
		{
			const AvatarCreatedMessage* m = checkedDowncastPtr<const AvatarCreatedMessage>(msg);

			if(world_state.nonNull())
			{
				Lock lock(this->world_state->mutex);

				auto res = this->world_state->avatars.find(m->avatar_uid);
				if(res != this->world_state->avatars.end())
				{
					const Avatar* avatar = res->second.getPointer();
					const std::string use_name = avatar->getUseName();

					ui_interface->appendChatMessage("<i><span style=\"color:rgb(" + 
						toString(avatar->name_colour.r * 255) + ", " + toString(avatar->name_colour.g * 255) + ", " + toString(avatar->name_colour.b * 255) +
						")\">" + web::Escaping::HTMLEscape(use_name) + "</span> joined.</i>");
					ui_interface->updateOnlineUsersList();

					chat_ui.appendMessage(use_name, avatar->name_colour, " joined.");
				}
			}
		}
		break;
		case Msg_AvatarPerformGestureMessage:
		{
			const AvatarPerformGestureMessage* m = checkedDowncastPtr<const AvatarPerformGestureMessage>(msg);

			if(m->avatar_uid != client_avatar_uid) // Ignore messages about our own avatar
			{
				// For backwards compatibility, if gesture_URL was not sent, just use the gesture name with ".subanim" appended.
				const URLString anim_resource_URL = m->gesture_URL.empty() ? (URLString(m->gesture_name) + ".subanim") : m->gesture_URL;
				if(resource_manager->isFileForURLPresent(anim_resource_URL)) // If the gesture animation file is present on the local disk:
				{
					if(world_state)
					{
						Lock lock(this->world_state->mutex);

						auto res = this->world_state->avatars.find(m->avatar_uid);
						if(res != this->world_state->avatars.end())
						{
							// Sync playback.
							// Consider at some time t, 10 seconds from now:
							// t = cur_time + 10
							// and start_global_time = 100, cur_global_time = 105 (e.g. anim was started 5 secs ago by another user)
							// then time_in_anim = t + use_time_offset = (cur_time + 10) + (-cur_time + (cur_global_time - start_global_time))
							// = 10 + (105 - 100) = 10 + 5 = 15
							const double time_offset = world_state->getCurrentGlobalTime() - m->start_global_time;

							Avatar* avatar = res->second.getPointer();
							avatar->performGesture(cur_time, m->gesture_name, anim_resource_URL, m->flags, m->start_global_time, time_offset, animation_manager, *resource_manager);
						}
					}
				}
				else
				{
					// Start downloading the animation resource.
					DownloadingResourceInfo info;
					info.pos = cam_controller.getPosition();
					info.size_factor = LoadItemQueueItem::sizeFactorForAABBWS(2.f, /*importance_factor=*/1.f);
					info.used_by_other = true;
					startDownloadingResource(anim_resource_URL, /*centroid_ws=*/cam_controller.getPosition().toVec4fPoint(), 2.f, info);

					// Set a variable on the avatar so we know to start playing the gesture when the animation file is downloaded.
					{
						Lock lock(this->world_state->mutex);
						auto res = this->world_state->avatars.find(m->avatar_uid);
						if(res != this->world_state->avatars.end())
						{
							Avatar* avatar = res->second.getPointer();
							avatar->setPendingGesture(m->gesture_name, anim_resource_URL, m->flags, m->start_global_time);
						}
					}
				}
			}
		}
		break;
		case Msg_AvatarStopGestureMessage:
		{
			const AvatarStopGestureMessage* m = checkedDowncastPtr<const AvatarStopGestureMessage>(msg);

			if(m->avatar_uid != client_avatar_uid) // Ignore messages about our own avatar
			{
				if(world_state.nonNull())
				{
					Lock lock(this->world_state->mutex);

					auto res = this->world_state->avatars.find(m->avatar_uid);
					if(res != this->world_state->avatars.end())
					{
						Avatar* avatar = res->second.getPointer();
						avatar->stopGesture(cur_time);
						avatar->clearPendingGesture(); // Since we have received a stop-gesture message for this avatar, we don't want to start playing the anim when we download the animation file.
					}
				}
			}
		}
		break;
		case Msg_ScriptPlaySoundMessage:
		{
			const ScriptPlaySoundMessage* m = checkedDowncastPtr<const ScriptPlaySoundMessage>(msg);

			// If our avatar triggered the script event, then our own copy of the script already played the sound, so don't play it again.
			if(world_state && (m->calling_avatar_uid != this->client_avatar_uid))
			{
				Lock lock(this->world_state->mutex);

				auto res = this->world_state->objects.find(m->ob_uid);
				if(res != this->world_state->objects.end())
					playScriptSound(*res.getValue(), m->URL);
			}
		}
		break;
		case Msg_ScriptEmitParticleBurstMessage:
		{
			const ScriptEmitParticleBurstMessage* m = checkedDowncastPtr<const ScriptEmitParticleBurstMessage>(msg);

			// If our avatar triggered the script event, then our own copy of the script already emitted the burst, so don't emit it again.
			if(world_state && lua_script_particles && (m->calling_avatar_uid != this->client_avatar_uid))
			{
				WorldStateLock lock(this->world_state->mutex);
				lua_script_particles->emitBurstFromServer(m->params, m->pos, m->offset, m->attached_ob_uid, lock);
			}
		}
		break;
		case Msg_ServerScriptOutputMessage:
		{
			// Output from one of our scripts running on the server.  Show it in the log window, and in the script editor output if the script editor is open for the object.
			// Prefix with "[from server]" to distinguish it from output from our client's copy of the script.
			const ServerScriptOutputMessage* m = checkedDowncastPtr<const ServerScriptOutputMessage>(msg);

			if(m->age_s > 0)
			{
				// Earlier output, sent in response to the GetScriptOutputForObject message we send when a script editor is opened.
				// The message is as stored in the server's script log, e.g. already with an "Error: " prefix for errors.
				const std::string time_ago = TimeStamp::timeAgoDescription((int64)m->age_s);
				logMessage("Lua (from server, ob " + m->ob_uid.toString() + ", " + time_ago + "): " + m->msg);
				if(m->output_type == Protocol::ServerScriptOutput_Error)
					ui_interface->luaErrorOccurred("[from server, " + time_ago + "] " + m->msg, m->ob_uid, /*underline_error_line=*/false); // The error may be from an older version of the script, so its line numbers may not match the current script.
				else if(m->output_type == Protocol::ServerScriptOutput_Warning)
					ui_interface->luaWarningOccurred("[from server, " + time_ago + "] " + m->msg, m->ob_uid);
				else
					ui_interface->printFromLuaScript("[from server, " + time_ago + "] " + m->msg, m->ob_uid);
			}
			else if(m->output_type == Protocol::ServerScriptOutput_Error)
			{
				logMessage("Lua error (from server, ob " + m->ob_uid.toString() + "): " + m->msg + "\nScript will be disabled.");
				ui_interface->luaErrorOccurred("[from server] " + m->msg + "\nThe script has stopped running on the server.", m->ob_uid, /*underline_error_line=*/true);
			}
			else if(m->output_type == Protocol::ServerScriptOutput_Warning)
			{
				logMessage("Lua warning (from server, ob " + m->ob_uid.toString() + "): " + m->msg);
				ui_interface->luaWarningOccurred("[from server] Warning: " + m->msg, m->ob_uid);
			}
			else
			{
				logMessage("Lua (from server, ob " + m->ob_uid.toString() + "): " + m->msg);
				ui_interface->printFromLuaScript("[from server] " + m->msg, m->ob_uid);
			}
		}
		break;
		case Msg_ScriptedObMoveToMessage:
		{
			const ScriptedObMoveToMessage* m = checkedDowncastPtr<const ScriptedObMoveToMessage>(msg);

			if(world_state)
			{
				Lock lock(this->world_state->mutex);

				auto res = this->world_state->objects.find(m->ob_uid);
				if(res != this->world_state->objects.end())
				{
					WorldObject* ob = res.getValue().ptr();
					if(!ob->is_selected) // Don't override an object the local user is currently editing.
					{
						// Work out how far into the move we already are, based on the shared global clock.  This handles
						// message delay and clients that join or receive the message part-way through the move.
						const float cur_elapsed = (float)myMax(0.0, world_state->getCurrentGlobalTime() - m->start_time);

						//ObjectMoveToController* controller = getMoveToControllerForOb(*ob);
						Reference<ObjectMoveToController> controller = ob->move_to_controller;
						if(controller)
						{
							if(!controller->isActive()) // If controller was inactive
								this->active_move_to_controllers.insert(controller); // Add back to active controller set.
						}
						else
						{
							ob->move_to_controller = new ObjectMoveToController(ob);
							this->active_move_to_controllers.insert(ob->move_to_controller);
							controller = ob->move_to_controller;
						}

						if(m->is_rotation)
						{
							const Quatf start_rot  = Quatf::fromAxisAndAngle(normalise(m->start_axis),  m->start_angle);
							const Quatf target_rot = Quatf::fromAxisAndAngle(normalise(m->target_axis), m->target_angle);
							controller->setRotationTrack(start_rot, target_rot, m->duration, m->easing, cur_elapsed);
						}
						else
							controller->setPositionTrack(m->start_pos.toVec4fPoint(), m->target_pos.toVec4fPoint(), m->duration, m->easing, cur_elapsed);

						// The controller is now authoritative for this object's transform, so remove it from the snapshot-interpolation set.
						active_objects.erase(ob);
					}
				}
			}
			break;
		}
		case Msg_ChatMessage:
		{
			const ChatMessage* m = checkedDowncastPtr<const ChatMessage>(msg);

			if(world_state.nonNull())
			{
				// Look up sending avatar name colour.  TODO: could do this with sending avatar UID, would be faster + simpler.
				Colour3f col(0.8f);
				std::string use_avatar_name = m->name;
				{
					Lock lock(this->world_state->mutex);

					auto res = this->world_state->avatars.find(m->sender_avatar_uid);
					if(res != this->world_state->avatars.end())
					{
						use_avatar_name = res->second->getUseName();
						col = res->second->name_colour;
					}
				}

				ui_interface->appendChatMessage(
					"<p><span style=\"color:rgb(" + toString(col.r * 255) + ", " + toString(col.g * 255) + ", " + toString(col.b * 255) + ")\">" + web::Escaping::HTMLEscape(use_avatar_name) + "</span>: " +
					web::Escaping::HTMLEscape(m->msg) + "</p>");

				chat_ui.appendMessage(use_avatar_name, col, ": " + m->msg);


				// Execute any onChatMessage event handlers.
				if(m->sender_avatar_uid.valid())
				{
					WorldStateLock lock(world_state->mutex);
					
					WorldObjectRef* const objects_data = scripted_ob_proximity_checker.objects.vector.data(); // NOTE: scripted_ob_proximity_checker just has all objects with Lua scripts currently.
					const size_t objects_size          = scripted_ob_proximity_checker.objects.vector.size();
					for(size_t i=0; i<objects_size; ++i)
					{
						WorldObject* ob = objects_data[i].ptr();
						if(ob->event_handlers && ob->event_handlers->onChatMessage_handlers.nonEmpty())
						{
							ob->event_handlers->executeOnChatMessageHandlers(m->sender_avatar_uid, m->msg, lock);
						}
					}
				}
			}
		}
		break;
		case Msg_BuilderAITextDeltaMessage:
		{
			const BuilderAITextDeltaMessage* m = checkedDowncastPtr<const BuilderAITextDeltaMessage>(msg);
			if(builder_ai_ui)
				builder_ai_ui->appendAssistantTextDelta(m->text);
		}
		break;
		case Msg_BuilderAIToolActivityMessage:
		{
			const BuilderAIToolActivityMessage* m = checkedDowncastPtr<const BuilderAIToolActivityMessage>(msg);
			if(builder_ai_ui)
				builder_ai_ui->setToolActivity(m->tool_name);
		}
		break;
		case Msg_BuilderAITurnCompleteMessage:
		{
			if(builder_ai_ui)
				builder_ai_ui->turnComplete();
		}
		break;
		case Msg_BuilderAIErrorMessage:
		{
			const BuilderAIErrorMessage* m = checkedDowncastPtr<const BuilderAIErrorMessage>(msg);
			if(builder_ai_ui)
				builder_ai_ui->showError(m->msg);
		}
		break;
		case Msg_InfoMessage:
		{
			const InfoMessage* m = checkedDowncastPtr<const InfoMessage>(msg);
			showInfoNotification(m->msg);
		}
		break;
		case Msg_ErrorMessage:
		{
			const ErrorMessage* m = checkedDowncastPtr<const ErrorMessage>(msg);
			showErrorNotification(m->msg);
		}
		break;
		case Msg_VideoSavedMessage:
		{
			const VideoSavedMessage* m = checkedDowncastPtr<const VideoSavedMessage>(msg);
			saving_video = false;
			if(m->succeeded)
			{
				// The upload button in the photo mode UI uploads the last saved item.  Setting photo/last_saved_photo_path to the poster
				// frame image, and video/last_saved_video_poster_path to the same path, marks the video as the last saved item.  See PhotoModeUI::lastSavedItemIsVideo().
				settings->setStringValue("video/last_saved_video_path", m->video_path);
				settings->setStringValue("video/last_saved_video_poster_path", m->poster_path);
				settings->setStringValue("photo/last_saved_photo_path", m->poster_path);
				if(photo_mode_ui)
					photo_mode_ui->updateUploadButtonText();

				logMessage("Saved video to " + m->video_path);
				showInfoNotification("Saved video to " + m->video_path);
			}
			else
			{
				logMessage("Failed to save video: " + m->error_msg);
				showErrorNotification("Failed to save video: " + m->error_msg);
			}
		}
		break;
		case Msg_LogMessage:
		{
			const LogMessage* m = checkedDowncastPtr<const LogMessage>(msg);
			logMessage(m->msg);
		}
		break;
		case Msg_LoggedInMessage:
		{
			const LoggedInMessage* m = checkedDowncastPtr<const LoggedInMessage>(msg);

			ui_interface->setTextAsLoggedIn(m->username);
			this->logged_in_user_id = m->user_id;
			this->logged_in_user_name = m->username;
			this->logged_in_user_flags = m->user_flags;
			this->logged_in_avatar_settings = m->avatar_settings;
			this->logged_in_equipped_gear = m->equipped_gear;

			logMessage("Logged in as '" + m->username + "', id " + toString(this->logged_in_user_id.value()));

			recolourParcelsForLoggedInState();
			ui_interface->updateWorldSettingsControlsEditable();

			misc_info_ui.showLoggedInButton(m->username);

			// If this server has sent the user's custom gesture settings, update the gesture UI with them.
			if(!m->gesture_settings.gesture_settings.empty())
				gesture_ui.setCurrentGestureSettings(m->gesture_settings);

			// Create or update our avatar locally with our avatar settings, so that we can start loading it now.
			// Otherwise we would have to wait for the server to send back the AvatarCreated and AvatarFullUpdate messages, which will only arrive after the initial objects have been sent.
			if(world_state && this->client_avatar_uid.valid())
			{
				WorldStateLock lock(this->world_state->mutex);

				const Vec3d cam_angles = this->cam_controller.getAvatarAngles();

				Avatar new_state;
				new_state.name = m->username;
				new_state.pos = Vec3d(this->cam_controller.getFirstPersonPosition());
				new_state.rotation = Vec3f(0, (float)cam_angles.y, (float)cam_angles.x);
				new_state.avatar_settings = m->avatar_settings;
				new_state.equipped_gear = m->equipped_gear;

				auto res = this->world_state->avatars.find(this->client_avatar_uid);
				if(res == this->world_state->avatars.end())
				{
					createOurAvatarLocally(new_state, lock);
				}
				else
				{
					Avatar* avatar = res->second.ptr();
					new_state.flags = avatar->flags;
					new_state.pos = avatar->pos;
					new_state.rotation = avatar->rotation;
					avatar->copyNetworkStateFrom(new_state);
					avatar->generatePseudoRandomNameColour();
					avatar->other_dirty = true;
				}
			}

			// Send AvatarFullUpdate message, to change the nametag on our avatar.
			const Vec3d cam_angles = this->cam_controller.getAvatarAngles();
			Avatar avatar;
			avatar.uid = this->client_avatar_uid;
			avatar.pos = Vec3d(this->cam_controller.getFirstPersonPosition());
			avatar.rotation = Vec3f(0, (float)cam_angles.y, (float)cam_angles.x);
			avatar.avatar_settings = m->avatar_settings;
			avatar.name = m->username;
			avatar.equipped_gear = m->equipped_gear;

			MessageUtils::initPacket(scratch_packet, Protocol::AvatarFullUpdate);
			writeAvatarToNetworkStream(avatar, scratch_packet);

			enqueueMessageToSend(*this->client_thread, scratch_packet);
		}
		break;
		case Msg_LoggedOutMessage:
		{
			ui_interface->setTextAsNotLoggedIn();
			this->logged_in_user_id = UserID::invalidUserID();
			this->logged_in_user_name = "";
			this->logged_in_user_flags = 0;
			this->logged_in_avatar_settings = AvatarSettings();
			this->logged_in_equipped_gear = GearItems();

			recolourParcelsForLoggedInState();
			ui_interface->updateWorldSettingsControlsEditable();

			misc_info_ui.showLogInAndSignUpButtons();

			// Send AvatarFullUpdate message, to change the nametag on our avatar.
			const Vec3d cam_angles = this->cam_controller.getAvatarAngles();
			Avatar avatar;
			avatar.uid = this->client_avatar_uid;
			avatar.pos = Vec3d(this->cam_controller.getFirstPersonPosition());
			avatar.rotation = Vec3f(0, (float)cam_angles.y, (float)cam_angles.x);
			avatar.avatar_settings.model_url = "";
			avatar.name = "Anonymous";

			MessageUtils::initPacket(scratch_packet, Protocol::AvatarFullUpdate);
			writeAvatarToNetworkStream(avatar, scratch_packet);

			enqueueMessageToSend(*this->client_thread, scratch_packet);
		}
		break;
		case Msg_UserGearListMessage:
		{
			const UserGearListMessage* m = checkedDowncastPtr<const UserGearListMessage>(msg);
			// conPrint("Received UserGearList: " + toString(m->all_gear.items.size()) + " item(s).");
			// for(size_t i = 0; i < m->all_gear.items.size(); ++i)
			//	conPrint("  [" + toString(i) + "] id=" + m->all_gear.items[i]->id.toString() + " name='" + m->all_gear.items[i]->name + "'");
			if(gear_inventory_ui)
				gear_inventory_ui->setAllGear(m->all_gear);
		}
		break;
		case Msg_SignedUpMessage:
		{
			const SignedUpMessage* m = checkedDowncastPtr<const SignedUpMessage>(msg);
			ui_interface->showPlainTextMessageBox("Signed up", "Successfully signed up and logged in.");

			ui_interface->setTextAsLoggedIn(m->username);
			this->logged_in_user_id = m->user_id;
			this->logged_in_user_name = m->username;
			this->logged_in_user_flags = 0;

			misc_info_ui.showLoggedInButton(m->username);

			//------------ Send AvatarFullUpdate message, to change the nametag on our avatar. ----------
			const Vec3d cam_angles = this->cam_controller.getAvatarAngles();
			Avatar avatar;
			avatar.uid = this->client_avatar_uid;
			avatar.pos = Vec3d(this->cam_controller.getFirstPersonPosition());
			avatar.rotation = Vec3f(0, (float)cam_angles.y, (float)cam_angles.x);
			avatar.avatar_settings.model_url = "";
			avatar.name = m->username;

			MessageUtils::initPacket(scratch_packet, Protocol::AvatarFullUpdate);
			writeAvatarToNetworkStream(avatar, scratch_packet);

			enqueueMessageToSend(*this->client_thread, scratch_packet);
		}
		break;
		case Msg_ServerAdminMessage:
		{
			const ServerAdminMessage* m = checkedDowncastPtr<const ServerAdminMessage>(msg);
				
			misc_info_ui.showServerAdminMessage(m->msg);
		}
		break;
		case Msg_WorldSettingsReceivedMessage:
		{
			const WorldSettingsReceivedMessage* m = checkedDowncastPtr<const WorldSettingsReceivedMessage>(msg);

			this->connected_world_settings.copyNetworkStateFrom(m->world_settings); // Store world settings to be used later
			this->received_world_settings_since_connect_or_world_change = true;

			if(m->is_initial_send && go_to_world_spawn_pos)
			{
				// Jump to the world_settings start location / spawn pos if set
				if(BitUtils::isBitSet(m->world_settings.flags, WorldSettings::USE_SPAWN_POINT_FLAG))
				{
					this->cam_controller.setFirstAndThirdPersonPositions(m->world_settings.spawn_point);
					this->player_physics.setEyePosition(m->world_settings.spawn_point);
				}

				go_to_world_spawn_pos = false;
			}


			bool ignore_update = false; // If we generated this world settings update by changing something in the local world settings UI,
			// we want to ignore this update coming back from the server.

			if(!m->is_initial_send)
			{
				ignore_update = m->sender_avatar_UID == this->client_avatar_uid;
			
				if(!ignore_update)
					showInfoNotification("World settings updated");
			}

			if(!ignore_update)
			{
				this->ui_interface->updateWorldSettingsUIFromWorldSettings(); // Update UI

				// Reload terrain by shutting it down, will be recreated in GUIClient::updateGroundPlane().
				if(this->terrain_system)
				{
					terrain_system->shutdown();
					terrain_system = NULL;
				}

				if(physics_world)
				{
					physics_world->setWaterBuoyancyEnabled(BitUtils::isBitSet(this->connected_world_settings.terrain_spec.flags, TerrainSpec::WATER_ENABLED_FLAG));
					const float use_water_z = myClamp(this->connected_world_settings.terrain_spec.water_z, -1.0e8f, 1.0e8f); // Avoid NaNs, Infs etc.
					physics_world->setWaterZ(use_water_z);
				}

				applyWorldSettingsToOpenGLEngine();
			}
		}
		break;
		case Msg_WorldDetailsReceivedMessage:
		{
			const WorldDetailsReceivedMessage* m = checkedDowncastPtr<const WorldDetailsReceivedMessage>(msg);

			this->connected_world_details = m->world_details;
		}
		break;
		case Msg_MapTilesResultReceivedMessage:
		{
			const MapTilesResultReceivedMessage* m = checkedDowncastPtr<const MapTilesResultReceivedMessage>(msg);

			if(minimap)
				this->minimap->handleMapTilesResultReceivedMessage(*m);
		}
		break;
		case Msg_UserSelectedObjectMessage:
		{
			if(world_state.nonNull())
			{
				//print("GUIClient: Received UserSelectedObjectMessage");
				const UserSelectedObjectMessage* m = checkedDowncastPtr<const UserSelectedObjectMessage>(msg);
				Lock lock(this->world_state->mutex);
				const bool is_ob_with_uid_inserted = this->world_state->objects.find(m->object_uid) != this->world_state->objects.end();
				if(this->world_state->avatars.count(m->avatar_uid) != 0 && is_ob_with_uid_inserted)
				{
					this->world_state->avatars[m->avatar_uid]->selected_object_uid = m->object_uid;
				}
			}
		}
		break;
		case Msg_UserDeselectedObjectMessage:
		{
			if(world_state.nonNull())
			{	
				//print("GUIClient: Received UserDeselectedObjectMessage");
				const UserDeselectedObjectMessage* m = checkedDowncastPtr<const UserDeselectedObjectMessage>(msg);
				Lock lock(this->world_state->mutex);
				if(this->world_state->avatars.count(m->avatar_uid) != 0)
				{
					this->world_state->avatars[m->avatar_uid]->selected_object_uid = UID::invalidUID();
				}
			}
		}
		break;
		case Msg_CreateObjectResponseMessage:
		{
			// The server sends one of these for every CreateObject message we send, and no longer sends a separate error message
			// for a create it refused, so this is where the user finds out an object they made wasn't created.
			const CreateObjectResponseMessage* m = checkedDowncastPtr<const CreateObjectResponseMessage>(msg);

			// Bulk creates (build scripts, parcel imports) report the outcome of their own objects, so don't also show the user an error for
			// each one: a build aimed somewhere it may not write would otherwise raise a notification per object.
			const bool handled_by_tracker = create_object_tracker->handleCreateObjectResponse(m->result, m->client_token, m->object_uid, m->error_msg);

			if(!handled_by_tracker && (m->result != Protocol::CreateObjectResult_Success))
				showErrorNotification(m->error_msg);

			// If this object was recreated by undoing its deletion, map from its old UID to its new one, so that further undo steps apply to it.
			{
				auto res = restored_ob_create_tokens.find(m->client_token);
				if(res != restored_ob_create_tokens.end())
				{
					if(m->result == Protocol::CreateObjectResult_Success)
						recreated_ob_uid[res->second] = m->object_uid;
					restored_ob_create_tokens.erase(res);
				}
			}

			// Objects from createObjectsAndSelectThem(), from any call, not just the last one: record the object's UID (or its refusal) in the undo buffer.
			if(handled_by_tracker)
				undo_buffer.handleCreateObjectResponse(m->client_token, /*created=*/m->result == Protocol::CreateObjectResult_Success, m->object_uid);

			// Objects from the last createObjectsAndSelectThem() call: select the object if it has been created already.  Otherwise it is selected when it is created.
			if(handled_by_tracker && (m->client_token >= select_created_begin_token) && (m->client_token < select_created_end_token))
			{
				if(m->result == Protocol::CreateObjectResult_Success)
				{
					WorldStateLock lock(world_state->mutex);
					auto ob_res = world_state->objects.find(m->object_uid);
					if(ob_res != world_state->objects.end())
						addCreatedObjectToSelectionIfPending(ob_res.getValue());
				}
				else
					showErrorNotification(m->error_msg); // The tracker leaves reporting refusals to the code that created the object, which has finished by now.

				checkFinishedSelectingCreatedObjects();
			}

			if(m->result == Protocol::CreateObjectResult_Success)
			{
				if(m->client_token == this->last_create_object_token)
				{
					this->last_created_ob_UID = m->object_uid;

					// Select the object if it has been created already.  Otherwise we will select it when it is created based on last_created_ob_UID.
					{
						WorldStateLock lock(world_state->mutex);
						auto ob_res = world_state->objects.find(m->object_uid);
						if(ob_res != world_state->objects.end())
							selectObject(ob_res.getValue(), /*selected mat index=*/0);
					}
				}
			}
		}
		break;
		case Msg_TerrainQueriesToProcessMessage:
		{
			// A build script, running on an MCP handler thread, wants terrain heights.  Answered here since the terrain belongs to this thread.
			const TerrainQueriesToProcessMessage* m = checkedDowncastPtr<const TerrainQueriesToProcessMessage>(msg);
			TerrainHeightQuery* query = m->query.ptr();

			std::vector<float> heights;
			std::string error_msg;
			if(terrain_system.isNull())
				error_msg = "There is no terrain loaded yet.";
			else
			{
				heights.resize(query->points.size());
				for(size_t i=0; i<query->points.size(); ++i)
				{
					const Vec2f p = query->points[i];
					if(!terrain_system->areHeightMapsLoadedAt(p.x, p.y))
					{
						error_msg = "The terrain around (" + doubleToStringNSigFigs(p.x, 6) + ", " + doubleToStringNSigFigs(p.y, 6) + ") hasn't loaded yet.";
						break;
					}
					heights[i] = terrain_system->evalTerrainHeight(p.x, p.y, /*quad_w=*/1.f);
				}
			}

			{
				Lock lock(query->mutex);
				query->heights.swap(heights);
				query->error_msg = error_msg;
				query->done = true;
				query->condition.notifyAll();
			}
		}
		break;
		case Msg_GetFileMessage:
		{
			// When the server wants a file from the client, it will send the client a GetFile protocol message.
			const GetFileMessage* m = checkedDowncastPtr<const GetFileMessage>(msg);

			if(ResourceManager::isValidURL(m->URL))
			{
				if(resource_manager->isFileForURLPresent(m->URL))
				{
					const std::string path = resource_manager->pathForURL(m->URL);

					this->num_resources_uploading++;
#if EMSCRIPTEN
					const size_t max_num_upload_threads = 1;
#else
					const size_t max_num_upload_threads = 4;
#endif
					if(resource_upload_thread_manager.getNumThreads() == 0)
					{
						for(size_t q=0; q<max_num_upload_threads; ++q)
							resource_upload_thread_manager.addThread(new UploadResourceThread(&this->msg_queue, &upload_queue, server_hostname, server_port, ui_interface->getCredentialManager(), this->client_tls_config,
								&this->num_resources_uploading));
					}

					upload_queue.enqueue(new ResourceToUpload(path, m->URL));

					print("Received GetFileMessage, Uploading resource with URL '" + toStdString(m->URL) + "' to server.");
				}
				else
					print("Could not upload resource with URL '" + toStdString(m->URL) + "' to server, not present on client.");
			}
		}
		break;
		case Msg_NewResourceOnServerMessage:
		{
			// When the server has a file uploaded to it, it will send a NewResourceOnServer message to clients, so they can download it.

			const NewResourceOnServerMessage* m = checkedDowncastPtr<const NewResourceOnServerMessage>(msg);

			if(world_state.nonNull())
			{
				logMessage("Got NewResourceOnServerMessage, URL: " + toStdString(m->URL));

				// A download of this resource may have failed earlier, but should succeed now.
				resource_manager->removeFromDownloadFailedURLs(m->URL);
				tex_paths_being_server_processed.erase(OpenGLTextureKey(resource_manager->pathForURL(m->URL)));

				if(ResourceManager::isValidURL(m->URL))
				{
					if(!resource_manager->isFileForURLPresent(m->URL)) // If we don't have this file yet:
					{
						// conPrint("Do not have resource.");

						DownloadingResourceInfo downloading_info;
						Vec4f centroid_ws(0,0,0,1);
						float aabb_ws_longest_len = 1.f;

						// Iterate over objects and see if they were using a placeholder model for this resource.
						Lock lock(this->world_state->mutex);
						bool need_resource = false;
						for(auto it = this->world_state->objects.valuesBegin(); it != this->world_state->objects.valuesEnd(); ++it)
						{
							WorldObject* ob = it.getValue().ptr();

							const int ob_lod_level = getObjectLODLevel(*ob, cam_controller.getPosition());

							//if(ob->using_placeholder_model)
							{
								glare::ArenaFrame frame(arena_allocator);
								glare::STLArenaAllocator<DependencyURL> stl_arena_allocator(&arena_allocator);

								WorldObject::GetDependencyOptions options;
								options.tex_format_prefs = this->tex_format_prefs;
								options.include_lightmaps = this->use_lightmaps;
								options.get_optimised_mesh = this->server_has_optimised_meshes;
								options.opt_mesh_version = this->server_opt_mesh_version;
								options.allocator = &arena_allocator;

								DependencyURLSet URL_set(std::less<DependencyURL>(), stl_arena_allocator);
								ob->getDependencyURLSet(ob_lod_level, options, URL_set);

								if(URL_set.count(DependencyURL(m->URL)) != 0)
								{
									downloading_info.texture_params.use_sRGB = true; // TEMP HACK
									downloading_info.physics_shape_type = getShapeTypeWantedForOb(*ob);
									downloading_info.pos = ob->pos;
									downloading_info.size_factor = LoadItemQueueItem::sizeFactorForAABBWS(ob->getAABBWSLongestLength(), /*importance_factor=*/1.f);
									downloading_info.using_objects.using_object_uids.push_back(ob->uid);
									centroid_ws = ob->getCentroidWS();
									aabb_ws_longest_len = ob->getAABBWSLongestLength();

									need_resource = true;
								}
							}
						}

						for(auto it = this->world_state->avatars.begin(); it != this->world_state->avatars.end(); ++it)
						{
							Avatar* av = it->second.getPointer();

							const int av_lod_level = av->getLODLevel(cam_controller.getPosition());

							//if(ob->using_placeholder_model)
							{
								glare::ArenaFrame frame(arena_allocator);
								glare::STLArenaAllocator<DependencyURL> stl_arena_allocator(&arena_allocator);

								Avatar::GetDependencyOptions options;
								options.get_optimised_mesh = this->server_has_optimised_meshes;
								options.opt_mesh_version = this->server_opt_mesh_version;
								options.tex_format_prefs = this->tex_format_prefs;

								DependencyURLSet URL_set(std::less<DependencyURL>(), stl_arena_allocator);
								av->getDependencyURLSet(av_lod_level, options, URL_set);

								if(URL_set.count(DependencyURL(m->URL)) != 0)
								{
									downloading_info.texture_params.use_sRGB = true; // TEMP HACK
									downloading_info.build_physics_ob = false;
									downloading_info.pos = av->pos;
									downloading_info.size_factor = LoadItemQueueItem::sizeFactorForAABBWS(1.8f, /*importance_factor=*/1.f);
									downloading_info.used_by_other = true;
									centroid_ws = av->pos.toVec4fPoint();
									aabb_ws_longest_len = 1.8f;

									need_resource = true;
								}
							}
						}

						if(::hasExtension(m->URL, "subanim")) // Just consider all animations (used for gestures) needed for now.
							need_resource = true;

						const bool valid_extension = FileTypes::hasSupportedExtension(m->URL);
						//conPrint("need_resource: " + boolToString(need_resource) + " valid_extension: " + boolToString(valid_extension));

						if(need_resource && valid_extension)// && !shouldStreamResourceViaHTTP(m->URL))
						{
							//conPrint("Need resource, downloading: " + toStdString(m->URL));

							startDownloadingResource(m->URL, centroid_ws, aabb_ws_longest_len, downloading_info);
						}
					}
				}
			}
		}
		break;
		case Msg_ResourceDownloadFailedMessage:
		{
			const ResourceDownloadFailedMessage* m = checkedDowncastPtr<const ResourceDownloadFailedMessage>(msg);

			if(m->reason == ResourceDownloadFailedMessage::Reason_BeingProcessed)
				handleResourceBeingProcessedOnServer(m->URL);
		}
		break;
		case Msg_ResourceBeingProcessedMessage:
		{
			const ResourceBeingProcessedMessage* m = checkedDowncastPtr<const ResourceBeingProcessedMessage>(msg);

			handleResourceBeingProcessedOnServer(m->URL);
		}
		break;
		case Msg_ResourceDownloadedMessage:
		{
			const ResourceDownloadedMessage* m = checkedDowncastPtr<const ResourceDownloadedMessage>(msg);
			const URLString& URL = m->URL;
			ResourceRef resource = m->resource;

#if !defined(EMSCRIPTEN)
			logMessage("Resource downloaded: '" + toStdString(URL) + "'");
#endif

			if(world_state.nonNull())
			{
				assert(resource.nonNull()); // The downloaded file should have been added as a resource in DownloadResourcesThread or NetDownloadResourcesThread.
				if(resource.nonNull())
				{
					// Get the local path, we will check the file type of the local path when determining what to do with the file, as the local path will have an extension given by the mime type
					// in the net download case.
					const std::string local_path = resource_manager->getLocalAbsPathForResource(*resource);

					auto res = URL_to_downloading_info.find(URL);
					if(res != URL_to_downloading_info.end())
					{
						const DownloadingResourceInfo& info = res->second;
						const Vec3d pos = info.pos;
						const float size_factor = info.size_factor;

						if(isDownloadingResourceCurrentlyNeeded(URL))
						{
							// If we just downloaded a texture, start loading it.
							if(ImageDecoding::hasSupportedImageExtension(local_path))
							{
								//conPrint("Downloaded texture resource, loading it...");
						
								const OpenGLTextureKey tex_path(local_path);

								// NOTE: For the terrain texture case, we need the CPU texture (Map2D), not just the GPU texture.
								// So load the texture in a LoadTextureTask even if the GPU texture is in the opengl engine.

								if(!opengl_engine->isOpenGLTextureInsertedForKey(tex_path) || info.used_by_terrain) // If texture is not uploaded to GPU already:
								{
									const LoadItemQueueKey queue_key(URL, LoadItemQueueKey::Type_Texture);
									const bool just_added = checkAddTextureToProcessingSet(tex_path); // If not being loaded already:
									if(just_added)
									{
										Reference<LoadTextureTask> task = new LoadTextureTask(opengl_engine, resource_manager, &this->msg_queue, tex_path, resource, info.texture_params, info.used_by_terrain, worker_allocator, 
											texture_loaded_msg_allocator, opengl_upload_thread, getMaxTextureDim());
										task->loaded_buffer = m->loaded_buffer;
										load_item_queue.enqueueItem(queue_key, pos.toVec4fPoint(), size_factor, task, /*max task dist=*/std::numeric_limits<float>::infinity()); // NOTE: inf dist is a bit of a hack.
									}
									else
										load_item_queue.checkUpdateItemPosition(queue_key, pos.toVec4fPoint(), size_factor);
								}
							}
							else if(FileTypes::hasAudioFileExtension(local_path))
							{
								Lock lock(this->world_state->mutex);
								for(size_t i=0; i<info.using_objects.using_object_uids.size(); ++i)
								{
									// Lookup WorldObject for UID
									auto ob_res = world_state->objects.find(info.using_objects.using_object_uids[i]);
									if(ob_res != world_state->objects.end())
									{
										WorldObject* ob = ob_res.getValue().ptr();
										if(ob->audio_source_url == URL)
											loadAudioForObject(ob, m->loaded_buffer);

										if(ob->sub_lua_script && ob->sub_lua_script->isResourceURLDeclared(URL))
										{
											// For a script resource:
											// if is wav, or if is mp3 and sufficiently short (file size < X bytes?) preload into audio engine.
											// otherwise just leave on disk to stream later (how to handle emscripten?  Keep around compressed in mem?)
											// Actually starting to play the audio can be left to the Lua playSound() execution.
											//
											// TEMP: always pre-load
											const AudioProcessingKey key(URL, /*mem_map_file=*/false);
											const bool just_inserted = checkAddAudioToProcessingSet(key); // Mark audio as being processed so another LoadAudioTask doesn't try and process it also.
											if(just_inserted)
											{
												// Do the audio file loading in a different thread
												Reference<LoadAudioTask> load_audio_task = new LoadAudioTask();

												load_audio_task->mem_map_file = false;
												load_audio_task->audio_url = URL;
												load_audio_task->audio_path = local_path;
												load_audio_task->result_msg_queue = &this->msg_queue;
												load_audio_task->loaded_buffer = m->loaded_buffer;

												const LoadItemQueueKey queue_key(URL, LoadItemQueueKey::Type_Audio, /*mem_map_file=*/false);
												load_item_queue.enqueueItem(queue_key, *ob, load_audio_task, /*task max dist=*//*maxAudioDistForSourceVolFactor(1.f)*/1.0e10f);
											}
											loading_audio_URL_to_world_ob_UID_map[key].insert(ob->uid);
										}
									}
								}
							}
							else if(ModelLoading::hasSupportedModelExtension(local_path)) // Else we didn't download a texture, but maybe a model:
							{
								try
								{
									// Start loading the model
									Reference<LoadModelTask> load_model_task = new LoadModelTask();

									load_model_task->resource = resource;
									load_model_task->lod_model_url = URL;
									load_model_task->model_lod_level = WorldObject::getLODLevelForURL(URL);
									load_model_task->opengl_engine = this->opengl_engine;
									load_model_task->result_msg_queue = &this->msg_queue;
									load_model_task->resource_manager = resource_manager;
									load_model_task->build_physics_ob = info.build_physics_ob;
									load_model_task->physics_shape_type = info.physics_shape_type;
									load_model_task->loaded_buffer = m->loaded_buffer;
									load_model_task->worker_allocator = worker_allocator;
									load_model_task->upload_thread = opengl_upload_thread;
									load_model_task->ob_to_world_matrix = Matrix4f::identity();

									// conPrint("handling ResourceDownloadedMessage: making LoadModelTask for " + URL);

									const LoadItemQueueKey queue_key(URL, LoadItemQueueKey::Type_Model, info.physics_shape_type);
									load_item_queue.enqueueItem(queue_key, pos.toVec4fPoint(), size_factor, load_model_task, 
										/*max task dist=*/std::numeric_limits<float>::infinity()); // NOTE: inf dist is a bit of a hack.
								}
								catch(glare::Exception& e)
								{
									print("Error while loading object: " + e.what());
								}
							}
							else if(hasExtension(local_path, "subanim"))
							{
								handleDownloadedAnimationResource(local_path, resource, m->loaded_buffer);
							}
							else
							{
								// TODO: Handle video files here?
							
								//print("file did not have a supported image, audio, or model extension: '" + getExtension(local_path) + "'");
							}
						}
						else
						{
							// conPrint("GUIClient handleMessage(): downloaded resource '" + toStdString(URL) + "' is not currently used, not loading.");
						}
					}
					else
					{
						assert(0); // If we downloaded the resource we should have added it to URL_to_downloading_info.  NOTE: will this work with NewResourceOnServerMessage tho?
					}
				}
			}
		}
		break;
		case Msg_TerrainChunkGeneratedMsg:
		{
			const TerrainChunkGeneratedMsg* m = checkedDowncastPtr<const TerrainChunkGeneratedMsg>(msg);
			if(terrain_system.nonNull())
				terrain_system->handleCompletedMakeChunkTask(*m);
		}
		break;
		case Msg_WindNoiseLoaded:
		{
			const WindNoiseLoaded* m = checkedDowncastPtr<const WindNoiseLoaded>(msg);

			assert(!wind_audio_source);
			wind_audio_source = new glare::AudioSource();
			wind_audio_source->type = glare::AudioSource::SourceType_NonStreaming;
			wind_audio_source->spatial_type = glare::AudioSource::SourceSpatialType_NonSpatial;
			wind_audio_source->shared_buffer = m->sound->buf;
			wind_audio_source->sampling_rate = m->sound->sample_rate;
			wind_audio_source->volume = 0;
			
			audio_engine.addSource(wind_audio_source);
		}
		break;
		case Msg_TextureUploadedMessage:
		{
			const TextureUploadedMessage* m = checkedDowncastPtr<const TextureUploadedMessage>(msg);

			runtimeCheck(m->user_info.nonNull());
			LoadTextureTaskUploadingUserInfo* user_info = m->user_info.downcastToPtr<LoadTextureTaskUploadingUserInfo>();

			opengl_engine->addOpenGLTexture(m->opengl_tex->key, m->opengl_tex);

			this->handleUploadedTexture(m->tex_path, user_info->tex_URL, m->opengl_tex, m->texture_data, user_info->terrain_map);

			// Now that this texture is loaded, remove from textures_processing set.
			// If the texture is unloaded, then this will allow it to be reprocessed and reloaded.
			//assert(textures_processing.count(m->tex_path) >= 1);
			textures_processing.erase(m->tex_path);
		}
		break;
		case Msg_AnimatedTextureUpdated:
		{
			const AnimatedTextureUpdated* m = checkedDowncastPtr<const AnimatedTextureUpdated>(msg);

			animated_texture_manager->doTextureSwap(opengl_engine.ptr(), m->old_tex, m->new_tex);
		}
		break;
		case Msg_GeometryUploadedMessage:
		{
			const GeometryUploadedMessage* m = checkedDowncastPtr<const GeometryUploadedMessage>(msg);

			LoadModelTaskUploadingUserInfo* user_info = m->user_info.downcastToPtr<LoadModelTaskUploadingUserInfo>();
			try
			{
				opengl_engine->vert_buf_allocator->getOrCreateAndAssignVAOForMesh(*m->meshdata, m->meshdata->vertex_spec);

				// Process the finished upload (assign mesh to objects etc.)
				handleUploadedMeshData(user_info->lod_model_url, user_info->model_lod_level, user_info->built_physics_shape_type, m->meshdata, user_info->physics_shape,
					user_info->voxel_subsample_factor);
			}
			catch(glare::Exception& e)
			{
				logMessage("Error while handling uploaded mesh data: " + e.what());
			}
		}
		break;
		case Msg_OpenGLUploadErrorMessage:
		{
			const OpenGLUploadErrorMessage* m = checkedDowncastPtr<const OpenGLUploadErrorMessage>(msg);
			logMessage(m->msg);
		}
		break;
		default:
		{
			conPrint("Internal error, got a message that is not handled in switch statement.");
			assert(0);
		}
		} // End switch on message id
	} // End for each message

	//temp_msgs.clear();
}


#ifdef _WIN32
#pragma warning(pop) // Pop Enable warn on implicit fallthrough in switch statement.
#endif


void GUIClient::buildImGuiContent(double last_timerEvent_CPU_work_elapsed, double last_updateGL_time)
{
	imgui_drawing->drawWindows(last_timerEvent_CPU_work_elapsed, last_updateGL_time); // See ImGUIDrawing.cpp
}


std::string GUIClient::getMemoryDiagnosticsString()
{
	std::string msg;
	msg += "------------Memory Summary------------\n";
	msg += "low_memory_mode: " + boolToString(low_memory_mode) + " (max_tex_dim: " + (getMaxTextureDim() > 0 ? toString(getMaxTextureDim()) : std::string("unlimited")) + ", min_ob_lod: " + toString(min_object_lod_level) + ")\n";

	const size_t total_gpu_mem_B = OpenGLEngine::getTotalGPUMemAllocated();

#if EMSCRIPTEN
	const size_t total_memory = (size_t)EM_ASM_PTR(return HEAP8.length);
	const uintptr_t dynamic_top = (uintptr_t)sbrk(0);
	struct mallinfo meminfo = mallinfo();
	const size_t free_memory = total_memory - dynamic_top + meminfo.fordblks;
	const size_t total_used = dynamic_top - meminfo.fordblks;

	msg += "WASM total memory (HEAP8): " + ::getMBSizeString(total_memory) + "\n";
	msg += "WASM dynamic_top:          " + ::getMBSizeString((size_t)dynamic_top) + "\n";
	msg += "WASM used / free:          " + ::getMBSizeString(total_used) + " / " + ::getMBSizeString(free_memory) + "\n";
	msg += "GPU total allocated:       " + ::getMBSizeString(total_gpu_mem_B) + "\n";
	msg += "Approx unified (WASM+GPU): " + ::getMBSizeString(total_memory + total_gpu_mem_B) + " (excl. Web Workers/JS)\n";
#else
	msg += "GPU total allocated:       " + ::getMBSizeString(total_gpu_mem_B) + "\n";
#endif

	if(opengl_engine.nonNull())
	{
		const GLMemUsage mem_usage = opengl_engine->getTotalMemUsage();
		const size_t tex_usage_GPU_active = mem_usage.texture_gpu_usage - mem_usage.sum_unused_tex_gpu_usage;
		const size_t tex_usage_CPU_active = mem_usage.texture_cpu_usage - mem_usage.sum_unused_tex_cpu_usage;

		msg += "Textures count:            " + toString(opengl_engine->getNumUsedTextures()) + " / " + toString(opengl_engine->getNumUnusedTextures()) + " / " + toString(opengl_engine->getNumTotalTextures()) + " (active / cached / total)\n";
		msg += "Textures GPU mem:          " + getMBSizeString(tex_usage_GPU_active) + " / " + getMBSizeString(mem_usage.sum_unused_tex_gpu_usage) + " / " + getMBSizeString(mem_usage.texture_gpu_usage) +
			" (cap " + getMBSizeString(opengl_engine->getMaxTexGPUMemUsage()) + ")\n";
		msg += "Textures CPU mem:          " + getMBSizeString(tex_usage_CPU_active) + " / " + getMBSizeString(mem_usage.sum_unused_tex_cpu_usage) + " / " + getMBSizeString(mem_usage.texture_cpu_usage) +
			" (cap " + getMBSizeString(opengl_engine->getMaxTexCPUMemUsage()) + ")\n";
		const std::string top_tex = opengl_engine->getTopTexturesDiagnostics(/*max_num_textures=*/15);
		if(!top_tex.empty())
		{
			msg += "Top GPU textures:\n";
			msg += top_tex;
		}
	}

	if(pbo_pool || vbo_pool || index_vbo_pool)
	{
		const size_t staging_total_B =
			(pbo_pool       ? pbo_pool->getTotalMemUsageB()       : 0) +
			(vbo_pool       ? vbo_pool->getTotalMemUsageB()       : 0) +
			(index_vbo_pool ? index_vbo_pool->getTotalMemUsageB() : 0);
		msg += "Staging pools total:       " + getMBSizeString(staging_total_B) + "\n";
		if(pbo_pool)
			msg += "  pbo_pool:                " + pbo_pool->getDiagnostics() + "\n";
		if(vbo_pool)
			msg += "  vbo_pool:                " + vbo_pool->getDiagnostics() + "\n";
		if(index_vbo_pool)
			msg += "  index_vbo_pool:          " + index_vbo_pool->getDiagnostics() + "\n";
	}

	msg += this->mesh_manager.getDiagnostics();

	if(resource_manager.nonNull())
		msg += "Unused loaded buffers:     " + getMBSizeString(resource_manager->total_unused_loaded_buffer_size_B) + "\n";
#if EMSCRIPTEN
	msg += "Active HTTP downloads:     " + toString(emscripten_resource_downloader.getNumDownloadingResources()) + " (queue: " + toString(download_queue.size()) + ")\n";
#endif
	msg += "Pending queues:            load_item=" + toString(load_item_queue.size()) +
		", loader_tasks=" + toString(model_and_texture_loader_task_manager.getNumUnfinishedTasks()) +
		", msg_q=" + toString(msg_queue.size()) +
		", sync_m/t=" + toString(model_loaded_messages_to_process.size()) + "/" + toString(texture_loaded_messages_to_process.size()) +
		", async_m/t=" + toString(async_model_loaded_messages_to_process.size()) + "/" + toString(async_texture_loaded_messages_to_process.size()) + "\n";

	msg += "Audio sound_files cache:   " + toString(audio_engine.getNumSoundFiles()) + " files (" + getMBSizeString(audio_engine.getSoundFilesMemUsageB()) + ")\n";
	msg += "Stack / arena allocators:  stack=" + getNiceByteSize(stack_allocator.highWaterMark()) + "/" + getNiceByteSize(stack_allocator.size()) +
		", arena=" + getNiceByteSize(arena_allocator.highWaterMark()) + "/" + getNiceByteSize(arena_allocator.arenaSizeB()) + "\n";
	if(texture_server.nonNull())
		msg += "texture_server mem:        " + getNiceByteSize(this->texture_server->getTotalMemUsage()) + "\n";

	if(world_state.nonNull())
	{
		WorldStateLock lock(this->world_state->mutex);
		msg += "WorldState counts:         objects=" + toString(world_state->objects.size()) +
			", avatars=" + toString(world_state->avatars.size()) +
			", lod_chunks=" + toString(world_state->lod_chunks.size()) + "\n";
	}

	{
		const size_t main_threads = (opengl_engine.nonNull() && opengl_engine->getMainTaskManager()) ? opengl_engine->getMainTaskManager()->getNumThreads() : 0;
		const size_t high_prio_threads = (opengl_engine.nonNull() && opengl_engine->getHighPriorityTaskManager()) ? opengl_engine->getHighPriorityTaskManager()->getNumThreads() : 0;
		const size_t loader_threads = model_and_texture_loader_task_manager.getNumThreads();
		msg += "TaskManager threads:       main=" + toString(main_threads) + ", high_prio=" + toString(high_prio_threads) + ", loader=" + toString(loader_threads) + "\n";
	}

	if(worker_allocator)
	{
		msg += "Worker allocator:          " + std::string(worker_allocator->getDiagnostics().c_str());
	}

	msg += "--------------------------------------\n";
	return msg;
}


std::string GUIClient::getDiagnosticsString(bool do_graphics_diagnostics, bool do_physics_diagnostics, bool do_terrain_diagnostics, bool do_memory_diagnostics, double last_timerEvent_CPU_work_elapsed, double last_updateGL_time)
{
	std::string msg;

	const WorldObjectRef selected_ob = getSingleSelectedOb();
	if(selected_ob.nonNull())
	{
		msg += std::string("\n----------- Selected object: -----------\n");

		msg += "UID: " + selected_ob->uid.toString() + "\n";
		msg += "pos: " + selected_ob->pos.toStringMaxNDecimalPlaces(3) + "\n";
		msg += "centroid: " + selected_ob->getCentroidWS().toStringMaxNDecimalPlaces(3) + "\n";
		msg += "aabb os: " + selected_ob->getAABBOS().toStringMaxNDecimalPlaces(3) + "\n";
		msg += "aabb ws: " + selected_ob->getAABBWS().toStringMaxNDecimalPlaces(3) + "\n";
		msg += "aabb_ws_longest_len: " + doubleToStringMaxNDecimalPlaces(selected_ob->getAABBWSLongestLength(), 2) + "\n";
		msg += "biased aabb longest len: " + doubleToStringMaxNDecimalPlaces(selected_ob->getBiasedAABBLength(), 2) + "\n";
		msg += "biased projected len: " + doubleToStringMaxNDecimalPlaces(selected_ob->getBiasedProjectedLength(cam_controller.getPosition()), 3) + "\n";
		msg += "min model LOD level: " + toString(selected_ob->minModelLODLevel()) + "\n";
		msg += "max model LOD level: " + toString(selected_ob->max_model_lod_level) + "\n";
		msg += "current_lod_level: " + toString(selected_ob->current_lod_level) + "\n";
		msg += "loading_or_loaded_model_lod_level: " + toString(selected_ob->loading_or_loaded_model_lod_level) + "\n";
		msg += "loading_or_loaded_lod_level: " + toString(selected_ob->loading_or_loaded_lod_level) + "\n";

		if(selected_ob->opengl_engine_ob.nonNull())
		{
			msg += selected_ob->opengl_engine_ob->mesh_data->getDiagnosticsString();
			msg += 
				"num materials: " + toString(selected_ob->opengl_engine_ob->materials.size()) + "\n";

			if(!selected_ob->opengl_engine_ob->materials.empty() && !selected_ob->materials.empty())
			{
				for(int i=0; i<2 && i<selected_ob->opengl_engine_ob->materials.size() && i<selected_ob->materials.size(); ++i)
				{
					OpenGLMaterial& mat = selected_ob->opengl_engine_ob->materials[i];
					if(mat.albedo_texture)
					{
						if(!selected_ob->materials.empty() && selected_ob->materials[i])
							msg += "mat " + toString(i) + " min lod level: " + toString(selected_ob->materials[i]->minLODLevel()) + "\n";
						msg += "mat " + toString(i) + " albedo tex: " + FileUtils::getFilename(toStdString(mat.albedo_texture->key)) + "\n";
						msg += "mat " + toString(i) + " albedo tex: " + toString(mat.albedo_texture->xRes()) + "x" + toString(mat.albedo_texture->yRes()) + " (" + getNiceByteSize(mat.albedo_texture->getTotalStorageSizeB()) + "), " + 
							getStringForGLInternalFormat(mat.albedo_texture->getInternalFormat()) + " \n";
					}
					msg += "mat " + toString(i) + " colourTexHasAlpha(): " + toString(selected_ob->materials[i]->colourTexHasAlpha()) + "\n";

					if(mat.lightmap_texture)
					{
						msg += "\n";
						msg += "lightmap: " + toString(mat.lightmap_texture->xRes()) + "x" + toString(mat.lightmap_texture->yRes()) + " (" + getNiceByteSize(mat.lightmap_texture->getTotalStorageSizeB()) + ")\n";
					}
				}
			}
		}

		msg += std::string("----------------------------------------\n");
	}

#if TRACE_ALLOCATIONS
	msg += "---------------------\n";
	msg += "total allocated B: " + ::getMBSizeString(MemAlloc::getTotalAllocatedB()) + "\n";
	msg += "high water mark B: " + ::getMBSizeString(MemAlloc::getHighWaterMarkB()) + "\n";
	msg += "num active allocs: " + ::toString(MemAlloc::getNumActiveAllocations()) + "\n";
	msg += "num allocs:        " + ::toString(MemAlloc::getNumAllocations()) + "\n";
	msg += "---------------------\n";
#endif

	if(do_memory_diagnostics)
		msg += getMemoryDiagnosticsString();

	if(opengl_engine.nonNull() && do_graphics_diagnostics)
	{
		msg += "------------Graphics------------\n";
		msg += opengl_engine->getDiagnostics() + "\n";
		//msg += "GL widget valid: " + boolToString(isValid()) + "\n";
		//msg += "GL format has OpenGL: " + boolToString(format().hasOpenGL()) + "\n";
		//msg += "GL format OpenGL profile: " + toString((int)ui->glWidget->format().profile()) + "\n";
		//msg += "OpenGL engine initialised: " + boolToString(opengl_engine->initSucceeded()) + "\n";
		msg += "-------------------------------\n";

		// Only shown when there is a splat object in the world - getDiagnostics() returns an empty string otherwise.
		const std::string splat_diagnostics = opengl_engine->getSplatRenderer().getDiagnostics();
		if(!splat_diagnostics.empty())
		{
			msg += "----------Splat clouds---------\n";
			msg += splat_diagnostics;
			msg += "-------------------------------\n";
		}
	}

	// Only show physics details when physicsDiagnosticsCheckBox is checked.  Works around problem of physics_world->getDiagnostics() being slow, which causes stutters.
	if(physics_world.nonNull() && do_physics_diagnostics)
	{
		msg += "------------Physics------------\n";
		msg += "physics CPU time: " + doubleToStringNSigFigs(last_physics_sim_time * 1000, 3) + " ms\n";
		msg += physics_world->getDiagnostics();
		msg += "------------------------------\n";
	}

	if(terrain_system.nonNull() && do_terrain_diagnostics)
	{
		msg += "------------Terrain------------\n";
		msg += terrain_system->getDiagnostics();
		msg += "-------------------------------\n";
	}

	size_t num_lod_chunks = 0;
	if(this->world_state)
	{
		WorldStateLock lock(this->world_state->mutex);
		num_lod_chunks = this->world_state->lod_chunks.size();
	}

	//if(animated_texture_manager)
	//	msg += animated_texture_manager->diagnostics();

	msg += "FPS: " + doubleToStringNDecimalPlaces(this->last_fps, 1) + "\n";
	msg += "main loop CPU time: " + doubleToStringNSigFigs(last_timerEvent_CPU_work_elapsed * 1000, 3) + " ms\n";
	msg += "main loop updateGL time: " + doubleToStringNSigFigs(last_updateGL_time * 1000, 3) + " ms\n";
	msg += "physics CPU time: " + doubleToStringNSigFigs(last_physics_sim_time * 1000, 3) + " ms\n";
	msg += "last_animated_tex_time: " + doubleToStringNSigFigs(this->last_animated_tex_time * 1000, 3) + " ms\n";
	msg += "last_num_gif_textures_processed: " + toString(last_num_gif_textures_processed) + "\n";
	msg += "last_num_mp4_textures_processed: " + toString(last_num_mp4_textures_processed) + "\n";
	msg += "last_eval_script_time: " + doubleToStringNSigFigs(last_eval_script_time * 1000, 3) + "ms\n";
	msg += "num obs with scripts: " + toString(obs_with_scripts.size()) + "\n";
	msg += "last_num_scripts_processed: " + toString(last_num_scripts_processed) + "\n";
	msg += "num LOD chunks: " + toString(num_lod_chunks) + "\n";
	msg += "download queue size: " + toString(this->download_queue.size()) + "\n";
	msg += "last_model_and_tex_loading_time: " + doubleToStringNSigFigs(this->last_model_and_tex_loading_time * 1000, 3) + " ms\n";
	msg += "load_item_queue: " + toString(load_item_queue.size()) + "\n";
	msg += "model_and_texture_loader_task_manager unfinished tasks: " + toString(model_and_texture_loader_task_manager.getNumUnfinishedTasks()) + "\n";
	msg += "model_loaded_messages_to_process: " + toString(model_loaded_messages_to_process.size()) + "\n";
	msg += "texture_loaded_messages_to_process: " + toString(texture_loaded_messages_to_process.size()) + "\n";
	msg += "async_model_loaded_messages_to_process: " + toString(async_model_loaded_messages_to_process.size()) + "\n";
	msg += "async_texture_loaded_messages_to_process: " + toString(async_texture_loaded_messages_to_process.size()) + "\n";
	msg += "stack allocator high water mark: " + getNiceByteSize(stack_allocator.highWaterMark()) + " / " + getNiceByteSize(stack_allocator.size()) + "\n";
	msg += "using Segment Heap: " + boolToString(MemAlloc::isSegmentHeap()) + "\n";


#ifdef NDEBUG
	#ifdef BUILD_TESTS
	msg += "Build config: RelWithDebInfo (NDEBUG and BUILD_TESTS defined)\n";
	#else
	msg += "Build config: Release (NDEBUG defined and BUILD_TESTS not defined)\n";
	#endif
#else
	msg += "Build config: Debug (NDEBUG not defined)\n";
#endif

	if(opengl_engine.nonNull() && opengl_engine->mem_allocator.nonNull())
	{
		msg += "---------------OpenGL Mem Allocator-----------------\n";
		msg += std::string(opengl_engine->mem_allocator->getDiagnostics().c_str());
		msg += "---------------------------------------------\n";
	}
	if(worker_allocator)
	{
		msg += "---------------Worker Mem Allocator-----------------\n";
		msg += std::string(worker_allocator->getDiagnostics().c_str());
		msg += "---------------------------------------------\n";
	}

	if(texture_server.nonNull())
		msg += "texture_server total mem usage:         " + getNiceByteSize(this->texture_server->getTotalMemUsage()) + "\n";

	msg += this->mesh_manager.getDiagnostics();

	msg += "------------Resource Manager------------\n";
	msg += resource_manager->getDiagnostics();
	msg += "----------------------------------------\n";

	{
		msg += "\nAudio engine:\n";
		{
			Lock lock(audio_engine.mutex);
			msg += "Num audio obs: " + toString(audio_obs.size()) + "\n";
			msg += "Num active audio sources: " + toString(audio_engine.audio_sources.size()) + "\n";
		}
		/*msg += "Audio sources\n";
		Lock lock(audio_engine.mutex);
		for(auto it = audio_engine.audio_sources.begin(); it != audio_engine.audio_sources.end(); ++it)
		{
		msg += (*it)->debugname + "\n";
		}*/
	}

	/*{ // Proximity loader is currently disabled.
		msg += "Proximity loader:\n";
		msg += proximity_loader.getDiagnostics() + "\n";
	}*/

	

	return msg;
}


void GUIClient::diagnosticsSettingsChanged()
{
	const bool show_chunk_vis_aabb = ui_interface->diagnosticsVisible() && ui_interface->showLodChunksVisEnabled();

	WorldStateLock lock(this->world_state->mutex);
	
	for(auto it = world_state->lod_chunks.begin(); it != world_state->lod_chunks.end(); ++it)
	{
		LODChunk* chunk = it->second.ptr();
		
		if(show_chunk_vis_aabb)
		{
			if(!chunk->getMeshURL().empty()) // Don't visualise empty chunks
			{
				const Vec4f chunk_min = Vec4f(chunk->coords.x * chunk_w, chunk->coords.y * chunk_w, -20, 1);
				const Vec4f chunk_max = Vec4f((chunk->coords.x + 1) * chunk_w, (chunk->coords.y + 1) * chunk_w, 30, 1);

				chunk->diagnostics_gl_ob = opengl_engine->makeCuboidEdgeAABBObject(chunk_min, chunk_max, Colour4f(0.3f, 0.8f, 0.3f, 1.f));

				if(chunk->graphics_ob_in_engine)
					opengl_engine->addObject(chunk->diagnostics_gl_ob);
			}
		}
		else
		{
			if(chunk->diagnostics_gl_ob && chunk->graphics_ob_in_engine)
				opengl_engine->removeObject(chunk->diagnostics_gl_ob);
		}
	}

	for(auto it = vehicle_controllers.begin(); it != vehicle_controllers.end(); ++it)
	{
		VehiclePhysics* controller = it->second.ptr();
		controller->setDebugVisEnabled(ui_interface->showVehiclePhysicsVisEnabled(), *opengl_engine);
	}
}


void GUIClient::physicsObjectEnteredWater(PhysicsObject& physics_ob)
{
	const float ob_width = myMax(physics_ob.getAABBoxWS().axisLength(0), physics_ob.getAABBoxWS().axisLength(1));

	Vec4f foam_pos = physics_ob.getAABBoxWS().centroid();
	foam_pos[2] = physics_world->getWaterZ();

	terrain_decal_manager->addFoamDecal(foam_pos, ob_width, /*opacity=*/1.f, TerrainDecalManager::DecalType_ThickFoam);

	const float ob_speed = physics_world->getObjectLinearVelocity(physics_ob).length();

	// Add splash particle(s)
	for(int i=0; i<40; ++i)
	{
		Vec4f splash_pos = foam_pos + Vec4f(
			(-0.5f + rng.unitRandom()) * physics_ob.getAABBoxWS().axisLength(0),
			(-0.5f + rng.unitRandom()) * physics_ob.getAABBoxWS().axisLength(1),
			0,0
		);

		Particle particle;
		particle.pos = splash_pos;
		particle.area = 0.000001f;
		const float xy_spread = 1.f;
		const float splash_particle_speed = ob_speed * 0.5f;
		particle.vel = Vec4f(xy_spread * (-0.5f + rng.unitRandom()), xy_spread * (-0.5f + rng.unitRandom()), rng.unitRandom() * 2, 0) * splash_particle_speed;
		particle.colour = Colour3f(0.7f);
		particle.dopacity_dt = -0.6f;
		particle.particle_type = Particle::ParticleType_Foam;
		particle.theta = rng.unitRandom() * Maths::get2Pi<float>();
		particle.width = 0.5f;
		particle.dwidth_dt = splash_particle_speed * 0.5f;
		particle.die_when_hit_surface = true;
		particle_manager->addParticle(particle);
	}
}


// NOTE: called from threads other than the main thread, needs to be threadsafe
void GUIClient::contactAdded(const JPH::Body& inBody1, const JPH::Body& inBody2, const JPH::ContactManifold& contact_manifold)
{
	const Vec4f av_vel = toVec4fVec(inBody1.GetLinearVelocity() + inBody2.GetLinearVelocity()) * 0.5f;
	for(JPH::uint i=0; i<contact_manifold.mRelativeContactPointsOn1.size(); ++i)
	{
		Particle particle;
		particle.pos = toVec4fPos(contact_manifold.mBaseOffset + contact_manifold.mRelativeContactPointsOn1[i]);
		particle.area = 0.0001f;
		particle.vel = av_vel + Vec4f(-1 + 2*rng.unitRandom(),-1 + 2*rng.unitRandom(), rng.unitRandom() * 2, 0) * 1.f;
		particle.colour = Colour3f(0.6f, 0.4f, 0.3f);
		particle.width = 0.1f;

		// Add to particles_creation_buf to create in main thread later
		{
			Lock lock(particles_creation_buf_mutex);
			this->particles_creation_buf.push_back(particle);
		}
	}
}


// NOTE: called from threads other than the main thread, needs to be threadsafe
void GUIClient::contactPersisted(const JPH::Body &inBody1, const JPH::Body &inBody2, const JPH::ContactManifold& contact_manifold)
{
	const JPH::Vec3 relative_vel = inBody1.GetLinearVelocity() - inBody2.GetLinearVelocity();
	if(relative_vel.LengthSq() > Maths::square(3.0f))
	{
		const Vec4f av_vel = toVec4fVec(inBody1.GetLinearVelocity() + inBody2.GetLinearVelocity()) * 0.5f;
		for(JPH::uint i=0; i<contact_manifold.mRelativeContactPointsOn1.size(); ++i)
		{
			Particle particle;
			particle.pos = toVec4fPos(contact_manifold.mBaseOffset + contact_manifold.mRelativeContactPointsOn1[i]);
			particle.area = 0.0001f;
			particle.vel = av_vel + Vec4f(-1 + 2*rng.unitRandom(),-1 + 2*rng.unitRandom(), rng.unitRandom() * 2, 0) * 1.f;
			particle.colour = Colour3f(0.6f, 0.4f, 0.3f);
			particle.width = 0.1f;

			// Add to particles_creation_buf to create in main thread later
			{
				Lock lock(particles_creation_buf_mutex);
				this->particles_creation_buf.push_back(particle);
			}
		}
	}
}


Reference<TextureLoadedThreadMessage> GUIClient::allocTextureLoadedThreadMessage()
{
	glare::FastPoolAllocator::AllocResult res = this->texture_loaded_msg_allocator->alloc();
	Reference<TextureLoadedThreadMessage> msg = new (res.ptr) TextureLoadedThreadMessage();
	
	msg->allocator = texture_loaded_msg_allocator.ptr();
	msg->allocation_index = res.index;
	return msg;
}


static const double PHYSICS_ONWERSHIP_PERIOD = 10.0;

bool GUIClient::isObjectPhysicsOwnedBySelf(WorldObject& ob, double global_time) const
{
	return (ob.physics_owner_id == (uint32)this->client_avatar_uid.value()) && 
		((global_time - ob.last_physics_ownership_change_global_time) < PHYSICS_ONWERSHIP_PERIOD);
}


bool GUIClient::isObjectPhysicsOwnedByOther(WorldObject& ob, double global_time) const
{
	return (ob.physics_owner_id != std::numeric_limits<uint32>::max()) && // If the owner is a valid UID,
		(ob.physics_owner_id != (uint32)this->client_avatar_uid.value()) && // and the owner is not us,
		((global_time - ob.last_physics_ownership_change_global_time) < PHYSICS_ONWERSHIP_PERIOD); // And the ownership is still valid
}


bool GUIClient::isObjectPhysicsOwned(WorldObject& ob, double global_time)
{
	return (ob.physics_owner_id != std::numeric_limits<uint32>::max()) && // If the owner is a valid UID,
		((global_time - ob.last_physics_ownership_change_global_time) < PHYSICS_ONWERSHIP_PERIOD); // And the ownership is still valid
}


bool GUIClient::isObjectVehicleBeingDrivenByOther(WorldObject& ob)
{
	return doesVehicleHaveAvatarInSeat(ob, /*seat_index=*/0);
}


bool GUIClient::doesVehicleHaveAvatarInSeat(WorldObject& ob, uint32 seat_index) const
{
	// Iterate over all avatars (slow linear time of course!), see if any are in the drivers seat of this vehicle object.
	for(auto it = this->world_state->avatars.begin(); it != this->world_state->avatars.end(); ++it)
	{
		const Avatar* avatar = it->second.getPointer();
		if(avatar->entered_vehicle.ptr() == &ob && avatar->vehicle_seat_index == seat_index)
			return true;
	}
	return false;
}


bool GUIClient::isAvatarSittingOnSeat(WorldObject& seat_ob) const
{
	Lock lock(this->world_state->mutex);

	// Iterate over all avatars (slow linear time of course!), see if any are sitting on this seat.
	for(auto it = this->world_state->avatars.begin(); it != this->world_state->avatars.end(); ++it)
	{
		const Avatar* avatar = it->second.getPointer();
		if(avatar->sitting_on_seat.ptr() == &seat_ob)
			return true;
	}
	return false;
}


// Destroy vehicle controllers that are controlling the world object 'ob', as Jolt hits asserts if physics object is swapped out under it.
void GUIClient::destroyVehiclePhysicsControllingObject(WorldObject* ob)
{
	vehicle_controllers.erase(ob);

	if(vehicle_controller_inside.nonNull() && vehicle_controller_inside->getControlledObject() == ob)
		vehicle_controller_inside = NULL;
	
	// Also clear if we're sitting on this object
	if(seat_sitting_on == ob)
		seat_sitting_on = NULL;
}


void GUIClient::takePhysicsOwnershipOfObject(WorldObject& ob, double global_time)
{
	ob.physics_owner_id = (uint32)this->client_avatar_uid.value();
	ob.last_physics_ownership_change_global_time = global_time;


	// Send ObjectPhysicsOwnershipTaken message to server.
	MessageUtils::initPacket(scratch_packet, Protocol::ObjectPhysicsOwnershipTaken);
	writeToStream(ob.uid, scratch_packet);
	scratch_packet.writeUInt32((uint32)this->client_avatar_uid.value());
	scratch_packet.writeDouble(global_time);
	scratch_packet.writeUInt32(0); // Write flags.  Don't set renewal bit.
	enqueueMessageToSend(*this->client_thread, scratch_packet);
}


void GUIClient::checkRenewalOfPhysicsOwnershipOfObject(WorldObject& ob, double global_time)
{
	assert(isObjectPhysicsOwnedBySelf(ob, global_time)); // This should only be called when we already own the object

	if((global_time - ob.last_physics_ownership_change_global_time) > PHYSICS_ONWERSHIP_PERIOD / 2)
	{
		// conPrint("Renewing physics ownership of object");

		// Time to renew:
		ob.last_physics_ownership_change_global_time = global_time;

		// Send ObjectPhysicsOwnershipTaken message to server.
		MessageUtils::initPacket(scratch_packet, Protocol::ObjectPhysicsOwnershipTaken);
		writeToStream(ob.uid, scratch_packet);
		scratch_packet.writeUInt32((uint32)this->client_avatar_uid.value());
		scratch_packet.writeDouble(global_time);
		scratch_packet.writeUInt32(1); // Write flags.  1: renewal flag bit.
		enqueueMessageToSend(*this->client_thread, scratch_packet);
	}
}


// Update position of voxel edit markers (and add/remove them as needed) if we are editing voxels
void GUIClient::updateVoxelEditMarkers(const MouseCursorState& mouse_cursor_state)
{
	bool should_display_voxel_edit_marker = false;
	bool should_display_voxel_edit_face_marker = false;
	if(selectedObjectIsVoxelOb())
	{
		// NOTE: Stupid qt: QApplication::keyboardModifiers() doesn't update properly when just CTRL is pressed/released, without any other events.
		// So use GetAsyncKeyState on Windows, since it actually works.
#if defined(_WIN32)
		//const bool ctrl_key_down = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
		//const bool alt_key_down = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0; // alt = VK_MENU
#else
		//const Qt::KeyboardModifiers modifiers = QApplication::keyboardModifiers();
		//const bool ctrl_key_down = (modifiers & Qt::ControlModifier) != 0;
		//const bool alt_key_down  = (modifiers & Qt::AltModifier)     != 0;
#endif

		if(mouse_cursor_state.ctrl_key_down || mouse_cursor_state.alt_key_down)
		{
			//const QPoint mouse_point = ui->glWidget->mapFromGlobal(QCursor::pos());

			const Vec4f origin = this->cam_controller.getPosition().toVec4fPoint();
			const Vec4f dir = getDirForPixelTrace(mouse_cursor_state.cursor_pos.x, mouse_cursor_state.cursor_pos.y);
			RayTraceResult results;
			this->physics_world->traceRay(origin, dir, /*max_t=*/1.0e5f, /*ignore body id=*/JPH::BodyID(), results);
			if(results.hit_object)
			{
				const Vec4f hitpos_ws = origin + dir*results.hit_t;

				const WorldObjectRef selected_ob = getSingleSelectedOb();
				if(selected_ob.nonNull())
				{
					const bool have_edit_permissions = objectModificationAllowedWithMsg(*selected_ob, "edit");
					if(have_edit_permissions)
					{
						const float current_voxel_w = 1;

						Matrix4f ob_to_world = obToWorldMatrix(*selected_ob);
						Matrix4f world_to_ob = worldToObMatrix(*selected_ob);

						if(mouse_cursor_state.ctrl_key_down)
						{
							const Vec4f point_off_surface = hitpos_ws + results.hit_normal_ws * (current_voxel_w * 1.0e-3f);
							const Vec4f point_os = world_to_ob * point_off_surface;
							const Vec4f point_os_voxel_space = point_os / current_voxel_w;
							Vec3<int> voxel_indices((int)floor(point_os_voxel_space[0]), (int)floor(point_os_voxel_space[1]), (int)floor(point_os_voxel_space[2]));

							this->voxel_edit_marker->ob_to_world_matrix = ob_to_world * Matrix4f::translationMatrix(voxel_indices.x * current_voxel_w, voxel_indices.y * current_voxel_w, voxel_indices.z * current_voxel_w) *
								Matrix4f::uniformScaleMatrix(current_voxel_w);
							if(!voxel_edit_marker_in_engine)
							{
								opengl_engine->addObject(this->voxel_edit_marker);
								this->voxel_edit_marker_in_engine = true;
							}
							else
							{
								opengl_engine->updateObjectTransformData(*this->voxel_edit_marker);
							}
							
							// Work out transform matrix so that the voxel_edit_face_marker (a quad) is rotated and placed against the voxel face that the ray trace hit.
							// The quad lies on the z-plane in object space.
							const Vec4f normal_os = normalise(ob_to_world.transposeMult3Vector(results.hit_normal_ws));
							const float off_surf_nudge = 0.01f;
							Matrix4f m;
							if(fabs(normal_os[0]) > fabs(normal_os[1]) && fabs(normal_os[0]) > fabs(normal_os[2])) // If largest magnitude component is x:
							{
								if(normal_os[0] > 0) // if normal is +x:
									m = Matrix4f::translationMatrix(off_surf_nudge, 0, 0)     * Matrix4f::rotationAroundYAxis(-Maths::pi_2<float>());
								else // else if normal is -x:
									m = Matrix4f::translationMatrix(1 - off_surf_nudge, 0, 0) * Matrix4f::rotationAroundYAxis(-Maths::pi_2<float>());
							}
							else if(fabs(normal_os[1]) > fabs(normal_os[0]) && fabs(normal_os[1]) > fabs(normal_os[2])) // If largest magnitude component is y:
							{
								if(normal_os[1] > 0) // if normal is +y:
									m = Matrix4f::translationMatrix(0, off_surf_nudge, 0)     * Matrix4f::rotationAroundXAxis(Maths::pi_2<float>());
								else // else if normal is -y:
									m = Matrix4f::translationMatrix(0, 1 - off_surf_nudge, 0) * Matrix4f::rotationAroundXAxis(Maths::pi_2<float>());
							}
							else // Else if largest magnitude component is z:
							{
								if(normal_os[2] > 0) // if normal is +Z:
									m = Matrix4f::translationMatrix(0, 0, off_surf_nudge);
								else // else if normal is -z:
									m = Matrix4f::translationMatrix(0, 0, 1 - off_surf_nudge);
							}
							this->voxel_edit_face_marker->ob_to_world_matrix = ob_to_world * Matrix4f::translationMatrix(voxel_indices.x * current_voxel_w, voxel_indices.y * current_voxel_w, voxel_indices.z * current_voxel_w) *
								Matrix4f::uniformScaleMatrix(current_voxel_w) * m;

							if(!voxel_edit_face_marker_in_engine)
							{
								opengl_engine->addObject(this->voxel_edit_face_marker);
								voxel_edit_face_marker_in_engine = true;
							}
							else
							{
								opengl_engine->updateObjectTransformData(*this->voxel_edit_face_marker);
							}

							should_display_voxel_edit_marker = true;
							should_display_voxel_edit_face_marker = true;

							this->voxel_edit_marker->materials[0].albedo_linear_rgb = toLinearSRGB(Colour3f(0.1, 0.9, 0.2));
							opengl_engine->objectMaterialsUpdated(*this->voxel_edit_marker);

						}
						else if(mouse_cursor_state.alt_key_down)
						{
							const Vec4f point_under_surface = hitpos_ws - results.hit_normal_ws * (current_voxel_w * 1.0e-3f);
							const Vec4f point_os = world_to_ob * point_under_surface;
							const Vec4f point_os_voxel_space = point_os / current_voxel_w;
							Vec3<int> voxel_indices((int)floor(point_os_voxel_space[0]), (int)floor(point_os_voxel_space[1]), (int)floor(point_os_voxel_space[2]));

							
							const float extra_voxel_w = 0.01f; // Make scale a bit bigger so can be seen around target voxel.
							this->voxel_edit_marker->ob_to_world_matrix = ob_to_world * Matrix4f::translationMatrix(
								voxel_indices.x * current_voxel_w - current_voxel_w * extra_voxel_w,
								voxel_indices.y * current_voxel_w - current_voxel_w * extra_voxel_w,
								voxel_indices.z * current_voxel_w - current_voxel_w * extra_voxel_w
								) *
								Matrix4f::uniformScaleMatrix(current_voxel_w * (1 + extra_voxel_w*2));
							if(!voxel_edit_marker_in_engine)
							{
								opengl_engine->addObject(this->voxel_edit_marker);
								this->voxel_edit_marker_in_engine = true;
							}
							else
							{
								opengl_engine->updateObjectTransformData(*this->voxel_edit_marker);
							}

							should_display_voxel_edit_marker = true;
							
							this->voxel_edit_marker->materials[0].albedo_linear_rgb = toLinearSRGB(Colour3f(0.9, 0.1, 0.1));
							opengl_engine->objectMaterialsUpdated(*this->voxel_edit_marker);
						}
					}
				}
			}
		}
	}

	// Remove edit markers from 3d engine if they shouldn't be displayed currently.
	if(voxel_edit_marker_in_engine && !should_display_voxel_edit_marker)
	{
		opengl_engine->removeObject(this->voxel_edit_marker);
		voxel_edit_marker_in_engine = false;
	}
	if(voxel_edit_face_marker_in_engine && !should_display_voxel_edit_face_marker)
	{
		opengl_engine->removeObject(this->voxel_edit_face_marker);
		voxel_edit_face_marker_in_engine = false;
	}
}


// Returns true if this user has permissions to create an object at new_ob_pos
bool GUIClient::haveParcelObjectCreatePermissions(const Vec3d& new_ob_pos, bool& ob_pos_in_parcel_out)
{
	ob_pos_in_parcel_out = false;

	if(isGodUser(this->logged_in_user_id))
	{
		ob_pos_in_parcel_out = true; // Just treat as in parcel.
		return true;
	}

	// If this is the world of the user:
	if(this->connected_world_details.owner_id == this->logged_in_user_id)
	{
		ob_pos_in_parcel_out = true; // Just treat as in parcel.
		return true;
	}

	// World-gardeners can create objects anywhere.
	if(BitUtils::isBitSet(logged_in_user_flags, User::WORLD_GARDENER_FLAG))
	{
		ob_pos_in_parcel_out = true; // Just treat as in parcel.
		return true;
	}

	// See if the user is in a parcel that they have write permissions for.
	// For now just do a linear scan over parcels
	bool have_creation_perms = false;
	{
		Lock lock(world_state->mutex);
		for(auto& it : world_state->parcels)
		{
			const Parcel* parcel = it.second.ptr();

			if(parcel->pointInParcel(new_ob_pos))
			{
				ob_pos_in_parcel_out = true;

				// Is this user one of the writers or admins for this parcel?
				if(parcel->userHasWritePerms(this->logged_in_user_id))
				{
					have_creation_perms = true;
					break;
				}
				else
				{
					//showErrorNotification("You do not have write permissions, and are not an admin for this parcel.");
				}
			}
		}
	}

	//if(!in_parcel)
	//	showErrorNotification("You can only create objects in a parcel that you have write permissions for.");

	return have_creation_perms;
}


bool GUIClient::haveObjectWritePermissions(const WorldObject& ob, const js::AABBox& new_aabb_ws, bool& ob_pos_in_parcel_out)
{
	ob_pos_in_parcel_out = false;

	if(isGodUser(this->logged_in_user_id))
	{
		ob_pos_in_parcel_out = true; // Just treat as in parcel.
		return true;
	}

	// If this is the world of the user:
	if(this->connected_world_details.owner_id == this->logged_in_user_id)
	{
		ob_pos_in_parcel_out = true; // Just treat as in parcel.
		return true;
	}

	// World-gardeners can move objects that they created anywhere.
	if(BitUtils::isBitSet(logged_in_user_flags, User::WORLD_GARDENER_FLAG) &&
		(ob.creator_id == this->logged_in_user_id))
	{
		ob_pos_in_parcel_out = true; // Just treat as in parcel.
		return true;
	}

	// We have write permissions for the current transform iff we have write permissions
	// for every parcel the AABB of the object intersects.
	bool have_creation_perms = true;
	{
		Lock lock(world_state->mutex);
		for(auto& it : world_state->parcels)
		{
			const Parcel* parcel = it.second.ptr();

			if(parcel->AABBIntersectsParcel(new_aabb_ws))
			{
				ob_pos_in_parcel_out = true;

				// Is this user one of the writers or admins for this parcel?
				if(!parcel->userHasWritePerms(this->logged_in_user_id))
					have_creation_perms = false;
			}
		}
	}

	return have_creation_perms;
}


// If the object was not in a parcel with write permissions at all, returns false.
// If the object can not be made to fit in the current parcel, returns false.
// new_ob_pos_out is set to new, clamped position.
bool GUIClient::clampObjectPositionToParcelForNewTransform(const WorldObject& ob, const Vec3d& old_ob_pos,
	const Matrix4f& tentative_to_world_matrix,
	js::Vector<EdgeMarker, 16>& edge_markers_out, Vec3d& new_ob_pos_out)
{
	edge_markers_out.resize(0);
	bool have_creation_perms = false;
	Vec3d parcel_aabb_min;
	Vec3d parcel_aabb_max;

	if(isGodUser(this->logged_in_user_id) || (this->connected_world_details.owner_id == this->logged_in_user_id) || // If god user, or if this is the world of the user:
		(BitUtils::isBitSet(logged_in_user_flags, User::WORLD_GARDENER_FLAG) && (ob.creator_id == this->logged_in_user_id)) || // Or if the user is a world-gardener, and they created this object
		((ob.creator_id == this->logged_in_user_id) && BitUtils::isBitSet(ob.flags, WorldObject::SUMMONED_FLAG))) // Or if the user created this object by summoning it (e.g. this is their bike or hovercar).
	{
		const Vec4f newpos = tentative_to_world_matrix.getColumn(3);
		new_ob_pos_out = Vec3d(newpos[0], newpos[1], newpos[2]); // New object position
		return true;
	}

	// Work out what parcel the object is in currently (e.g. what parcel old_ob_pos is in)
	{
		const Parcel* ob_parcel = NULL;
		Lock lock(world_state->mutex);
		for(auto& it : world_state->parcels)
		{
			const Parcel* parcel = it.second.ptr();

			if(parcel->pointInParcel(old_ob_pos))
			{
				// Is this user one of the writers or admins for this parcel?

				if(parcel->userHasWritePerms(this->logged_in_user_id))
				{
					have_creation_perms = true;
					ob_parcel = parcel;
					parcel_aabb_min = parcel->aabb_min;
					parcel_aabb_max = parcel->aabb_max;
					break;
				}
			}
		}

		// Work out if there are any adjacent parcels to ob_parcel.
		if(ob_parcel)
		{
			for(auto& it : world_state->parcels)
			{
				const Parcel* parcel = it.second.ptr();
				if(parcel->isAdjacentTo(*ob_parcel) && parcel->userHasWritePerms(this->logged_in_user_id))
				{
					// Enlarge AABB to include parcel AABB
					parcel_aabb_min = min(parcel_aabb_min, parcel->aabb_min);
					parcel_aabb_max = max(parcel_aabb_max, parcel->aabb_max);
				}
			}
		}
	} // End lock scope

	if(have_creation_perms)
	{
		// Get the AABB corresponding to tentative_new_ob_pos.
		// Use the world object's own object-space AABB rather than the GL object's: splat objects have no GLObject, since
		// they are drawn by GaussianSplatRenderer.
		const js::AABBox ten_new_aabb_ws = ob.getAABBOS().transformedAABBFast(tentative_to_world_matrix);

		// Constrain tentative ob pos so that the tentative new aabb lies in parcel.
		// This will have no effect if tentative new AABB is already in the parcel.
		Vec4f dpos(0.0f);
		if(ten_new_aabb_ws.min_[0] < (float)parcel_aabb_min.x) dpos[0] += ((float)parcel_aabb_min.x - ten_new_aabb_ws.min_[0]);
		if(ten_new_aabb_ws.min_[1] < (float)parcel_aabb_min.y) dpos[1] += ((float)parcel_aabb_min.y - ten_new_aabb_ws.min_[1]);
		if(ten_new_aabb_ws.min_[2] < (float)parcel_aabb_min.z) dpos[2] += ((float)parcel_aabb_min.z - ten_new_aabb_ws.min_[2]);
			
		if(ten_new_aabb_ws.max_[0] > (float)parcel_aabb_max.x) dpos[0] += ((float)parcel_aabb_max.x - ten_new_aabb_ws.max_[0]);
		if(ten_new_aabb_ws.max_[1] > (float)parcel_aabb_max.y) dpos[1] += ((float)parcel_aabb_max.y - ten_new_aabb_ws.max_[1]);
		if(ten_new_aabb_ws.max_[2] > (float)parcel_aabb_max.z) dpos[2] += ((float)parcel_aabb_max.z - ten_new_aabb_ws.max_[2]);

		const js::AABBox new_aabb(ten_new_aabb_ws.min_ + dpos, ten_new_aabb_ws.max_ + dpos);
		if(!Parcel::AABBInParcelBounds(new_aabb, parcel_aabb_min, parcel_aabb_max))
			return false; // We can't fit object with new transform in parcel AABB.

		// Compute positions and normals of edge markers - visual aids to show how an object is constrained to a parcel.
		// Put them on the sides of the constrained AABB.
		const Vec4f cen = new_aabb.centroid();
		const Vec4f diff = new_aabb.max_ - new_aabb.min_;
		const Vec4f scales(myMax(diff[1], diff[2])*0.5f, myMax(diff[0], diff[1])*0.5f, myMax(diff[0], diff[1])*0.5f, 0.f);
		if(dpos[0] > 0) edge_markers_out.push_back(EdgeMarker(Vec4f(new_aabb.min_[0], cen[1], cen[2], 1.f), Vec4f(1,0,0,0), scales[0]));
		if(dpos[1] > 0) edge_markers_out.push_back(EdgeMarker(Vec4f(cen[0], new_aabb.min_[1], cen[2], 1.f), Vec4f(0,1,0,0), scales[1]));
		if(dpos[2] > 0) edge_markers_out.push_back(EdgeMarker(Vec4f(cen[0], cen[1], new_aabb.min_[2], 1.f), Vec4f(0,0,1,0), scales[2]));

		if(dpos[0] < 0) edge_markers_out.push_back(EdgeMarker(Vec4f(new_aabb.max_[0], cen[1], cen[2], 1.f), Vec4f(-1,0,0,0), scales[0]));
		if(dpos[1] < 0) edge_markers_out.push_back(EdgeMarker(Vec4f(cen[0], new_aabb.max_[1], cen[2], 1.f), Vec4f(0,-1,0,0), scales[1]));
		if(dpos[2] < 0) edge_markers_out.push_back(EdgeMarker(Vec4f(cen[0], cen[1], new_aabb.max_[2], 1.f), Vec4f(0,0,-1,0), scales[2]));

		const Vec4f newpos = tentative_to_world_matrix.getColumn(3) + dpos;
		new_ob_pos_out = Vec3d(newpos[0], newpos[1], newpos[2]); // New object position
		return true;
	}
	else
		return false;
}


// Set material COLOUR_TEX_HAS_ALPHA_FLAG and MIN_LOD_LEVEL_IS_NEGATIVE_1 as applicable
void GUIClient::setMaterialFlagsForObject(WorldObject* ob)
{
	for(size_t z=0; z<ob->materials.size(); ++z)
	{
		WorldMaterial* mat = ob->materials[z].ptr();
		if(mat)
		{
			if(!mat->colour_texture_url.empty())
			{
				if(FileUtils::fileExists(mat->colour_texture_url)) // If this was a local path:
				{
					try
					{
						const std::string local_tex_path = toStdString(mat->colour_texture_url);
						Map2DRef tex = texture_server->getTexForPath(base_dir_path, local_tex_path); // Get from texture server so it's cached.

						const bool has_alpha = LODGeneration::textureHasAlphaChannel(local_tex_path, tex);
						BitUtils::setOrZeroBit(mat->flags, WorldMaterial::COLOUR_TEX_HAS_ALPHA_FLAG, has_alpha);

						// If the texture is very high res, set minimum texture lod level to -1.  Lod level 0 will be the texture resized to 1024x1024 or below.
						const bool is_hi_res = tex->getMapWidth() > 1024 || tex->getMapHeight() > 1024;
						BitUtils::setOrZeroBit(mat->flags, WorldMaterial::MIN_LOD_LEVEL_IS_NEGATIVE_1, is_hi_res);
					}
					catch(glare::Exception& e)
					{
						conPrint("Error while trying to load texture: " + e.what());
					}
				}
			}
		}
	}
}


WorldObjectRef GUIClient::getSingleSelectedOb() const
{
	if(selected_obs.size() == 1)
		return *selected_obs.begin();
	else
		return WorldObjectRef();
}


// Create a voxel or generic (mesh) object on server.
// Convert mesh to bmesh if needed, Generate mesh LODs if needed.
// Copy files to resource dir if not there already.
// Generate referenced texture LODs.
// Send CreateObject message to server
// Throws glare::Exception on failure.
URLString GUIClient::writeMeshToResourceDirGetURL(const BatchedMeshRef& mesh, const std::string& name)
{
	// Give each write its own temp file: build scripts run on an MCP handler thread, so more than one mesh can be in flight.
	static glare::AtomicInt next_temp_mesh_index(0);
	const std::string temp_path = PlatformUtils::getTempDirPath() + "/substrata_mesh_" + toString((int64)next_temp_mesh_index.increment()) + ".bmesh";

	BatchedMesh::WriteOptions write_options;
	write_options.compression_level = 9; // The mesh is encoded once here and then read many times.
	mesh->writeToFile(temp_path, write_options);

	const uint64 mesh_hash = FileChecksum::fileChecksum(temp_path);
	const URLString mesh_URL = ResourceManager::URLForNameAndExtensionAndHash(name, "bmesh", mesh_hash);

	// An identical mesh from an earlier run hashes to the same URL, in which case there is nothing to do.
	if(!resource_manager->isFileForURLPresent(mesh_URL))
		resource_manager->copyLocalFileToResourceDir(temp_path, mesh_URL);

	try
	{
		FileUtils::deleteFile(temp_path);
	}
	catch(glare::Exception&)
	{} // Leaving a temp file behind isn't worth failing the build for.

	return mesh_URL;
}


void GUIClient::createObject(const std::string& mesh_path, BatchedMeshRef loaded_mesh, bool loaded_mesh_is_image_cube,
	const glare::AllocatorVector<Voxel, 16>& decompressed_voxels, const Vec3d& ob_pos, const Vec3f& scale, const Vec3f& axis, float angle, const std::vector<WorldMaterialRef>& materials)
{
	WorldObjectRef new_world_object = new WorldObject();

	js::AABBox aabb_os;
	if(hasExtension(mesh_path, "sog"))
	{
		// A Gaussian splat cloud.  It is uploaded as-is: there is no mesh to convert to bmesh, and no LOD levels.
		// NOTE: this is the one place where the file extension determines the object type.  Everything downstream keys off
		// object_type, not the URL extension.
		new_world_object->object_type = WorldObject::ObjectType_Splat;
		new_world_object->max_model_lod_level = 0;

		const uint64 model_hash = FileChecksum::fileChecksum(mesh_path);
		const URLString mesh_URL = ResourceManager::URLForNameAndExtensionAndHash(FileUtils::getFilename(mesh_path), "sog", model_hash);

		// Copy the .sog to the local resources dir if not already there.  UploadResourceThread will read from here.
		if(!this->resource_manager->isFileForURLPresent(mesh_URL))
			this->resource_manager->copyLocalFileToResourceDir(mesh_path, mesh_URL);

		new_world_object->model_url = mesh_URL;

		// Read the bounds out of meta.json only - this avoids decoding the (much larger) WebP planes just to place the object.
		MemMappedFile file(mesh_path);
		aabb_os = SOGDecoder::readMetaSummaryFromBuffer(file.fileData(), file.fileSize()).aabb_os;

		// Make not-collidable, as the physics rep is an AABB that contains the object, which doesn't give create collisions.
		BitUtils::zeroBit(new_world_object->flags, WorldObject::COLLIDABLE_FLAG);
	}
	else if(loaded_mesh.nonNull())
	{
		// If the user wants to load a mesh that is not a bmesh file already, convert it to bmesh.
		std::string bmesh_disk_path;
		if(!hasExtension(mesh_path, "bmesh")) 
		{
			// Save as bmesh in temp location
			bmesh_disk_path = PlatformUtils::getTempDirPath() + "/temp.bmesh";

			BatchedMesh::WriteOptions write_options;
			write_options.compression_level = 9; // Use a somewhat high compression level, as this mesh is likely to be read many times, and only encoded here.
			// TODO: show 'processing...' dialog while it compresses and saves?
			loaded_mesh->writeToFile(bmesh_disk_path, write_options);
		}
		else
		{
			bmesh_disk_path = mesh_path;
		}

		// Compute hash over model
		const uint64 model_hash = FileChecksum::fileChecksum(bmesh_disk_path);

		const std::string original_filename = loaded_mesh_is_image_cube ? "image_cube" : FileUtils::getFilename(mesh_path); // Use the original filename, not 'temp.bmesh'.
		const URLString mesh_URL = ResourceManager::URLForNameAndExtensionAndHash(original_filename, ::getExtension(bmesh_disk_path), model_hash); // Make a URL like "projectdog_png_5624080605163579508.png"

		// Copy model to local resources dir if not already there.  UploadResourceThread will read from here.
		if(!this->resource_manager->isFileForURLPresent(mesh_URL))
			this->resource_manager->copyLocalFileToResourceDir(bmesh_disk_path, mesh_URL);

		new_world_object->model_url = mesh_URL;

		aabb_os = loaded_mesh->aabb_os;

		new_world_object->max_model_lod_level = (loaded_mesh->numVerts() <= 4 * 6) ? 0 : 2; // If this is a very small model (e.g. a cuboid), don't generate LOD versions of it.

		BitUtils::setOrZeroBit(new_world_object->flags, WorldObject::MIN_MODEL_LOD_LEVEL_IS_NEGATIVE_1, (loaded_mesh->numIndices()/3) > WorldObject::MIN_MODEL_LOD_LEVEL_NEG_1_TRI_THRESHOLD);
	}
	else
	{
		// We loaded a voxel model.
		new_world_object->getDecompressedVoxels() = decompressed_voxels;
		new_world_object->compressVoxels();
		new_world_object->object_type = WorldObject::ObjectType_VoxelGroup;
		new_world_object->max_model_lod_level = (new_world_object->getDecompressedVoxels().size() > 256) ? 2 : 0;

		aabb_os = new_world_object->getDecompressedVoxelGroup().getAABB();
	}

	new_world_object->uid = UID(nextCreateObjectToken()); // A new UID will be assigned by server.
	new_world_object->materials = materials;
	new_world_object->pos = ob_pos;
	new_world_object->axis = axis;
	new_world_object->angle = angle;
	new_world_object->scale = scale;
	new_world_object->setAABBOS(aabb_os);

	setMaterialFlagsForObject(new_world_object.ptr());


	// Copy all dependencies (textures etc..) to resources dir.  UploadResourceThread will read from here.
	WorldObject::GetDependencyOptions options;
	options.tex_format_prefs = TextureFormatPreferences(/*use_basis=*/false, /*use_bc13_ktx2=*/false); // Server will want the original non-basis textures.
	options.include_lightmaps = false;
	options.get_optimised_mesh = false; // Server will want the original unoptimised mesh.
	DependencyURLSet paths;
	new_world_object->getDependencyURLSetBaseLevel(options, paths);
	for(auto it = paths.begin(); it != paths.end(); ++it)
	{
		const URLString path = it->URL;
		if(FileUtils::fileExists(path))
		{
			const uint64 hash = FileChecksum::fileChecksum(path);
			const URLString resource_URL = ResourceManager::URLForPathAndHash(toStdString(path), hash);
			this->resource_manager->copyLocalFileToResourceDir(toStdString(path), resource_URL);
		}
	}

	// Convert texture paths on the object to URLs
	new_world_object->convertLocalPathsToURLS(*this->resource_manager);

	//if(!task_manager)
	//	task_manager = new glare::TaskManager("GUIClient general task manager", myClamp<size_t>(PlatformUtils::getNumLogicalProcessors() / 2, 1, 8)); // Currently just used for LODGeneration::generateLODTexturesForMaterialsIfNotPresent().

	// Generate LOD textures for materials, if not already present on disk.
	// Note that server will also generate LOD textures, however the client may want to display a particular LOD texture immediately, so generate on the client as well.
	// 
	// LODGeneration::generateLODTexturesForMaterialsIfNotPresent(new_world_object->materials, *resource_manager, *task_manager);
	//
	// NOTE: disabled while adding basisu stuff.  For now we will just wait for the server to generate the needed files and then download them.

	// Send CreateObject message to server
	{
		MessageUtils::initPacket(scratch_packet, Protocol::CreateObject);
		new_world_object->writeToNetworkStream(scratch_packet);

		enqueueMessageToSend(*this->client_thread, scratch_packet);
	}
}


static inline bool transformsEqual(const WorldObject& a, const WorldObject& b)
{
	return a.pos == b.pos &&
		a.scale == b.scale &&
		a.axis == b.axis && 
		a.angle == b.angle;
}


// NOTE: Will probably be called from not the main thread!!!
void GUIClient::createObjectLoadedFromXML(WorldObjectRef new_world_object, PrintOutput& use_print_output)
{
	if(!this->world_state)
		return;

	if(connection_state != ServerConnectionState_Connected)
	{
		use_print_output.print("Can't create object while not connected to server.");
		return;
	}

	if(new_world_object->object_type == WorldObject::ObjectType_Generic)
	{
		BatchedMeshRef batched_mesh;
	
		if(FileUtils::fileExists(new_world_object->model_url)) // If model_url is a local file path:
		{
			const std::string original_mesh_path = toStdString(new_world_object->model_url);

			// If the user wants to load a mesh that is not a bmesh file already, convert it to bmesh.
			std::string bmesh_disk_path;
			if(!hasExtension(original_mesh_path, "bmesh")) 
			{
				// Save as bmesh in temp location
				bmesh_disk_path = PlatformUtils::getTempDirPath() + "/temp.bmesh";

				// Use makeGLObjectForModelFile() which will load materials too, unpack GLBs etc.  We don't actually need the gl object.
				ModelLoading::MakeGLObjectResults results;
				ModelLoading::makeGLObjectForModelFile(*opengl_engine, *opengl_engine->vert_buf_allocator, worker_allocator.ptr(), original_mesh_path, /*do_opengl_stuff=*/false, results);

				batched_mesh = results.batched_mesh;
				new_world_object->materials = results.materials;
				use_print_output.print("Using materials from '" + original_mesh_path + "' instead of from XML.");

				BatchedMesh::WriteOptions write_options;
				write_options.compression_level = 9; // Use a somewhat high compression level, as this mesh is likely to be read many times, and only encoded here.
				
				batched_mesh->writeToFile(bmesh_disk_path, write_options); // TODO: show 'processing...' dialog while it compresses and saves?
			}
			else
			{
				batched_mesh = BatchedMesh::readFromFile(original_mesh_path, /*mem allocator=*/NULL);
				bmesh_disk_path = original_mesh_path;
			}

			// Compute hash over model
			const uint64 model_hash = FileChecksum::fileChecksum(bmesh_disk_path);

			const std::string original_filename = FileUtils::getFilename(original_mesh_path); // Use the original filename, not 'temp.bmesh'.
			const URLString mesh_URL = ResourceManager::URLForNameAndExtensionAndHash(::eatExtension(original_filename), "bmesh", model_hash); // Make a URL like "house_5624080605163579508.bmesh"

			// Copy model to local resources dir if not already there.  UploadResourceThread will read from here.
			if(!this->resource_manager->isFileForURLPresent(mesh_URL))
				this->resource_manager->copyLocalFileToResourceDir(bmesh_disk_path, mesh_URL);

			new_world_object->model_url = mesh_URL;
		}
		else // else if model URL is an actual Substrata URL:
		{
			// We need to download it if it's not present already.
			if(!resource_manager->isFileForURLPresent(new_world_object->model_url))
			{
				use_print_output.print("Downloading model '" + toStdString(new_world_object->model_url) + "'...");
				DownloadingResourceInfo info;
				// NOTE: don't have valid object UID here.  
				// Just hack isDownloadingResourceCurrentlyNeeded() to return true by setting used_by_other.
				info.used_by_other = true;
				startDownloadingResource(new_world_object->model_url, this->cam_controller.getPosition().toVec4fPoint(), 1.f, DownloadingResourceInfo());
				
				// Wait until downloaded...
				Timer timer;
				while(!resource_manager->isFileForURLPresent(new_world_object->model_url))
				{
					if(timer.elapsed() > 30)
						throw glare::Exception("Failed to download model resource from URL '" + toStdString(new_world_object->model_url) + "' in 30 s, abandoning object creation. (ob UID: " + new_world_object->uid.toString() + ")");
					if(resource_manager->isInDownloadFailedURLs(new_world_object->model_url))
						throw glare::Exception("Failed to download model resource from URL '" + toStdString(new_world_object->model_url) + "', abandoning object creation. (ob UID: " + new_world_object->uid.toString() + ")");

					PlatformUtils::Sleep(5);
				}
			}


			// Resource is present locally.
			// Load mesh from disk.  TODO: cache loaded meshes for this method
			batched_mesh = BatchedMesh::readFromFile(resource_manager->pathForURL(new_world_object->model_url), /*mem allocator=*/NULL); // NOTE: assuming URLs are bmeshes.
		}

		new_world_object->setAABBOS(batched_mesh->aabb_os);
		new_world_object->max_model_lod_level = (batched_mesh->numVerts() <= 4 * 6) ? 0 : 2; // If this is a very small model (e.g. a cuboid), don't generate LOD versions of it.
		BitUtils::setOrZeroBit(new_world_object->flags, WorldObject::MIN_MODEL_LOD_LEVEL_IS_NEGATIVE_1, (batched_mesh->numIndices()/3) > WorldObject::MIN_MODEL_LOD_LEVEL_NEG_1_TRI_THRESHOLD);
	}

	// Search for an existing object with the same model url or voxel group and transform.
	// If found, don't create a new object, as we assume the user doesn't want duplicate objects with the same transform.
	{
		WorldStateLock lock(this->world_state->mutex);
		for(auto it = world_state->objects.valuesBegin(); it != world_state->objects.valuesEnd(); ++it)
		{
			const WorldObject* ob = it.getValue().ptr();
			if(ob->object_type == new_world_object->object_type)
			{
				if(ob->object_type == WorldObject::ObjectType_Generic)
				{
					if(transformsEqual(*ob, *new_world_object) && (ob->model_url == new_world_object->model_url))
					{
						use_print_output.print("An object with this model_url ('" + toStdString(new_world_object->model_url) + "') and position " + new_world_object->pos.toStringMaxNDecimalPlaces(2) + " is already present in world, not adding.");
						return;
					}
				}
				else if(ob->object_type == WorldObject::ObjectType_VoxelGroup)
				{
					if(transformsEqual(*ob, *new_world_object) && 
						ob->getCompressedVoxels() &&
						new_world_object->getCompressedVoxels() && 
						(*ob->getCompressedVoxels() == *new_world_object->getCompressedVoxels()))
					{
						use_print_output.print("An object with this voxel group and position " + new_world_object->pos.toStringMaxNDecimalPlaces(2) + " is already present in world, not adding.");
						return;
					}
				}
				else
				{
					// For other object types (spotlights etc.) just check position for now.
					if(transformsEqual(*ob, *new_world_object))
					{
						use_print_output.print("An object with this position " + new_world_object->pos.toStringMaxNDecimalPlaces(2) + " is already present in world, not adding.");
						return;
					}
				}
			}
		}
	}



	setMaterialFlagsForObject(new_world_object.ptr());

	{
		// Copy all dependencies (textures etc..) to resources dir.  UploadResourceThread will read from here.
		WorldObject::GetDependencyOptions options;
		options.tex_format_prefs = TextureFormatPreferences(/*use_basis=*/false, /*use_bc13_ktx2=*/false); // Server will want the original non-basis textures.
		options.include_lightmaps = false;
		options.get_optimised_mesh = false; // Server will want the original unoptimised mesh.
		DependencyURLSet paths;
		new_world_object->getDependencyURLSetBaseLevel(options, paths);
		for(auto it = paths.begin(); it != paths.end(); ++it)
		{
			const URLString path_or_URL = it->URL;
			if(FileUtils::fileExists(path_or_URL)) // If the URL is a local path:
			{
				const URLString path = path_or_URL;
				const uint64 hash = FileChecksum::fileChecksum(path);
				const URLString resource_URL = ResourceManager::URLForPathAndHash(toStdString(path), hash);
				this->resource_manager->copyLocalFileToResourceDir(toStdString(path), resource_URL);
			}
		}
	}

	// Convert texture paths on the object to URLs
	new_world_object->convertLocalPathsToURLS(*this->resource_manager);

	//if(!task_manager)
	//	task_manager = new glare::TaskManager("GUIClient general task manager", myClamp<size_t>(PlatformUtils::getNumLogicalProcessors() / 2, 1, 8)), // Currently just used for LODGeneration::generateLODTexturesForMaterialsIfNotPresent().
	//glare::TaskManager temp_task_manager("GUIClient temp task manager", myClamp<size_t>(PlatformUtils::getNumLogicalProcessors() / 2, 1, 8));

	// Generate LOD textures for materials, if not already present on disk.
	// Note that server will also generate LOD textures, however the client may want to display a particular LOD texture immediately, so generate on the client as well.
	//
	// LODGeneration::generateLODTexturesForMaterialsIfNotPresent(new_world_object->materials, *resource_manager, temp_task_manager);
	//
	// NOTE: disabled while adding basisu stuff.  For now we will just wait for the server to generate the needed files and then download them.

	// Send CreateObject message to server
	{
		use_print_output.print("Sending Create Object message to server..");
		SocketBufferOutStream temp_packet(SocketBufferOutStream::DontUseNetworkByteOrder);

		MessageUtils::initPacket(temp_packet, Protocol::CreateObject);
		new_world_object->writeToNetworkStream(temp_packet);

		enqueueMessageToSend(*this->client_thread, temp_packet);
	}
}


bool GUIClient::selectedObjectIsVoxelOb() const
{
	const WorldObjectRef selected_ob = getSingleSelectedOb();
	return selected_ob.nonNull() && selected_ob->object_type == WorldObject::ObjectType_VoxelGroup;
}


bool GUIClient::isObjectWithPosition(const Vec3d& pos)
{
	Lock lock(world_state->mutex);

	for(auto it = world_state->objects.valuesBegin(); it != world_state->objects.valuesEnd(); ++it)
	{
		WorldObject* ob = it.getValue().ptr();
		if(ob->pos == pos)
			return true;
	}
	
	return false;
}


void GUIClient::addParcelObjects()
{
	if(this->world_state.isNull())
		return;

	// Iterate over all parcels, add models for them
	Lock lock(this->world_state->mutex);
	try
	{
		for(auto& it : this->world_state->parcels)
		{
			Parcel* parcel = it.second.getPointer();
			if(parcel->opengl_engine_ob.isNull())
			{
				// Make OpenGL model for parcel:
				const bool write_perms = parcel->userHasWritePerms(this->logged_in_user_id);

				bool use_write_perms = write_perms;
				if(ui_interface->inScreenshotTakingMode()) // If we are in screenshot-taking mode, don't highlight writable parcels.
					use_write_perms = false;

				parcel->opengl_engine_ob = parcel->makeOpenGLObject(opengl_engine, use_write_perms);
				parcel->opengl_engine_ob->materials[0].shader_prog = this->parcel_shader_prog;
				parcel->opengl_engine_ob->materials[0].auto_assign_shader = false;
				opengl_engine->addObject(parcel->opengl_engine_ob); // Add to engine

				// Make physics object for parcel:
				assert(parcel->physics_object.isNull());
				parcel->physics_object = parcel->makePhysicsObject(this->parcel_cube_shape);
				physics_world->addObject(parcel->physics_object);
			}
		}
	}
	catch(glare::Exception& e)
	{
		print("Error while updating parcel graphics: " + e.what());
	}
}


void GUIClient::removeParcelObjects()
{
	// Iterate over all parcels, add models for them
	try
	{
		// Iterate over all parcels, remove models for them.
		Lock lock(this->world_state->mutex);
		for(auto& it : this->world_state->parcels)
		{
			Parcel* parcel = it.second.getPointer();
			checkRemoveObAndSetRefToNull(opengl_engine, parcel->opengl_engine_ob);
			checkRemoveObAndSetRefToNull(physics_world, parcel->physics_object);
		}
	}
	catch(glare::Exception& e)
	{
		print("Error while updating parcel graphics: " + e.what());
	}
}


void GUIClient::recolourParcelsForLoggedInState()
{
	Lock lock(this->world_state->mutex);
	for(auto& it : this->world_state->parcels)
	{
		Parcel* parcel = it.second.getPointer();
		if(parcel->opengl_engine_ob.nonNull())
		{
			const bool write_perms = parcel->userHasWritePerms(this->logged_in_user_id);

			bool use_write_perms = write_perms;
			if(ui_interface->inScreenshotTakingMode()) // If we are in screenshot-taking mode, don't highlight writable parcels.
				use_write_perms = false;

			parcel->setColourForPerms(use_write_perms);
		}
	}
}


void GUIClient::thirdPersonCameraToggled(bool enabled)
{
	this->cam_controller.setThirdPersonEnabled(enabled);

	// Add or remove our avatar opengl model.
	if(enabled)
	{
		this->setThirdPersonCameraPosition(/*dt=*/1/60.f); // Update cam_controller->third_person_cam_position etc.

		// Add our avatar model. Do this by marking it as dirty.
		WorldStateLock lock(this->world_state->mutex);
		Avatar* avatar = getOurAvatar(lock);
		if(avatar)
			avatar->other_dirty = true;
	}
	else
	{
		// Remove our avatar model
		WorldStateLock lock(this->world_state->mutex);
		Avatar* avatar = getOurAvatar(lock);
		if(avatar)
		{
			avatar->graphics.destroy(*opengl_engine, *physics_world, /*destroy gear models=*/true);

			// Remove nametag OpenGL object
			checkRemoveObAndSetRefToNull(opengl_engine, avatar->nametag_gl_ob);
			checkRemoveObAndSetRefToNull(opengl_engine, avatar->speaker_gl_ob);
		}

		// Turn off selfie mode if it was enabled.
		//gesture_ui.turnOffSelfieMode(); // calls setSelfieModeEnabled(false);
	}
}


void GUIClient::applyUndoOrRedoActions(const std::vector<UndoRedoObjectAction>& actions)
{
	for(size_t i=0; i<actions.size(); ++i)
	{
		if(actions[i].ob.nonNull())
			applyUndoOrRedoObject(actions[i].ob);
		else
			deleteObjectForUndoOrRedo(actions[i].ob_uid);
	}
}


void GUIClient::deleteObjectForUndoOrRedo(const UID& ob_uid)
{
	// If the object has been recreated by undoing its deletion, it has a new UID.
	auto recreated_res = recreated_ob_uid.find(ob_uid);
	const UID use_uid = (recreated_res != recreated_ob_uid.end()) ? recreated_res->second : ob_uid;

	WorldObjectRef ob;
	{
		Lock lock(this->world_state->mutex);
		auto res = this->world_state->objects.find(use_uid);
		if(res != this->world_state->objects.end())
			ob = res.getValue();
	}
	if(ob.isNull())
		return; // Object has already been deleted.

	if(ob->is_selected)
		toggleObjectSelected(ob, /*selected_mat_index=*/0); // Remove from the selection.

	// Send DestroyObject packet
	MessageUtils::initPacket(scratch_packet, Protocol::DestroyObject);
	writeToStream(use_uid, scratch_packet);
	enqueueMessageToSend(*this->client_thread, scratch_packet);
}


void GUIClient::applyUndoOrRedoObject(const WorldObjectRef& restored_ob)
{
	if(restored_ob.nonNull())
	{
		{
			Lock lock(this->world_state->mutex);

			WorldObjectRef in_world_ob;
			bool voxels_different = false;

			UID use_uid;
			if(recreated_ob_uid.find(restored_ob->uid) == recreated_ob_uid.end())
				use_uid = restored_ob->uid;
			else
			{
				use_uid = recreated_ob_uid[restored_ob->uid];
				//conPrint("Using recreated UID of " + use_uid.toString());
			}


			auto res = this->world_state->objects.find(use_uid);
			if(res != this->world_state->objects.end())
			{
				in_world_ob = res.getValue().ptr();

				if(restored_ob->object_type == WorldObject::ObjectType_VoxelGroup)
				{
					const bool voxels_same = 
						in_world_ob->getCompressedVoxels() &&
						restored_ob->getCompressedVoxels() && 
						(*in_world_ob->getCompressedVoxels() == *restored_ob->getCompressedVoxels());

					voxels_different = !voxels_same;
				}

				in_world_ob->copyNetworkStateFrom(*restored_ob, /*restrict_changes=*/false);

				in_world_ob->decompressVoxels();
			}

			if(in_world_ob.nonNull())
			{
				if(voxels_different)
					updateObjectModelForChangedDecompressedVoxels(in_world_ob);
				else
				{
					updateSplatObjectTransform(*in_world_ob);
					updateParticleEmitterForObject(*in_world_ob);

					GLObjectRef opengl_ob = in_world_ob->opengl_engine_ob;
					if(opengl_ob.nonNull())
					{
						// Update transform of OpenGL object
						opengl_ob->ob_to_world_matrix = obToWorldMatrix(*in_world_ob);
						opengl_engine->updateObjectTransformData(*opengl_ob);

						const int ob_lod_level = getObjectLODLevel(*in_world_ob, cam_controller.getPosition());

						// Update materials in opengl engine.
						glare::ArenaFrame frame(arena_allocator);
						for(size_t i=0; i<in_world_ob->materials.size(); ++i)
							if(i < opengl_ob->materials.size())
								ModelLoading::setGLMaterialFromWorldMaterial(*in_world_ob->materials[i], ob_lod_level, in_world_ob->lightmap_url, /*tex_format_prefs=*/this->tex_format_prefs, *this->resource_manager, &arena_allocator, opengl_ob->materials[i]);

						opengl_engine->objectMaterialsUpdated(*opengl_ob);
					}

					// Update physics object transform
					if(in_world_ob->physics_object)
					{
						physics_world->setNewObToWorldTransform(*in_world_ob->physics_object, in_world_ob->pos.toVec4fVector(), Quatf::fromAxisAndAngle(normalise(in_world_ob->axis.toVec4fVector()), in_world_ob->angle), 
							useScaleForWorldOb(in_world_ob->scale).toVec4fVector());
					}

					if(in_world_ob->audio_source.nonNull())
					{
						// Update in audio engine
						in_world_ob->audio_source->pos = in_world_ob->getCentroidWS();
						audio_engine.sourcePositionUpdated(*in_world_ob->audio_source);
					}

					// Update in Indigo view
					//ui->indigoView->objectTransformChanged(*in_world_ob);

					// Update object values in editor, if the editor is showing this object.
					if(getSingleSelectedOb() == in_world_ob)
						ui_interface->setObjectEditorFromOb(*in_world_ob, ui_interface->getSelectedMatIndex(), /*ob in editing user's world=*/connectedToUsersWorldOrGodUser());

					// updateInstancedCopiesOfObject(ob); // TODO: enable + test this
					in_world_ob->transformChanged();

					// Mark as from-local-dirty to send an object updated message to the server
					in_world_ob->from_local_dirty |= WorldObject::OTHER_DIRTY;
					this->world_state->dirty_from_local_objects.insert(in_world_ob);
				}
			}
			else
			{
				const uint64 create_token = nextCreateObjectToken();
				this->restored_ob_create_tokens[create_token] = restored_ob->uid; // Used when the CreateObjectResponse arrives, to add an entry to recreated_ob_uid.

				restored_ob->uid = UID(create_token); // UID will be set by the server. Send a token which we will receive back in a CreateObjectResponse msg, allowing us to select the object.

				// Object had been deleted.  Re-create it, by sending CreateObject message to server
				// Note that the recreated object will have a different ID.
				// To apply more undo edits to the recreated object, use recreated_ob_uid to map from edit UID to recreated object UID.
				{
					MessageUtils::initPacket(scratch_packet, Protocol::CreateObject);
					restored_ob->writeToNetworkStream(scratch_packet);
					enqueueMessageToSend(*this->client_thread, scratch_packet);
				}
			}
		}
	}

	force_new_undo_edit = true;
}


void GUIClient::bakeLightmapsForAllObjectsInParcel(uint32 lightmap_flag)
{
	int num_lightmaps_to_bake = 0;
	const Parcel* cur_parcel = NULL;
	{
		Lock lock(world_state->mutex);

		// Get current parcel
		for(auto& it : world_state->parcels)
		{
			const Parcel* parcel = it.second.ptr();

			if(parcel->pointInParcel(cam_controller.getFirstPersonPosition()))
			{
				cur_parcel = parcel;
				break;
			}
		}

		if(cur_parcel)
		{
			for(auto it = world_state->objects.valuesBegin(); it != world_state->objects.valuesEnd(); ++it)
			{
				WorldObject* ob = it.getValue().ptr();

				if(cur_parcel->pointInParcel(ob->pos) && objectModificationAllowed(*ob))
				{
					// Don't bake lightmaps for objects with sketal animation for now (creating second UV set removes joints and weights).
					const bool has_skeletal_anim = ob->opengl_engine_ob.nonNull() && ob->opengl_engine_ob->mesh_data.nonNull() &&
						!ob->opengl_engine_ob->mesh_data->animation_data.animations.empty();

					if(!has_skeletal_anim)
					{
						// Don't bake lightmap for objects with only transparent materials, as the lightmap won't be used.
						bool has_non_transparent_mat = false;
						for(size_t i=0; i<ob->materials.size(); ++i)
							if(ob->materials[i].nonNull())
								if(ob->materials[i]->opacity.val == 1.f)
									has_non_transparent_mat = true;

						if(has_non_transparent_mat)
						{
							BitUtils::setBit(ob->flags, WorldObject::LIGHTMAP_NEEDS_COMPUTING_FLAG);
							objs_with_lightmap_rebuild_needed.insert(ob);
							num_lightmaps_to_bake++;
						}
					}
				}
			}
		}
	} // End lock scope

	if(cur_parcel)
	{
		ui_interface->startLightmapFlagTimer(); // Trigger sending update-lightmap update flag message later.

		showInfoNotification("Baking lightmaps for " + toString(num_lightmaps_to_bake) + " objects in current parcel...");
	}
	else
		showErrorNotification("You must be in a parcel to trigger lightmapping on it.");
}


void GUIClient::removeLightmapsForAllObjectsInParcel()
{
	int num_lightmaps_removed = 0;
	const Parcel* cur_parcel = NULL;
	{
		Lock lock(world_state->mutex);

		// Get current parcel
		for(auto& it : world_state->parcels)
		{
			const Parcel* parcel = it.second.ptr();

			if(parcel->pointInParcel(cam_controller.getFirstPersonPosition()))
			{
				cur_parcel = parcel;
				break;
			}
		}

		if(cur_parcel)
		{
			for(auto it = world_state->objects.valuesBegin(); it != world_state->objects.valuesEnd(); ++it)
			{
				WorldObject* ob = it.getValue().ptr();

				if(cur_parcel->pointInParcel(ob->pos) && objectModificationAllowed(*ob))
				{
					if(BitUtils::isBitSet(ob->flags, WorldObject::LIGHTMAP_NEEDS_COMPUTING_FLAG) || !ob->lightmap_url.empty())
					{
						BitUtils::zeroBit(ob->flags, WorldObject::LIGHTMAP_NEEDS_COMPUTING_FLAG);
						ob->lightmap_url.clear();

						// Mark as from-local-dirty to send an object updated message to the server
						ob->from_local_dirty |= WorldObject::OTHER_DIRTY;
						this->world_state->dirty_from_local_objects.insert(ob);

						num_lightmaps_removed++;
					}
				}
			}
		}
	} // End lock scope

	if(cur_parcel)
		showInfoNotification("Cleared pending or built lightmaps for " + toString(num_lightmaps_removed) + " objects in current parcel.");
	else
		showErrorNotification("You must be in a parcel to remove lightmaps from it.");
}


std::string GUIClient::serialiseAllObjectsInParcelToXML(size_t& num_obs_serialised_out)
{
	std::string xml = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
	xml += "<objects>\n";
	
	num_obs_serialised_out = 0;

	Lock lock(world_state->mutex);

	// Get current parcel
	const Parcel* cur_parcel = NULL;
	for(auto& it : world_state->parcels)
	{
		const Parcel* parcel = it.second.ptr();
		if(parcel->pointInParcel(cam_controller.getFirstPersonPosition()))
		{
			cur_parcel = parcel;
			break;
		}
	}

	if(cur_parcel)
	{
		for(auto it = world_state->objects.valuesBegin(); it != world_state->objects.valuesEnd(); ++it)
		{
			const WorldObject* ob = it.getValue().ptr();
			if(cur_parcel->pointInParcel(ob->pos))
			{
				xml += ob->serialiseToXML(/*tab_depth=*/1);
				xml += "\n";
				num_obs_serialised_out++;
			}
		}
	}
	else
		throw glare::Exception("You are not in a parcel, cannot save objects");
	
	xml += "</objects>\n";
	return xml;
}


void GUIClient::deleteAllParcelObjects(size_t& num_obs_deleted_out)
{
	num_obs_deleted_out = 0;

	Lock lock(world_state->mutex);

	// Get current parcel
	const Parcel* cur_parcel = NULL;
	for(auto& it : world_state->parcels)
	{
		const Parcel* parcel = it.second.ptr();
		if(parcel->pointInParcel(cam_controller.getFirstPersonPosition()))
		{
			cur_parcel = parcel;
			break;
		}
	}

	if(cur_parcel)
	{
		for(auto it = world_state->objects.valuesBegin(); it != world_state->objects.valuesEnd(); ++it)
		{
			const WorldObject* ob = it.getValue().ptr();
			if(cur_parcel->pointInParcel(ob->pos))
			{
				// Send DestroyObject packet for this object
				MessageUtils::initPacket(scratch_packet, Protocol::DestroyObject);
				writeToStream(ob->uid, scratch_packet);

				enqueueMessageToSend(*this->client_thread, scratch_packet);

				num_obs_deleted_out++;
			}
		}
	}
	else
		throw glare::Exception("You are not in a parcel, cannot delete objects");
}


void GUIClient::enableMaterialisationEffectOnOb(WorldObject& ob)
{
	// conPrint("GUIClient::enableMaterialisationEffectOnOb()");

	const float materialise_effect_start_time = (float)Clock::getTimeSinceInit();

	if(ob.opengl_engine_ob.nonNull())
	{
		for(size_t i=0; i<ob.opengl_engine_ob->materials.size(); ++i)
		{
			ob.opengl_engine_ob->materials[i].materialise_effect = true;
			ob.opengl_engine_ob->materials[i].materialise_start_time = materialise_effect_start_time;
		}

		opengl_engine->objectMaterialsUpdated(*ob.opengl_engine_ob);
	}

	ob.use_materialise_effect_on_load = true;
	ob.materialise_effect_start_time = materialise_effect_start_time;
}


void GUIClient::enableMaterialisationEffectOnAvatar(Avatar& avatar)
{
	// conPrint("GUIClient::enableMaterialisationEffectOnAvatar()");

	const float materialise_effect_start_time = (float)Clock::getTimeSinceInit();

	if(avatar.graphics.skinned_gl_ob.nonNull())
	{
		for(size_t i=0; i<avatar.graphics.skinned_gl_ob->materials.size(); ++i)
		{
			avatar.graphics.skinned_gl_ob->materials[i].materialise_effect = true;
			avatar.graphics.skinned_gl_ob->materials[i].materialise_start_time = materialise_effect_start_time;
		}

		opengl_engine->objectMaterialsUpdated(*avatar.graphics.skinned_gl_ob);
	}

	avatar.use_materialise_effect_on_load = true;
	avatar.materialise_effect_start_time = materialise_effect_start_time;
}


void GUIClient::summonBike()
{
	if(!this->logged_in_user_id.valid())
		throw glare::Exception("You must be logged in to summon a bike.");

	//TEMP: Save out bike mats
	if(false)
	{
		ModelLoading::MakeGLObjectResults results;
		ModelLoading::makeGLObjectForModelFile(*opengl_engine, *opengl_engine->vert_buf_allocator, worker_allocator.ptr(),
			"D:\\models\\BMWCONCEPTBIKE\\optimized-dressed_fix7_offset4.glb", // This is exported from Blender from source_resources/bike-optimized-dressed_fix7_offset.blend
			/*do_opengl_stuff=*/true,
			results);

		std::string xml = "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<materials>\n";
		for(size_t i=0; i<results.materials.size(); ++i)
		{
			results.materials[i]->convertLocalPathsToURLS(*this->resource_manager);
			xml += results.materials[i]->serialiseToXML(/*tab_depth=*/1);

			conPrint("Colour3f" + results.materials[i]->colour_rgb.toString() + ","); // Print out colours
		}
		xml += "</materials>";
		FileUtils::writeEntireFileTextMode("bike_mats.xml", xml);
	}


	const Vec3d pos = this->cam_controller.getFirstPersonPosition() + 
		::removeComponentInDir(this->cam_controller.getForwardsVec(), Vec3d(0,0,1)) * 2 +
		Vec3d(0,0,-1.67) + // Move down by eye height to ground
		Vec3d(0, 0, 0.55f); // Move up off ground.  TEMP HARDCODED

	const js::AABBox aabb_os(Vec4f(-2.432, -3.09, -4.352, 1), Vec4f(2.431, 4.994, 2.432, 1)); // Got from diagnostics widget after setting transform to identity.

	// Get desired rotation
	const Quatf rot = Quatf::fromAxisAndAngle(Vec3f(1,0,0), Maths::pi_2<float>()); // NOTE: from bike script
	const Quatf to_face_camera_rot = Quatf::fromAxisAndAngle(Vec3f(0,0,1), (float)this->cam_controller.getAvatarAngles().x);
	Vec4f axis;
	float angle;
	(to_face_camera_rot * rot).toAxisAndAngle(axis, angle);

	// Search for existing summoned bike, if we find it, move it to in front of user.
	{
		Lock lock(world_state->mutex);

		WorldObject* existing_ob_to_summon = NULL;
		for(auto it = world_state->objects.valuesBegin(); it != world_state->objects.valuesEnd(); ++it)
		{
			WorldObject* ob = it.getValue().ptr();
			if(ob->creator_id == logged_in_user_id && // If we created this object
				//BitUtils::isBitSet(ob->flags, WorldObject::SUMMONED_FLAG) && // And this object was summoned
				ob->vehicle_script.nonNull() && ob->vehicle_script.isType<Scripting::BikeScript>() && // And it has a bike script
				!isObjectVehicleBeingDrivenByOther(*ob)) // And another user is not riding it
			{
				if((existing_ob_to_summon == NULL) || (ob->uid.value() > existing_ob_to_summon->uid.value())) // Summon object with greatest UID
					existing_ob_to_summon = ob;
			}
		}

		if(existing_ob_to_summon)
		{
			conPrint("Found summoned object, moving to in front of user.");

			runtimeCheck(existing_ob_to_summon->vehicle_script.nonNull() && existing_ob_to_summon->vehicle_script.isType<Scripting::BikeScript>());

			doMoveAndRotateObject(existing_ob_to_summon, pos, /*axis=*/Vec3f(axis), /*angle=*/angle, aabb_os, /*summoning_object=*/true);

			enableMaterialisationEffectOnOb(*existing_ob_to_summon);

			// Tell controller its vehicle has been summoned, to reset engine revs etc.
			const auto res = vehicle_controllers.find(existing_ob_to_summon);
			if(res != vehicle_controllers.end())
			{
				res->second->vehicleSummoned();
			}

			return;
		}
	}

	conPrint("Creating new bike object...");




	// Load materials:
	IndigoXMLDoc doc(this->resources_dir_path + "/bike_mats.xml");

	pugi::xml_node root = doc.getRootElement();

	std::vector<WorldMaterialRef> materials;
	for(pugi::xml_node n = root.child("material"); n; n = n.next_sibling("material"))
	{
		materials.push_back(WorldMaterial::loadFromXMLElem("bike_mats.xml", /*convert_rel_paths_to_abs_disk_paths=*/false, n));
	}
		


	WorldObjectRef new_world_object = new WorldObject();

	new_world_object->model_url = VehiclesShared::bikeModelURL();
	new_world_object->max_model_lod_level = 2;

	new_world_object->flags = WorldObject::COLLIDABLE_FLAG | WorldObject::DYNAMIC_FLAG | WorldObject::SUMMONED_FLAG | WorldObject::EXCLUDE_FROM_LOD_CHUNK_MESH;

	new_world_object->uid = UID(0); // A new UID will be assigned by server
	new_world_object->materials = materials;
	new_world_object->pos = pos;
	new_world_object->axis = Vec3f(axis);
	new_world_object->angle = angle;
	new_world_object->scale = Vec3f(0.18f);
	new_world_object->setAABBOS(aabb_os);

	new_world_object->script = FileUtils::readEntireFileTextMode(this->resources_dir_path + "/summoned_bike_script.xml");

	new_world_object->mass = 200;

	setMaterialFlagsForObject(new_world_object.ptr());

	// Send CreateObject message to server
	{
		MessageUtils::initPacket(scratch_packet, Protocol::CreateObject);
		new_world_object->writeToNetworkStream(scratch_packet);

		enqueueMessageToSend(*this->client_thread, scratch_packet);
	}
}


void GUIClient::summonHovercar()
{
	if(!this->logged_in_user_id.valid())
		throw glare::Exception("You must be logged in to summon a hovercar.");

	//TEMP: Save out hovercar mats
	if(false)
	{
		ModelLoading::MakeGLObjectResults results;
		ModelLoading::makeGLObjectForModelFile(*opengl_engine, *opengl_engine->vert_buf_allocator, worker_allocator.ptr(),
			"D:\\models\\peugot_closed.glb",
			/*do_opengl_stuff=*/true,
			results);

		std::string xml = "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<materials>\n";
		for(size_t i=0; i<results.materials.size(); ++i)
		{
			results.materials[i]->convertLocalPathsToURLS(*this->resource_manager);
			xml += results.materials[i]->serialiseToXML(/*tab_depth=*/1);

			conPrint("Colour3f" + results.materials[i]->colour_rgb.toString() + ","); // Print out colours
		}
		xml += "</materials>";
		FileUtils::writeEntireFileTextMode("hovercar_mats.xml", xml);
	}

	const js::AABBox aabb_os(Vec4f(-1.053, -0.058, -2.163, 1), Vec4f(1.053, 1.284, 2.225, 1)); // Got from diagnostics widget after setting transform to identity.

	const Vec3d pos = this->cam_controller.getFirstPersonPosition() + 
		::removeComponentInDir(this->cam_controller.getForwardsVec(), Vec3d(0,0,1)) * 3 +
		Vec3d(0,0,-1.67) + // Move down by eye height to ground
		Vec3d(0, 0, 0.0493f); // Move up off ground.  TEMP HARDCODED

	// Get desired rotation from script.
	const Quatf rot = Quatf::fromAxisAndAngle(Vec3f(0,0,1), Maths::pi<float>()) * Quatf::fromAxisAndAngle(Vec3f(1,0,0), Maths::pi_2<float>()); // NOTE: from hovercar script

	const Quatf to_face_camera_rot = Quatf::fromAxisAndAngle(Vec3f(0,0,1), (float)this->cam_controller.getAvatarAngles().x);

	Vec4f axis;
	float angle;
	(to_face_camera_rot * rot).toAxisAndAngle(axis, angle);

	// Search for existing summoned hovercar, if we find it, move it to in front of user.
	{
		Lock lock(world_state->mutex);

		WorldObject* existing_ob_to_summon = NULL;
		for(auto it = world_state->objects.valuesBegin(); it != world_state->objects.valuesEnd(); ++it)
		{
			WorldObject* ob = it.getValue().ptr();
			if(ob->creator_id == logged_in_user_id && // If we created this object
				//BitUtils::isBitSet(ob->flags, WorldObject::SUMMONED_FLAG) && // And this object was summoned
				ob->vehicle_script.nonNull() && ob->vehicle_script.isType<Scripting::HoverCarScript>() && // And it has a hovercar script
				!isObjectVehicleBeingDrivenByOther(*ob)) // And another user is not driving it
			{
				if((existing_ob_to_summon == NULL) || (ob->uid.value() > existing_ob_to_summon->uid.value())) // Summon object with greatest UID
					existing_ob_to_summon = ob;
			}
		}

		if(existing_ob_to_summon)
		{
			conPrint("Found summoned object, moving to in front of user.");

			runtimeCheck(existing_ob_to_summon->vehicle_script.nonNull());

			doMoveAndRotateObject(existing_ob_to_summon, pos, /*axis=*/Vec3f(axis), /*angle=*/angle, aabb_os, /*summoning_object=*/true);

			enableMaterialisationEffectOnOb(*existing_ob_to_summon);

			return;
		}
	}

	conPrint("Creating new hovercar object...");




	// Load materials:
	IndigoXMLDoc doc(this->resources_dir_path + "/hovercar_mats.xml");

	pugi::xml_node root = doc.getRootElement();

	std::vector<WorldMaterialRef> materials;
	for(pugi::xml_node n = root.child("material"); n; n = n.next_sibling("material"))
	{
		materials.push_back(WorldMaterial::loadFromXMLElem("hovercar_mats.xml", /*convert_rel_paths_to_abs_disk_paths=*/false, n));
	}



	WorldObjectRef new_world_object = new WorldObject();

	new_world_object->model_url = VehiclesShared::hovercarModelURL();
	new_world_object->max_model_lod_level = 2;

	new_world_object->flags = WorldObject::COLLIDABLE_FLAG | WorldObject::DYNAMIC_FLAG | WorldObject::SUMMONED_FLAG | WorldObject::EXCLUDE_FROM_LOD_CHUNK_MESH;

	new_world_object->uid = UID(0); // A new UID will be assigned by server
	new_world_object->materials = materials;
	new_world_object->pos = pos;
	new_world_object->axis = Vec3f(axis);
	new_world_object->angle = angle;
	new_world_object->scale = Vec3f(1.f);
	new_world_object->setAABBOS(aabb_os);

	new_world_object->script = FileUtils::readEntireFileTextMode(this->resources_dir_path + "/summoned_hovercar_script.xml");

	new_world_object->mass = 1000;

	setMaterialFlagsForObject(new_world_object.ptr());

	// Send CreateObject message to server
	{
		MessageUtils::initPacket(scratch_packet, Protocol::CreateObject);
		new_world_object->writeToNetworkStream(scratch_packet);

		enqueueMessageToSend(*this->client_thread, scratch_packet);
	}
}


void GUIClient::summonBoat()
{
	if(!this->logged_in_user_id.valid())
		throw glare::Exception("You must be logged in to summon a boat.");

	const js::AABBox aabb_os(Vec4f(-0.281f, -0.165f, -1.25f, 1), Vec4f(0.281f, 0.25f, 1.25f, 1)); // Got from diagnostics widget after setting transform to identity.

	const Vec3d pos = this->cam_controller.getFirstPersonPosition() + 
		::removeComponentInDir(this->cam_controller.getForwardsVec(), Vec3d(0,0,1)) * 3 +
		Vec3d(0,0,-1.67) + // Move down by eye height to ground
		Vec3d(0, 0, 1.0493f); // Move up off ground.  TEMP HARDCODED

	// Get desired rotation from script.
	const Quatf rot = Quatf::fromAxisAndAngle(Vec3f(0,0,1), Maths::pi<float>()) * Quatf::fromAxisAndAngle(Vec3f(1,0,0), Maths::pi_2<float>()); // NOTE: from boat script (model_to_y_forwards_rot_1 etc.)

	const Quatf to_face_camera_rot = Quatf::fromAxisAndAngle(Vec3f(0,0,1), (float)this->cam_controller.getAvatarAngles().x);

	Vec4f axis;
	float angle;
	(to_face_camera_rot * rot).toAxisAndAngle(axis, angle);

	const URLString boat_model_URL = URLString(VehiclesShared::boatModelURL());

	// Search for existing summoned boat, if we find it, move it to in front of user.
	{
		Lock lock(world_state->mutex);

		WorldObject* existing_ob_to_summon = NULL;
		for(auto it = world_state->objects.valuesBegin(); it != world_state->objects.valuesEnd(); ++it)
		{
			WorldObject* ob = it.getValue().ptr();
			if(ob->creator_id == logged_in_user_id && // If we created this object
				//BitUtils::isBitSet(ob->flags, WorldObject::SUMMONED_FLAG) && // And this object was summoned
				ob->vehicle_script && ob->vehicle_script.isType<Scripting::BoatScript>() && // And it has a boat script
				(ob->model_url == boat_model_URL) &&
				!isObjectVehicleBeingDrivenByOther(*ob)) // And another user is not driving it
			{
				if((existing_ob_to_summon == NULL) || (ob->uid.value() > existing_ob_to_summon->uid.value())) // Summon object with greatest UID
					existing_ob_to_summon = ob;
			}
		}

		if(existing_ob_to_summon)
		{
			conPrint("Found summoned object, moving to in front of user.");

			runtimeCheck(existing_ob_to_summon->vehicle_script.nonNull());

			doMoveAndRotateObject(existing_ob_to_summon, pos, /*axis=*/Vec3f(axis), /*angle=*/angle, aabb_os, /*summoning_object=*/true);

			enableMaterialisationEffectOnOb(*existing_ob_to_summon);

			return;
		}
	}

	conPrint("Creating new boat object...");




	// Load materials:
	IndigoXMLDoc doc(this->resources_dir_path + "/boat_mats.xml");

	pugi::xml_node root = doc.getRootElement();

	std::vector<WorldMaterialRef> materials;
	for(pugi::xml_node n = root.child("material"); n; n = n.next_sibling("material"))
	{
		materials.push_back(WorldMaterial::loadFromXMLElem("boat_mats.xml", /*convert_rel_paths_to_abs_disk_paths=*/false, n));
	}



	WorldObjectRef new_world_object = new WorldObject();

	new_world_object->model_url = boat_model_URL;
	new_world_object->max_model_lod_level = 2;

	new_world_object->flags = WorldObject::COLLIDABLE_FLAG | WorldObject::DYNAMIC_FLAG | WorldObject::SUMMONED_FLAG | WorldObject::EXCLUDE_FROM_LOD_CHUNK_MESH;

	new_world_object->uid = UID(0); // A new UID will be assigned by server
	new_world_object->materials = materials;
	new_world_object->pos = pos;
	new_world_object->axis = Vec3f(axis);
	new_world_object->angle = angle;
	new_world_object->scale = Vec3f(5.5f, 4.2f, 4.7f);
	new_world_object->setAABBOS(aabb_os);
	new_world_object->centre_of_mass_offset_os = Vec3f(0, -0.1f, 0);

	new_world_object->script = FileUtils::readEntireFileTextMode(this->resources_dir_path + "/summoned_boat_script.xml");

	new_world_object->mass = 5000;

	setMaterialFlagsForObject(new_world_object.ptr());

	// Send CreateObject message to server
	{
		MessageUtils::initPacket(scratch_packet, Protocol::CreateObject);
		new_world_object->writeToNetworkStream(scratch_packet);

		enqueueMessageToSend(*this->client_thread, scratch_packet);
	}
}


void GUIClient::summonJetSki()
{
	if(!this->logged_in_user_id.valid())
		throw glare::Exception("You must be logged in to summon a Jet Ski.");

	const js::AABBox aabb_os(Vec4f(-1.167f, -0.423f, -0.122f, 1), Vec4f(1.087f, 0.423f, 0.641f, 1)); // Got from diagnostics widget

	const Vec3d pos = this->cam_controller.getFirstPersonPosition() + 
		::removeComponentInDir(this->cam_controller.getForwardsVec(), Vec3d(0,0,1)) * 3 +
		Vec3d(0,0,-1.67) + // Move down by eye height to ground
		Vec3d(0, 0, 1.0493f); // Move up off ground.  TEMP HARDCODED

	// Get desired rotation from script.
	const Quatf rot = Quatf::fromAxisAndAngle(Vec3f(0,0,1), Maths::pi<float>()/2); // NOTE: from jet ski script (model_to_y_forwards_rot_1 etc.)

	const Quatf to_face_camera_rot = Quatf::fromAxisAndAngle(Vec3f(0,0,1), (float)this->cam_controller.getAvatarAngles().x);

	Vec4f axis;
	float angle;
	(to_face_camera_rot * rot).toAxisAndAngle(axis, angle);

	const URLString jetski_model_URL = URLString(VehiclesShared::jetSkiModelURL());

	// Search for existing summoned jet ski, if we find it, move it to in front of user.
	{
		Lock lock(world_state->mutex);

		WorldObject* existing_ob_to_summon = NULL;
		for(auto it = world_state->objects.valuesBegin(); it != world_state->objects.valuesEnd(); ++it)
		{
			WorldObject* ob = it.getValue().ptr();
			if((ob->creator_id == logged_in_user_id) && // If we created this object
				ob->vehicle_script && ob->vehicle_script.isType<Scripting::BoatScript>() && // And it has a boat script
				(ob->model_url == jetski_model_URL) && // ANd it uses the Jet ski model
				!isObjectVehicleBeingDrivenByOther(*ob)) // And another user is not riding it
			{
				if((existing_ob_to_summon == NULL) || (ob->uid.value() > existing_ob_to_summon->uid.value())) // Summon object with greatest UID
					existing_ob_to_summon = ob;
			}
		}

		if(existing_ob_to_summon)
		{
			conPrint("Found summoned object, moving to in front of user.");

			runtimeCheck(existing_ob_to_summon->vehicle_script.nonNull());

			doMoveAndRotateObject(existing_ob_to_summon, pos, /*axis=*/Vec3f(axis), /*angle=*/angle, aabb_os, /*summoning_object=*/true);

			enableMaterialisationEffectOnOb(*existing_ob_to_summon);

			return;
		}
	}

	conPrint("Creating new jet ski object...");




	// Load materials:
	IndigoXMLDoc doc(this->resources_dir_path + "/jet_ski_mats.xml");

	pugi::xml_node root = doc.getRootElement();

	std::vector<WorldMaterialRef> materials;
	for(pugi::xml_node n = root.child("material"); n; n = n.next_sibling("material"))
	{
		materials.push_back(WorldMaterial::loadFromXMLElem("jet_ski_mats.xml", /*convert_rel_paths_to_abs_disk_paths=*/false, n));
	}



	WorldObjectRef new_world_object = new WorldObject();

	new_world_object->model_url = jetski_model_URL;
	new_world_object->max_model_lod_level = 2;

	new_world_object->flags = WorldObject::COLLIDABLE_FLAG | WorldObject::DYNAMIC_FLAG | WorldObject::SUMMONED_FLAG | WorldObject::EXCLUDE_FROM_LOD_CHUNK_MESH;

	new_world_object->uid = UID(0); // A new UID will be assigned by server
	new_world_object->materials = materials;
	new_world_object->pos = pos;
	new_world_object->axis = Vec3f(axis);
	new_world_object->angle = angle;
	new_world_object->scale = Vec3f(1.6f);
	new_world_object->setAABBOS(aabb_os);
	new_world_object->centre_of_mass_offset_os = Vec3f(0, 0, -0.2f);

	new_world_object->script = FileUtils::readEntireFileTextMode(this->resources_dir_path + "/summoned_jet_ski_script.xml");

	new_world_object->mass = 265;

	setMaterialFlagsForObject(new_world_object.ptr());

	// Send CreateObject message to server
	{
		MessageUtils::initPacket(scratch_packet, Protocol::CreateObject);
		new_world_object->writeToNetworkStream(scratch_packet);

		enqueueMessageToSend(*this->client_thread, scratch_packet);
	}
}


void GUIClient::summonSnowboard()
{
	if(!this->logged_in_user_id.valid())
		throw glare::Exception("You must be logged in to summon a Snowboard.");

	const js::AABBox aabb_os(Vec4f(-0.95142f, -0.132507f, -0.188208f, 1), Vec4f(0.950202f, 0.131274f, 0.186821f, 1)); // Got from saved snowboard object

	const Vec3d pos = this->cam_controller.getFirstPersonPosition() +
		::removeComponentInDir(this->cam_controller.getForwardsVec(), Vec3d(0,0,1)) * 2 +
		Vec3d(0,0,-1.67) + // Move down by eye height to ground
		Vec3d(0, 0, 0.25f); // Spawn just above the ground.

	// Get desired rotation from script.
	const Quatf rot = (Quatf::zAxisRot(-1.57f) * Quatf::xAxisRot(1.57f)); // The model-to-board rotations in the script.

	const Quatf to_face_camera_rot = Quatf::fromAxisAndAngle(Vec3f(0,0,1), (float)this->cam_controller.getAvatarAngles().x);

	Vec4f axis;
	float angle;
	(to_face_camera_rot * rot).toAxisAndAngle(axis, angle);

	const URLString snowboard_model_URL = URLString(VehiclesShared::snowboardModelURL());

	// Search for existing summoned snowboard, if we find it, move it to in front of user.
	{
		Lock lock(world_state->mutex);

		WorldObject* existing_ob_to_summon = NULL;
		for(auto it = world_state->objects.valuesBegin(); it != world_state->objects.valuesEnd(); ++it)
		{
			WorldObject* ob = it.getValue().ptr();
			if((ob->creator_id == logged_in_user_id) && // If we created this object
				ob->vehicle_script && ob->vehicle_script.isType<Scripting::SnowboardScript>() && // And it has a snowboard script
				(ob->model_url == snowboard_model_URL) && // And it uses the snowboard model
				!isObjectVehicleBeingDrivenByOther(*ob)) // And another user is not riding it
			{
				if((existing_ob_to_summon == NULL) || (ob->uid.value() > existing_ob_to_summon->uid.value())) // Summon object with greatest UID
					existing_ob_to_summon = ob;
			}
		}

		if(existing_ob_to_summon)
		{
			conPrint("Found summoned object, moving to in front of user.");

			runtimeCheck(existing_ob_to_summon->vehicle_script.nonNull());

			doMoveAndRotateObject(existing_ob_to_summon, pos, /*axis=*/Vec3f(axis), /*angle=*/angle, aabb_os, /*summoning_object=*/true);

			enableMaterialisationEffectOnOb(*existing_ob_to_summon);

			return;
		}
	}

	conPrint("Creating new snowboard object...");

	// Load materials:
	IndigoXMLDoc doc(this->resources_dir_path + "/snowboard_mats.xml");

	pugi::xml_node root = doc.getRootElement();

	std::vector<WorldMaterialRef> materials;
	for(pugi::xml_node n = root.child("material"); n; n = n.next_sibling("material"))
	{
		materials.push_back(WorldMaterial::loadFromXMLElem("snowboard_mats.xml", /*convert_rel_paths_to_abs_disk_paths=*/false, n));
	}

	WorldObjectRef new_world_object = new WorldObject();

	new_world_object->model_url = snowboard_model_URL;
	new_world_object->max_model_lod_level = 2;

	new_world_object->flags = WorldObject::COLLIDABLE_FLAG | WorldObject::DYNAMIC_FLAG | WorldObject::SUMMONED_FLAG | WorldObject::EXCLUDE_FROM_LOD_CHUNK_MESH;

	new_world_object->uid = UID(0); // A new UID will be assigned by server
	new_world_object->materials = materials;
	new_world_object->pos = pos;
	new_world_object->axis = Vec3f(axis);
	new_world_object->angle = angle;
	new_world_object->scale = Vec3f(1.f);
	new_world_object->setAABBOS(aabb_os);
	new_world_object->centre_of_mass_offset_os = Vec3f(0,0,0);

	new_world_object->script = FileUtils::readEntireFileTextMode(this->resources_dir_path + "/summoned_snowboard_script.xml");

	new_world_object->mass = 50;
	new_world_object->friction = 0.5f;
	new_world_object->restitution = 0.2f;

	setMaterialFlagsForObject(new_world_object.ptr());

	// Send CreateObject message to server
	{
		MessageUtils::initPacket(scratch_packet, Protocol::CreateObject);
		new_world_object->writeToNetworkStream(scratch_packet);

		enqueueMessageToSend(*this->client_thread, scratch_packet);
	}
}


void GUIClient::summonCar()
{
	if(!this->logged_in_user_id.valid())
		throw glare::Exception("You must be logged in to summon a car.");

	const js::AABBox aabb_os(Vec4f(-1.3898703f, -0.9157071f, -2.365502f, 1), Vec4f(1.3898582f, 0.8355373f, 3.8338537f, 1)); // From D:\files\substrata objects\delorean 2.xml

	const Vec3d pos = this->cam_controller.getFirstPersonPosition() + 
		::removeComponentInDir(this->cam_controller.getForwardsVec(), Vec3d(0,0,1)) * 3 +
		Vec3d(0,0,-1.67) + // Move down by eye height to ground
		Vec3d(0, 0, 1.0493f); // Move up off ground.  TEMP HARDCODED

	// Get desired rotation from script.
	const Quatf rot = Quatf::fromAxisAndAngle(Vec3f(0,0,1), Maths::pi<float>()) * Quatf::fromAxisAndAngle(Vec3f(1,0,0), Maths::pi_2<float>()); // NOTE: from car script (model_to_y_forwards_rot_1 etc.)

	const Quatf to_face_camera_rot = Quatf::fromAxisAndAngle(Vec3f(0,0,1), (float)this->cam_controller.getAvatarAngles().x);

	Vec4f axis;
	float angle;
	(to_face_camera_rot * rot).toAxisAndAngle(axis, angle);

	// Search for existing summoned boat, if we find it, move it to in front of user.
	{
		Lock lock(world_state->mutex);

		WorldObject* existing_ob_to_summon = NULL;
		for(auto it = world_state->objects.valuesBegin(); it != world_state->objects.valuesEnd(); ++it)
		{
			WorldObject* ob = it.getValue().ptr();
			if(ob->creator_id == logged_in_user_id && // If we created this object
				//BitUtils::isBitSet(ob->flags, WorldObject::SUMMONED_FLAG) && // And this object was summoned
				ob->vehicle_script.nonNull() && ob->vehicle_script.isType<Scripting::CarScript>() && // And it has a car script
				!isObjectVehicleBeingDrivenByOther(*ob)) // And another user is not driving it
			{
				if((existing_ob_to_summon == NULL) || (ob->uid.value() > existing_ob_to_summon->uid.value())) // Summon object with greatest UID
					existing_ob_to_summon = ob;
			}
		}

		if(existing_ob_to_summon)
		{
			conPrint("Found summoned object, moving to in front of user.");

			runtimeCheck(existing_ob_to_summon->vehicle_script.nonNull());

			doMoveAndRotateObject(existing_ob_to_summon, pos, /*axis=*/Vec3f(axis), /*angle=*/angle, aabb_os, /*summoning_object=*/true);

			enableMaterialisationEffectOnOb(*existing_ob_to_summon);

			return;
		}
	}

	conPrint("Creating new car object...");




	// Load materials:
	IndigoXMLDoc doc(this->resources_dir_path + "/car_mats.xml");

	pugi::xml_node root = doc.getRootElement();

	std::vector<WorldMaterialRef> materials;
	for(pugi::xml_node n = root.child("material"); n; n = n.next_sibling("material"))
	{
		materials.push_back(WorldMaterial::loadFromXMLElem("car_mats.xml", /*convert_rel_paths_to_abs_disk_paths=*/false, n));
		// conPrint("Colour3f" + materials.back()->colour_rgb.toString() + ","); // Print out colours
	}



	WorldObjectRef new_world_object = new WorldObject();

	new_world_object->model_url = VehiclesShared::carModelURL();
	new_world_object->max_model_lod_level = 2;

	new_world_object->flags = WorldObject::COLLIDABLE_FLAG | WorldObject::DYNAMIC_FLAG | WorldObject::SUMMONED_FLAG | WorldObject::EXCLUDE_FROM_LOD_CHUNK_MESH;

	new_world_object->uid = UID(0); // A new UID will be assigned by server
	new_world_object->materials = materials;
	new_world_object->pos = pos;
	new_world_object->axis = Vec3f(axis);
	new_world_object->angle = angle;
	new_world_object->scale = Vec3f(1.f);
	new_world_object->setAABBOS(aabb_os);
	new_world_object->centre_of_mass_offset_os = Vec3f(0, -0.3f, 1.0f);

	new_world_object->script = FileUtils::readEntireFileTextMode(this->resources_dir_path + "/summoned_car_script.xml");

	new_world_object->mass = 1233.f; // https://en.wikipedia.org/wiki/DMC_DeLorean

	setMaterialFlagsForObject(new_world_object.ptr());

	// Send CreateObject message to server
	{
		MessageUtils::initPacket(scratch_packet, Protocol::CreateObject);
		new_world_object->writeToNetworkStream(scratch_packet);

		enqueueMessageToSend(*this->client_thread, scratch_packet);
	}
}


// Object transform has been edited, e.g. by the object editor.
void GUIClient::objectTransformEdited()
{
	const WorldObjectRef selected_ob = getSingleSelectedOb(); // The object editor is only enabled for a single selected object.
	if(selected_ob.nonNull())
	{
		// Multiple edits using the object editor, in a short timespan, will be merged together,
		// unless force_new_undo_edit is true (is set when undo or redo is issued).
		const bool start_new_edit = force_new_undo_edit || (time_since_object_edited.elapsed() > 5.0);

		if(start_new_edit)
			undo_buffer.startWorldObjectEdit(*selected_ob);

		ui_interface->writeTransformMembersToObject(*selected_ob);

		selected_ob->last_modified_time = TimeStamp::currentTime(); // Gets set on server as well, this is just for updating the local display.
		ui_interface->objectLastModifiedUpdated(*selected_ob);

		if(start_new_edit)
			undo_buffer.finishWorldObjectEdit(*selected_ob);
		else
			undo_buffer.replaceFinishWorldObjectEdit(*selected_ob);

		time_since_object_edited.reset();
		force_new_undo_edit = false;

		Matrix4f new_ob_to_world_matrix = obToWorldMatrix(*selected_ob); // Tentative new transform before it is possibly constrained to a parcel.

		// NOTE: opengl_ob is null for splat objects, which are drawn by GaussianSplatRenderer rather than as a GLObject.
		// Everything below other than the two GL transform-update calls applies to them too, so don't gate on it.
		GLObjectRef opengl_ob = selected_ob->opengl_engine_ob;
		{
			//ui->glWidget->makeCurrent();

			js::Vector<EdgeMarker, 16> edge_markers;
			Vec3d new_ob_pos;
			const bool valid = clampObjectPositionToParcelForNewTransform(
				*selected_ob,
				selected_ob->pos,
				new_ob_to_world_matrix,
				edge_markers,
				new_ob_pos);
			if(valid)
			{
				new_ob_to_world_matrix.setColumn(3, new_ob_pos.toVec4fPoint());
				selected_ob->setTransformAndHistory(new_ob_pos, selected_ob->axis, selected_ob->angle);

				// Update spotlight data in opengl engine.
				if(selected_ob->object_type == WorldObject::ObjectType_Spotlight)
				{
					/*GLLightRef light = selected_ob->opengl_light;
					if(light.nonNull())
					{
						light->gpu_data.dir = normalise(new_ob_to_world_matrix * Vec4f(0, 0, -1, 0));
						opengl_engine->setLightPos(light, new_ob_pos.toVec4fPoint());
					}*/
					updateSpotlightGraphicsEngineData(new_ob_to_world_matrix, selected_ob.ptr());
				}

				// Update transform of OpenGL object
				if(opengl_ob)
				{
					opengl_ob->ob_to_world_matrix = new_ob_to_world_matrix;
					opengl_engine->updateObjectTransformData(*opengl_ob);
				}

				updateSplatObjectTransform(*selected_ob);
				updateParticleEmitterForObject(*selected_ob);

				// Update physics object transform
				if(selected_ob->physics_object)
					physics_world->setNewObToWorldTransform(*selected_ob->physics_object, selected_ob->pos.toVec4fVector(), Quatf::fromAxisAndAngle(normalise(selected_ob->axis.toVec4fVector()), selected_ob->angle),
						useScaleForWorldOb(selected_ob->scale).toVec4fVector());

				selected_ob->transformChanged(); // Recompute centroid_ws, biased_aabb_len etc..

				Lock lock(this->world_state->mutex);

				if(selected_ob->isDynamic() && !isObjectPhysicsOwnedBySelf(*selected_ob, world_state->getCurrentGlobalTime()) && !isObjectVehicleBeingDrivenByOther(*selected_ob))
				{
					// conPrint("==Taking ownership of physics object in objectEditedSlot()...==");
					takePhysicsOwnershipOfObject(*selected_ob, world_state->getCurrentGlobalTime());
				}

				// Mark as from-local-dirty to send an object updated message to the server
				selected_ob->from_local_dirty |= WorldObject::TRANSFORM_DIRTY;
				this->world_state->dirty_from_local_objects.insert(selected_ob);

				// Update any instanced copies of object
				//updateInstancedCopiesOfObject(this->selected_ob.ptr());
			}
			else // Else if new transform is not valid
			{
				showErrorNotification("New object transform is not valid - Object must be entirely in a parcel that you have write permissions for.");
			}
		}

		if(selected_ob->audio_source.nonNull())
		{
			selected_ob->audio_source->pos = selected_ob->getCentroidWS();
			this->audio_engine.sourcePositionUpdated(*selected_ob->audio_source);
		}

		if(this->terrain_system.nonNull() && ::hasPrefix(selected_ob->content, "biome:"))
			this->terrain_system->invalidateVegetationMap(selected_ob->getAABBWS());
	}

}


// Object property (that is not a transform property) has been edited, e.g. by the object editor.
void GUIClient::objectEdited()
{
	// Update object material(s) with values from editor.
	WorldObjectRef selected_ob = getSingleSelectedOb();
	if(selected_ob)
	{
		// Multiple edits using the object editor, in a short timespan, will be merged together,
		// unless force_new_undo_edit is true (is set when undo or redo is issued).
		const bool start_new_edit = force_new_undo_edit || (time_since_object_edited.elapsed() > 5.0);

		if(start_new_edit)
			undo_buffer.startWorldObjectEdit(*selected_ob);

		//ui->objectEditor->toObject(*selected_ob); // Sets changed_flags on object as well.
		ui_interface->objectEditorToObject(*selected_ob); // Sets changed_flags on object as well.
			
		selected_ob->last_modified_time = TimeStamp::currentTime(); // Gets set on server as well, this is just for updating the local display.
		ui_interface->objectLastModifiedUpdated(*selected_ob);

		if(start_new_edit)
			undo_buffer.finishWorldObjectEdit(*selected_ob);
		else
			undo_buffer.replaceFinishWorldObjectEdit(*selected_ob);
		
		time_since_object_edited.reset();
		force_new_undo_edit = false;

		setMaterialFlagsForObject(selected_ob.ptr());

		if((selected_ob->object_type == WorldObject::ObjectType_VoxelGroup) && 
			(BitUtils::isBitSet(selected_ob->changed_flags, WorldObject::DYNAMIC_CHANGED) || BitUtils::isBitSet(selected_ob->changed_flags, WorldObject::PHYSICS_VALUE_CHANGED)))
		{
			if(vehicle_controllers.find(selected_ob.ptr()) != vehicle_controllers.end()) // If there is a vehicle controller for selected_ob:
			{
				showErrorNotification("Can't edit vehicle physics properties while user is in vehicle");
			}
			else
			{
				// Rebuild physics object
				const Matrix4f ob_to_world = obToWorldMatrix(*selected_ob);

				js::Vector<bool, 16> mat_transparent(selected_ob->materials.size());
				for(size_t i=0; i<selected_ob->materials.size(); ++i)
					mat_transparent[i] = selected_ob->materials[i]->opacity.val < 1.f;

				const PhysicsObject::ShapeType shape_type = getShapeTypeWantedForOb(*selected_ob);

				PhysicsShape physics_shape;
				const int subsample_factor = 1;
				Reference<OpenGLMeshRenderData> gl_meshdata = ModelLoading::makeModelForVoxelGroup(selected_ob->getDecompressedVoxelGroup(), subsample_factor, ob_to_world,
					opengl_engine->vert_buf_allocator.ptr(), /*do_opengl_stuff=*/true, /*need_lightmap_uvs=*/false, mat_transparent, shape_type,
					worker_allocator.ptr(), 
					physics_shape);

				// Remove existing physics object
				checkRemoveObAndSetRefToNull(physics_world, selected_ob->physics_object);

				// Make new physics object
				assert(selected_ob->physics_object.isNull());
				selected_ob->physics_object = new PhysicsObject(/*collidable=*/selected_ob->isCollidable());

				PhysicsShape use_shape = physics_shape;
				if(selected_ob->centre_of_mass_offset_os != Vec3f(0.f))
					use_shape = PhysicsWorld::createCOMOffsetShapeForShape(physics_shape, selected_ob->centre_of_mass_offset_os.toVec4fVector());

				selected_ob->physics_object->shape = use_shape;
				selected_ob->physics_object->is_sensor = selected_ob->isSensor();
				selected_ob->physics_object->userdata = selected_ob.ptr();
				selected_ob->physics_object->userdata_type = 0;
				selected_ob->physics_object->ob_uid = selected_ob->uid;
				selected_ob->physics_object->pos = selected_ob->pos.toVec4fPoint();
				selected_ob->physics_object->rot = Quatf::fromAxisAndAngle(normalise(selected_ob->axis), selected_ob->angle);
				selected_ob->physics_object->scale = useScaleForWorldOb(selected_ob->scale);

				selected_ob->physics_object->motion_type = selected_ob->isDynamic() ? PhysicsObject::MotionType_dynamic : ((!selected_ob->script.empty()) ? PhysicsObject::MotionType_kinematic : PhysicsObject::MotionType_static);

				selected_ob->physics_object->mass = selected_ob->mass;
				selected_ob->physics_object->friction = selected_ob->friction;
				selected_ob->physics_object->restitution = selected_ob->restitution;

				physics_world->addObject(selected_ob->physics_object);

				BitUtils::zeroBit(selected_ob->changed_flags, WorldObject::DYNAMIC_CHANGED);
				BitUtils::zeroBit(selected_ob->changed_flags, WorldObject::PHYSICS_VALUE_CHANGED);
			}
		}

		if(BitUtils::isBitSet(selected_ob->changed_flags, WorldObject::SCRIPT_CHANGED))
			checkMakePhysicsObjectKinematicIfScripted(selected_ob.ptr());

		updateDrawSnowForObject(*selected_ob); // The dynamic flag may have changed.

		if(BitUtils::isBitSet(selected_ob->changed_flags, WorldObject::MODEL_URL_CHANGED) ||
			(BitUtils::isBitSet(selected_ob->changed_flags, WorldObject::DYNAMIC_CHANGED) || BitUtils::isBitSet(selected_ob->changed_flags, WorldObject::PHYSICS_VALUE_CHANGED)))
		{
			if(vehicle_controllers.find(selected_ob.ptr()) != vehicle_controllers.end()) // If there is a vehicle controller for selected_ob:
			{
				showErrorNotification("Can't edit vehicle physics properties while user is in vehicle");
			}
			else
			{
				removeAndDeleteGLAndPhysicsObjectsForOb(*selected_ob); // Remove old opengl and physics objects

				const bool URL_is_local_path = FileUtils::fileExists(selected_ob->model_url);

				// Load the model at the object's minimum (= highest detail) LOD level, since the loaded mesh is used to rebuild the physics shape,
				// and (if the model URL changed) to compute the object space AABB.
				// NOTE: the resulting URL is the same for min LOD level -1 and 0, so it doesn't matter that MIN_MODEL_LOD_LEVEL_IS_NEGATIVE_1 still
				// describes the old mesh at this point (it's updated for the new mesh below).
				const WorldObject::GetLODModelURLOptions url_options(/*get_optimised_mesh=*/this->server_has_optimised_meshes, this->server_opt_mesh_version);

				const URLString base_lod_mesh_URL = WorldObject::getLODModelURLForLevel(selected_ob->model_url,
					/*model min LOD level=*/selected_ob->minModelLODLevel(), /*model LOD level=*/selected_ob->minModelLODLevel(), url_options);

				const std::string local_abs_mesh_path = URL_is_local_path ? toStdString(selected_ob->model_url) : resource_manager->pathForURL(base_lod_mesh_URL);

				ModelLoading::MakeGLObjectResults results;
				ModelLoading::makeGLObjectForModelFile(*opengl_engine, *opengl_engine->vert_buf_allocator, worker_allocator.ptr(), local_abs_mesh_path,
					/*do_opengl_stuff=*/true,
					results
				);
			
				selected_ob->opengl_engine_ob = results.gl_ob;
				selected_ob->opengl_engine_ob->ob_to_world_matrix = obToWorldMatrix(*selected_ob);

				updateDrawSnowForObject(*selected_ob);
				opengl_engine->addObject(selected_ob->opengl_engine_ob);

				opengl_engine->selectObject(selected_ob->opengl_engine_ob);

				if(BitUtils::isBitSet(selected_ob->changed_flags, WorldObject::MODEL_URL_CHANGED))
				{
					if(URL_is_local_path)
					{
						// If the user selected a mesh that is not a bmesh, convert it to bmesh.
						std::string bmesh_disk_path;
						if(!hasExtension(local_abs_mesh_path, "bmesh")) 
						{
							// Save as bmesh in temp location
							bmesh_disk_path = PlatformUtils::getTempDirPath() + "/temp.bmesh";

							BatchedMesh::WriteOptions write_options;
							write_options.compression_level = 9; // Use a somewhat high compression level, as this mesh is likely to be read many times, and only encoded here.
							// TODO: show 'processing...' dialog while it compresses and saves?
							results.batched_mesh->writeToFile(bmesh_disk_path, write_options);
						}
						else
							bmesh_disk_path = local_abs_mesh_path;

						// Compute hash over model
						const uint64 model_hash = FileChecksum::fileChecksum(bmesh_disk_path);

						const std::string original_filename = FileUtils::getFilename(toStdString(selected_ob->model_url)); // Use the original filename, not 'temp.bmesh'.
						const URLString mesh_URL = ResourceManager::URLForNameAndExtensionAndHash(original_filename, ::getExtension(bmesh_disk_path), model_hash); // Make a URL like "projectdog_png_5624080605163579508.png"

						// Copy model to local resources dir if not already there.  UploadResourceThread will read from here.
						if(!this->resource_manager->isFileForURLPresent(mesh_URL))
							this->resource_manager->copyLocalFileToResourceDir(bmesh_disk_path, mesh_URL);

						selected_ob->model_url = mesh_URL;
					}

					selected_ob->max_model_lod_level = (results.batched_mesh->numVerts() <= 4 * 6) ? 0 : 2; // If this is a very small model (e.g. a cuboid), don't generate LOD versions of it.
					selected_ob->setAABBOS(results.batched_mesh->aabb_os);
					BitUtils::setOrZeroBit(selected_ob->flags, WorldObject::MIN_MODEL_LOD_LEVEL_IS_NEGATIVE_1, (results.batched_mesh->numIndices()/3) > WorldObject::MIN_MODEL_LOD_LEVEL_NEG_1_TRI_THRESHOLD);
				}
				else
				{
//						assert(BitUtils::isBitSet(selected_ob->changed_flags, WorldObject::DYNAMIC_CHANGED));
				}


				// NOTE: do we want to update materials and scale etc. on object, given that we have a new mesh now?

				// Make new physics object
				assert(selected_ob->physics_object.isNull());
				selected_ob->physics_object = new PhysicsObject(/*collidable=*/selected_ob->isCollidable());

				const PhysicsObject::ShapeType shape_type = getShapeTypeWantedForOb(*selected_ob);

				PhysicsShape use_shape = PhysicsWorld::createJoltShapeForBatchedMesh(*results.batched_mesh, shape_type, worker_allocator.ptr());
				if(selected_ob->centre_of_mass_offset_os != Vec3f(0.f))
					use_shape = PhysicsWorld::createCOMOffsetShapeForShape(use_shape, selected_ob->centre_of_mass_offset_os.toVec4fVector());

				selected_ob->physics_object->shape = use_shape;
				selected_ob->physics_object->is_sensor = selected_ob->isSensor();
				selected_ob->physics_object->userdata = selected_ob.ptr();
				selected_ob->physics_object->userdata_type = 0;
				selected_ob->physics_object->ob_uid = selected_ob->uid;
				selected_ob->physics_object->pos = selected_ob->pos.toVec4fPoint();
				selected_ob->physics_object->rot = Quatf::fromAxisAndAngle(normalise(selected_ob->axis), selected_ob->angle);
				selected_ob->physics_object->scale = useScaleForWorldOb(selected_ob->scale);
			
				selected_ob->physics_object->motion_type = selected_ob->isDynamic() ? PhysicsObject::MotionType_dynamic : ((!selected_ob->script.empty()) ? PhysicsObject::MotionType_kinematic : PhysicsObject::MotionType_static);

				selected_ob->physics_object->is_sphere = isModelURLBuiltInIcosahedron(FileUtils::getFilenameStringView(selected_ob->model_url));
				selected_ob->physics_object->is_cube   = isModelURLBuiltInCube(       FileUtils::getFilenameStringView(selected_ob->model_url));

				selected_ob->physics_object->mass = selected_ob->mass;
				selected_ob->physics_object->friction = selected_ob->friction;
				selected_ob->physics_object->restitution = selected_ob->restitution;
			
				physics_world->addObject(selected_ob->physics_object);


				BitUtils::zeroBit(selected_ob->changed_flags, WorldObject::MODEL_URL_CHANGED);
				BitUtils::zeroBit(selected_ob->changed_flags, WorldObject::DYNAMIC_CHANGED);
				BitUtils::zeroBit(selected_ob->changed_flags, WorldObject::PHYSICS_VALUE_CHANGED);
			}
		}


		// Copy all dependencies into resource directory if they are not there already.
		// URLs will actually be paths from editing for now.
		WorldObject::GetDependencyOptions options;
		options.tex_format_prefs = this->tex_format_prefs;
		options.include_lightmaps = this->use_lightmaps;
		options.get_optimised_mesh = false;//this->server_has_optimised_meshes;
		DependencyURLVector URLs;
		selected_ob->appendDependencyURLsBaseLevel(options, URLs);

		for(size_t i=0; i<URLs.size(); ++i)
		{
			if(FileUtils::fileExists(URLs[i].URL)) // If this was a local path:
			{
				const URLString local_path = URLs[i].URL;
				const URLString URL = ResourceManager::URLForPathAndHash(toStdString(local_path), FileChecksum::fileChecksum(local_path));

				// Copy model to local resources dir.
				resource_manager->copyLocalFileToResourceDir(toStdString(local_path), URL);
			}
		}
		


		selected_ob->convertLocalPathsToURLS(*this->resource_manager);

		//if(!task_manager)
		//	task_manager = new glare::TaskManager("GUIClient general task manager", myClamp<size_t>(PlatformUtils::getNumLogicalProcessors() / 2, 1, 8)); // Currently just used for LODGeneration::generateLODTexturesForMaterialsIfNotPresent().

		// Generate LOD textures for materials, if not already present on disk.
		// Note that server will also generate LOD textures, however the client may want to display a particular LOD texture immediately, so generate on the client as well.
		//TEMP LODGeneration::generateLODTexturesForMaterialsIfNotPresent(selected_ob->materials, *resource_manager, *task_manager);

		const int ob_lod_level = getObjectLODLevel(*selected_ob, cam_controller.getPosition());
		const float max_dist_for_ob_lod_level = selected_ob->getMaxDistForLODLevel(ob_lod_level);

		startLoadingTexturesForObject(*selected_ob, ob_lod_level, max_dist_for_ob_lod_level, max_dist_for_ob_lod_level/*TEMP*/);

		startDownloadingResourcesForObject(selected_ob.ptr(), ob_lod_level);

		//if(selected_ob->model_url.empty())// || resource_manager->isFileForURLPresent(selected_ob->model_url))
		{
			Matrix4f new_ob_to_world_matrix = obToWorldMatrix(*selected_ob);

			// NOTE: opengl_ob is null for splat objects, which are drawn by GaussianSplatRenderer rather than as a GLObject.
			// Everything below other than the GL transform-update calls applies to them too, so don't gate on it.
			GLObjectRef opengl_ob = selected_ob->opengl_engine_ob;
			{
				js::Vector<EdgeMarker, 16> edge_markers;
				Vec3d new_ob_pos;
				const bool valid = clampObjectPositionToParcelForNewTransform(
					*selected_ob,
					selected_ob->pos,
					new_ob_to_world_matrix,
					edge_markers,
					new_ob_pos);
				if(valid)
				{
					new_ob_to_world_matrix.setColumn(3, new_ob_pos.toVec4fPoint());
					selected_ob->setTransformAndHistory(new_ob_pos, selected_ob->axis, selected_ob->angle);

					// Update in opengl engine.
					if(selected_ob->object_type == WorldObject::ObjectType_Generic || selected_ob->object_type == WorldObject::ObjectType_VoxelGroup)
					{
						// Update materials
						if(opengl_ob)
						{
							if(!opengl_ob->materials.empty())
							{
								opengl_ob->materials.resize(myMax(opengl_ob->materials.size(), selected_ob->materials.size()));

								glare::ArenaFrame frame(arena_allocator);

								for(size_t i=0; i<myMin(opengl_ob->materials.size(), selected_ob->materials.size()); ++i)
									ModelLoading::setGLMaterialFromWorldMaterial(*selected_ob->materials[i], ob_lod_level, selected_ob->lightmap_url, /*tex_format_prefs=*/this->tex_format_prefs, *this->resource_manager, &arena_allocator,
										opengl_ob->materials[i]
									);

								assignLoadedOpenGLTexturesToMats(selected_ob.ptr());
							}
						}

						opengl_engine->objectMaterialsUpdated(*opengl_ob);
					}
					else if(selected_ob->object_type == WorldObject::ObjectType_Hypercard)
					{
						if(BitUtils::isBitSet(selected_ob->changed_flags, WorldObject::CONTENT_CHANGED))
						{
							BitUtils::zeroBit(selected_ob->changed_flags, WorldObject::CONTENT_CHANGED);

							// Re-create opengl-ob
							//ui->glWidget->makeCurrent();

							opengl_ob->materials.resize(1);
							opengl_ob->materials[0].tex_matrix = Matrix2f(1, 0, 0, -1); // OpenGL expects texture data to have bottom left pixel at offset 0, we have top left pixel, so flip

							const OpenGLTextureKey tex_key = OpenGLTextureKey("_HYPCRD_") + OpenGLTextureKey(toString(XXH64(selected_ob->content.data(), selected_ob->content.size(), 1)));

							// If the hypercard texture is already loaded, use it
							opengl_ob->materials[0].albedo_texture = opengl_engine->getTextureIfLoaded(tex_key);
							opengl_ob->materials[0].tex_path = tex_key;

							if(opengl_ob->materials[0].albedo_texture.isNull())
							{
								const bool just_added = checkAddTextureToProcessingSet(tex_key);
								if(just_added) // not being loaded already:
								{
									Reference<MakeHypercardTextureTask> task = new MakeHypercardTextureTask();
									task->tex_key = tex_key;
									task->result_msg_queue = &this->msg_queue;
									task->hypercard_content = selected_ob->content;
									task->opengl_engine = opengl_engine;
									task->fonts = this->gl_ui->getFonts();
									task->emoji_fonts = this->gl_ui->getEmojiFonts();
									task->worker_allocator = worker_allocator;
									task->texture_loaded_msg_allocator = texture_loaded_msg_allocator;
									task->upload_thread = opengl_upload_thread;
									const LoadItemQueueKey queue_key(URLString(tex_key), LoadItemQueueKey::Type_Texture);
									load_item_queue.enqueueItem(queue_key, *selected_ob, task, /*max task dist=*/200.f);
								}

								loading_texture_key_to_hypercard_UID_map[tex_key].insert(selected_ob->uid);
							}

							opengl_ob->ob_to_world_matrix = new_ob_to_world_matrix;
							opengl_engine->objectMaterialsUpdated(*opengl_ob);

							selected_ob->opengl_engine_ob = opengl_ob;
						}
					}
					else if(selected_ob->object_type == WorldObject::ObjectType_Text)
					{
						// Re-create opengl and physics objects
						recreateTextGraphicsAndPhysicsObs(selected_ob.ptr());

						BitUtils::zeroBit(selected_ob->changed_flags, WorldObject::CONTENT_CHANGED);

						opengl_ob = selected_ob->opengl_engine_ob;//new_opengl_ob;

						opengl_engine->selectObject(/*new_opengl_ob*/selected_ob->opengl_engine_ob);
					}
					else if(selected_ob->object_type == WorldObject::ObjectType_Spotlight)
					{
						updateSpotlightGraphicsEngineData(new_ob_to_world_matrix, selected_ob.ptr());
					}

					// Update transform of OpenGL object
					if(opengl_ob.nonNull())
					{
						opengl_ob->ob_to_world_matrix = new_ob_to_world_matrix;
						opengl_engine->updateObjectTransformData(*opengl_ob);
					}

					updateSplatObjectTransform(*selected_ob);

					// Update physics object transform
					if(selected_ob->physics_object)
					{
						selected_ob->physics_object->collidable = selected_ob->isCollidable();
						physics_world->setNewObToWorldTransform(*selected_ob->physics_object, selected_ob->pos.toVec4fVector(), Quatf::fromAxisAndAngle(normalise(selected_ob->axis.toVec4fVector()), selected_ob->angle),
							useScaleForWorldOb(selected_ob->scale).toVec4fVector());
					}

					// Update in Indigo view
					//ui->indigoView->objectTransformChanged(*selected_ob);

					selected_ob->transformChanged();

					Lock lock(this->world_state->mutex);

					if(selected_ob->isDynamic() && !isObjectPhysicsOwnedBySelf(*selected_ob, world_state->getCurrentGlobalTime()) && !isObjectVehicleBeingDrivenByOther(*selected_ob))
					{
						// conPrint("==Taking ownership of physics object in objectEditedSlot()...==");
						takePhysicsOwnershipOfObject(*selected_ob, world_state->getCurrentGlobalTime());
					}


					// Mark as from-local-dirty to send an object updated message to the server
					selected_ob->from_local_dirty |= WorldObject::OTHER_DIRTY;
					this->world_state->dirty_from_local_objects.insert(selected_ob);


					//selected_ob->flags |= WorldObject::LIGHTMAP_NEEDS_COMPUTING_FLAG;
					//objs_with_lightmap_rebuild_needed.insert(selected_ob);
					//lightmap_flag_timer->start(/*msec=*/2000); // Trigger sending update-lightmap update flag message later.


					// Update any instanced copies of object
					//updateInstancedCopiesOfObject(selected_ob.ptr());
				}
				else // Else if new transform is not valid
				{
					showErrorNotification("New object transform is not valid - Object must be entirely in a parcel that you have write permissions for.");
				}
			}
		}

		if(BitUtils::isBitSet(selected_ob->changed_flags, WorldObject::AUDIO_SOURCE_URL_CHANGED))
		{
			this->audio_obs.insert(selected_ob);
			loadAudioForObject(selected_ob.getPointer(), /*loaded buffer=*/nullptr);
		}

		if(BitUtils::isBitSet(selected_ob->changed_flags, WorldObject::SCRIPT_CHANGED))
			reloadChangedScriptForObject(selected_ob.ptr());

		if(selected_ob->browser_vid_player.nonNull())
			selected_ob->browser_vid_player->videoURLMayHaveChanged(this, opengl_engine.ptr(), selected_ob.ptr());

		if(selected_ob->audio_source.nonNull())
		{
			selected_ob->audio_source->pos = selected_ob->getCentroidWS();
			this->audio_engine.sourcePositionUpdated(*selected_ob->audio_source);

			selected_ob->audio_source->volume = selected_ob->audio_volume;
			this->audio_engine.sourceVolumeUpdated(*selected_ob->audio_source);
		}

		// Pass any new particle params and position to the particle emitter, for particle emitter objects.
		updateParticleEmitterForObject(*selected_ob);

		if(this->terrain_system.nonNull() && ::hasPrefix(selected_ob->content, "biome:"))
			this->terrain_system->invalidateVegetationMap(selected_ob->getAABBWS());
	}
}


void GUIClient::updateDrawSnowForObject(WorldObject& ob)
{
	if(ob.opengl_engine_ob.isNull())
		return;

	const bool draw_snow = !ob.isDynamic() && !ob.is_path_controlled; // Vehicles are dynamic objects.
	if(ob.opengl_engine_ob->draw_snow != draw_snow)
	{
		ob.opengl_engine_ob->draw_snow = draw_snow;

		if(opengl_engine->isObjectAdded(ob.opengl_engine_ob)) // If not added yet, addObject() will upload the material data.
			opengl_engine->updateAllMaterialDataOnGPU(*ob.opengl_engine_ob);
	}
}


// Scripted objects (e.g. objects being path controlled) need a kinematic physics object, as moveKinematicObject() ignores non-kinematic bodies.
// If ob has a script, but its physics object is static, recreate the physics object as kinematic, with the same shape.
// Dynamic objects stay dynamic.
void GUIClient::checkMakePhysicsObjectKinematicIfScripted(WorldObject* ob)
{
	if(!ob->physics_object || ob->physics_object->isKinematic() || ob->physics_object->isDynamic() || ob->script.empty() || ob->isDynamic())
		return;

	if(!(ob->object_type == WorldObject::ObjectType_Generic || ob->object_type == WorldObject::ObjectType_VoxelGroup))
		return;

	if(vehicle_controllers.find(ob) != vehicle_controllers.end()) // Don't replace the physics object of a vehicle being controlled.
		return;

	const PhysicsObjectRef old_physics_ob = ob->physics_object;

	PhysicsObjectRef new_physics_ob = new PhysicsObject(/*collidable=*/ob->isCollidable());
	new_physics_ob->shape = old_physics_ob->shape; // Includes any centre-of-mass offset decoration.
	new_physics_ob->is_sensor = ob->isSensor();
	new_physics_ob->userdata = ob;
	new_physics_ob->userdata_type = 0;
	new_physics_ob->ob_uid = ob->uid;
	new_physics_ob->pos = ob->pos.toVec4fPoint();
	new_physics_ob->rot = Quatf::fromAxisAndAngle(normalise(ob->axis), ob->angle);
	new_physics_ob->scale = useScaleForWorldOb(ob->scale);
	new_physics_ob->motion_type = PhysicsObject::MotionType_kinematic;
	new_physics_ob->is_sphere = old_physics_ob->is_sphere;
	new_physics_ob->is_cube   = old_physics_ob->is_cube;
	new_physics_ob->mass = ob->mass;
	new_physics_ob->friction = ob->friction;
	new_physics_ob->restitution = ob->restitution;

	checkRemoveObAndSetRefToNull(physics_world, ob->physics_object);

	ob->physics_object = new_physics_ob;
	physics_world->addObject(new_physics_ob);
}


// Loads the changed script for ob (which should have the SCRIPT_CHANGED flag set), and recreates any vehicle controller for it.
// Script load errors are shown as notifications and passed to the object's script editor window, not thrown.
void GUIClient::reloadChangedScriptForObject(WorldObject* ob)
{
	try
	{
		WorldStateLock lock(this->world_state->mutex);

		// Try loading script first
		loadScriptForObject(ob, lock);

		// If we got here, new script was valid and loaded successfully.

		// If we were controlling a vehicle whose script just changed, we want to update the vehicle controller.  We will do this by destroying it and creating a new one,
		// then making the user enter the vehicle again.
		// If the script failed to load, due to e.g. a syntax error, then we don't want to destroy the vehicle controller, hence this code is after loadScriptForObject().
		// See if we were in a vehicle whose script just changed.  Set prev_seat_index to the seat we were in if so.
		int prev_seat_index = -1;
		if(vehicle_controller_inside.nonNull() && vehicle_controller_inside->getControlledObject() == ob)
			prev_seat_index = cur_seat_index;

		destroyVehiclePhysicsControllingObject(ob); // Destroy old vehicle controller for object

		if(prev_seat_index >= 0) // If we were in the vehicle for this object:
		{
			if(ob->vehicle_script.nonNull())
			{
				Reference<VehiclePhysics> controller = createVehicleControllerForScript(ob);
				vehicle_controllers.insert(std::make_pair(ob, controller));
				this->vehicle_controller_inside = controller;
				this->vehicle_controller_inside->userEnteredVehicle(/*seat index=*/prev_seat_index);
			}
		}
	}
	catch(glare::Exception& e)
	{
		// Don't show a modal message box on script error, display non-modal error notification (and write to log) instead.
		logMessage("Error while loading script: " + e.what());
		showErrorNotification("Error while loading script: " + e.what());

		// Pass to UIInterface to show on script editor window if applicable
		ui_interface->luaErrorOccurred(e.what() + "\nThe script is not running.", ob->uid, /*underline_error_line=*/true);
	}
}


// Sets the script of the object with the given UID, sends the change to the server, and reloads the script.
// Used by script editor windows, which stay open when their object is not selected.
// For the selected object, the object editor path (objectEdited()) should be used instead, so that the object editor stays in sync.
// Throws glare::Exception if there is no such object or the script is too long.
void GUIClient::setObjectScript(UID ob_uid, const std::string& script)
{
	WorldObjectRef ob;
	{
		Lock lock(this->world_state->mutex);
		auto res = this->world_state->objects.find(ob_uid);
		if(res == this->world_state->objects.end())
			throw glare::Exception("Could not find object " + ob_uid.toString() + ", it may have been deleted.");
		ob = res.getValue();
	}

	if(!objectModificationAllowedWithMsg(*ob, "edit"))
		return;

	if(script.size() > WorldObject::MAX_SCRIPT_SIZE)
		throw glare::Exception("Script is too long (max " + toString(WorldObject::MAX_SCRIPT_SIZE) + " bytes).");

	undo_buffer.startWorldObjectEdit(*ob);

	ob->script = script;
	BitUtils::setBit(ob->changed_flags, WorldObject::SCRIPT_CHANGED);
	ob->last_modified_time = TimeStamp::currentTime(); // Gets set on server as well, this is just for updating the local display.

	undo_buffer.finishWorldObjectEdit(*ob);
	force_new_undo_edit = true; // So that the next object editor edit (of the selected object) doesn't get merged into this edit.

	{
		Lock lock(this->world_state->mutex);

		// Mark as from-local-dirty to send an object updated message to the server
		ob->from_local_dirty |= WorldObject::OTHER_DIRTY;
		this->world_state->dirty_from_local_objects.insert(ob);
	}

	checkMakePhysicsObjectKinematicIfScripted(ob.ptr());

	reloadChangedScriptForObject(ob.ptr());

	// Download any resources newly declared by the script.
	startDownloadingResourcesForObject(ob.ptr(), getObjectLODLevel(*ob, cam_controller.getPosition()));
}


void GUIClient::updateSpotlightGraphicsEngineData(const Matrix4f& ob_to_world_matrix, WorldObject* ob)
{
	GLObjectRef opengl_ob = ob->opengl_engine_ob;
	GLLightRef light = ob->opengl_light;
	if(opengl_ob.nonNull() && light.nonNull())
	{
		light->gpu_data.dir = normalise(ob_to_world_matrix * Vec4f(0, 0, -1, 0));

		const float use_cone_start_angle = myClamp(ob->type_data.spotlight_data.cone_start_angle, MIN_SPOTLIGHT_CONE_ANGLE, Maths::pi<float>() - 0.01f);
		const float use_cone_end_angle = myClamp(
			myMax(ob->type_data.spotlight_data.cone_end_angle, ob->type_data.spotlight_data.cone_start_angle + 0.01f), // end angle should be >= start angle.
			MIN_SPOTLIGHT_CONE_ANGLE + 0.01f, Maths::pi<float>());

		light->gpu_data.cone_min_cos_angle = std::cos(use_cone_end_angle);
		light->gpu_data.cone_max_cos_angle = std::cos(use_cone_start_angle); 
		assert(light->gpu_data.cone_min_cos_angle < light->gpu_data.cone_max_cos_angle);

		float scale;
		light->gpu_data.col = computeSpotlightColour(*ob, use_cone_start_angle, use_cone_end_angle, scale);

		opengl_engine->setLightPos(light, ob->pos.toVec4fPoint());


		// Use material[1] from the WorldObject as the light housing GL material.
		glare::ArenaFrame frame(arena_allocator);
		opengl_ob->materials.resize(2);
		if(ob->materials.size() >= 2)
			ModelLoading::setGLMaterialFromWorldMaterial(*ob->materials[1], /*lod level=*//*ob_lod_level*/0, /*lightmap URL=*/"", /*tex_format_prefs=*/this->tex_format_prefs, *resource_manager, &arena_allocator, /*open gl mat=*/opengl_ob->materials[0]);
		else
			opengl_ob->materials[0].albedo_linear_rgb = toLinearSRGB(Colour3f(0.85f));

		// Apply a light emitting material to the light surface material in the spotlight model.
		if(ob->materials.size() >= 1)
		{
			opengl_ob->materials[1].emission_linear_rgb = toLinearSRGB(ob->materials[0]->colour_rgb);
			opengl_ob->materials[1].emission_scale = scale;
		}

		opengl_engine->objectMaterialsUpdated(*opengl_ob);
	}
}


void GUIClient::recreateTextGraphicsAndPhysicsObs(WorldObject* ob)
{
	// conPrint("recreateTextGraphicsAndPhysicsObs");

	removeAndDeleteGLAndPhysicsObjectsForOb(*ob);

	const Matrix4f ob_to_world_matrix = obToWorldMatrix(*ob);

	PhysicsObjectRef new_physics_ob;
	GLObjectRef new_opengl_ob;
	createGLAndPhysicsObsForText(ob_to_world_matrix, ob, /*use_materialise_effect*/false, new_physics_ob, new_opengl_ob);

	ob->opengl_engine_ob = new_opengl_ob;
	ob->physics_object = new_physics_ob;
	ob->setAABBOS(new_opengl_ob->mesh_data->aabb_os);

	opengl_engine->addObject(ob->opengl_engine_ob);

	physics_world->addObject(ob->physics_object);
}


Reference<VehiclePhysics> GUIClient::createVehicleControllerForScript(WorldObject* ob)
{
	Reference<VehiclePhysics> controller;

	if(ob->vehicle_script.isType<Scripting::HoverCarScript>())
	{
		const Scripting::HoverCarScript* hover_car_script = ob->vehicle_script.downcastToPtr<Scripting::HoverCarScript>();

		HoverCarPhysicsSettings hover_car_physics_settings;
		hover_car_physics_settings.hovercar_mass = ob->mass;
		hover_car_physics_settings.script_settings = hover_car_script->settings.downcast<Scripting::HoverCarScriptSettings>();

		physics_world->setObjectLayer(ob->physics_object, Layers::MOVING);

		controller = new HoverCarPhysics(ob, ob->physics_object->jolt_body_id, hover_car_physics_settings, *physics_world, particle_manager.ptr());
	}
	else if(ob->vehicle_script.isType<Scripting::BoatScript>())
	{
		const Scripting::BoatScript* boat_script = ob->vehicle_script.downcastToPtr<Scripting::BoatScript>();

		BoatPhysicsSettings physics_settings;
		physics_settings.boat_mass = ob->mass;
		physics_settings.script_settings = boat_script->settings.downcast<Scripting::BoatScriptSettings>();

		physics_world->setObjectLayer(ob->physics_object, Layers::MOVING);

		controller = new BoatPhysics(ob, ob->physics_object->jolt_body_id, physics_settings, *physics_world, &audio_engine, base_dir_path, particle_manager.ptr(), terrain_decal_manager.ptr());
	}
	else if(ob->vehicle_script.isType<Scripting::SnowboardScript>())
	{
		physics_world->setObjectLayer(ob->physics_object, Layers::MOVING);
		controller = new SnowboardPhysics(ob, ob->vehicle_script->settings.downcast<Scripting::SnowboardScriptSettings>(), *physics_world, opengl_engine.ptr(), snow_track_map.ptr(), &audio_engine, base_dir_path);
	}
	else if(ob->vehicle_script.isType<Scripting::BikeScript>())
	{
		const Scripting::BikeScript* bike_script = ob->vehicle_script.downcastToPtr<Scripting::BikeScript>();

		BikePhysicsSettings bike_physics_settings;
		bike_physics_settings.bike_mass = ob->mass;
		bike_physics_settings.script_settings = bike_script->settings.downcast<Scripting::BikeScriptSettings>();

		controller = new BikePhysics(ob, bike_physics_settings, *physics_world, &audio_engine, base_dir_path, particle_manager.ptr());
	}
	else if(ob->vehicle_script.isType<Scripting::CarScript>())
	{
		const Scripting::CarScript* car_script = ob->vehicle_script.downcastToPtr<Scripting::CarScript>();

		CarPhysicsSettings car_physics_settings;
		//car_physics_settings.bike_mass = ob->mass;
		car_physics_settings.script_settings = car_script->settings.downcast<Scripting::CarScriptSettings>();

		controller = new CarPhysics(ob, ob->physics_object->jolt_body_id, car_physics_settings, *physics_world, &audio_engine, base_dir_path, particle_manager.ptr());
	}
	else
		throw glare::Exception("invalid vehicle_script type");

	controller->setDebugVisEnabled(ui_interface->showVehiclePhysicsVisEnabled(), *opengl_engine);
	return controller;
}


void GUIClient::posAndRot3DControlsToggled(bool enabled)
{
	if(enabled)
	{
		if(selected_obs.nonEmpty())
		{
			bool have_edit_permissions = true;
			for(auto it = selected_obs.begin(); it != selected_obs.end(); ++it)
				if(!objectModificationAllowed(**it))
					have_edit_permissions = false;

			// Add the transform gizmo, at the selection pivot.
			if(have_edit_permissions)
				transform_gizmo = new TransformGizmo(opengl_engine.ptr(), getSelectionPivotWS());
		}
	}
	else
	{
		transform_gizmo = nullptr;
	}
}


void GUIClient::sendLightmapNeededFlagsSlot()
{
	conPrint("GUIClient::sendLightmapNeededFlagsSlot");

	// Go over set of objects to lightmap (objs_with_lightmap_rebuild_needed) and add any object within the lightmap effect distance.
	if(false)
	{
		const float D = 100.f;

		Lock lock(this->world_state->mutex);

		std::vector<WorldObject*> other_obs_to_lightmap;

		for(auto it = objs_with_lightmap_rebuild_needed.begin(); it != objs_with_lightmap_rebuild_needed.end(); ++it)
		{
			WorldObjectRef ob = *it;

			for(auto other_it = this->world_state->objects.valuesBegin(); other_it != this->world_state->objects.valuesEnd(); ++other_it)
			{
				WorldObject* other_ob = other_it.getValue().ptr();

				const float dist = (float)other_ob->pos.getDist(ob->pos);
				if(dist < D)
					other_obs_to_lightmap.push_back(other_ob);
			}
		}

		// Append other_obs_to_lightmap to objs_with_lightmap_rebuild_needed
		for(size_t i=0; i<other_obs_to_lightmap.size(); ++i)
		{
			objs_with_lightmap_rebuild_needed.insert(other_obs_to_lightmap[i]);
			conPrint("Adding object with UID " + other_obs_to_lightmap[i]->uid.toString());

			other_obs_to_lightmap[i]->flags |= WorldObject::LIGHTMAP_NEEDS_COMPUTING_FLAG;
		}
	}


	
	for(auto it = objs_with_lightmap_rebuild_needed.begin(); it != objs_with_lightmap_rebuild_needed.end(); ++it)
	{
		WorldObjectRef ob = *it;

		// Enqueue ObjectFlagsChanged
		MessageUtils::initPacket(scratch_packet, Protocol::ObjectFlagsChanged);
		writeToStream(ob->uid, scratch_packet);
		scratch_packet.writeUInt32(ob->flags);

		enqueueMessageToSend(*this->client_thread, scratch_packet);
	}

	objs_with_lightmap_rebuild_needed.clear();
}


static std::string makeURL(const std::string& server_hostname, const std::string& server_worldname, const Vec3d& pos, double heading_deg)
{
	// Use doubleToStringNDecimalPlaces instead of doubleToStringMaxNDecimalPlaces, as the latter is distracting due to flickering URL length when moving.
	// Use two decimal places for z coordinate so that when spawning, with gravity enabled initially, we have sufficient vertical resolution to be detected as on ground, so flying animation doesn't play.
	std::string url;
	url.reserve(128);
	url += "sub://";
	url += server_hostname;
	url += "/";
	url += server_worldname;
	url += "?x="; 
	url += doubleToStringNDecimalPlaces(pos.x, 1);
	url += "&y=";
	url += doubleToStringNDecimalPlaces(pos.y, 1);
	url += "&z="; 
	url += doubleToStringNDecimalPlaces(pos.z, 2);
	url += "&heading=";
	url += doubleToStringNDecimalPlaces(heading_deg, 1);
	return url;
}


// Visit a substrata 'sub://' URL.  Checks hostname and only reconnects if the hostname is different from the current one.
// Called when a user uses an object with a sub:// target URL, or a user walks through a teleport, or a user presses the back button.
void GUIClient::visitSubURL(const std::string& URL, bool push_prev_URL_on_nav_stack, bool adjust_cur_URL_pos_back) 
{
	if(push_prev_URL_on_nav_stack)
	{
		// Push a URL entry onto the navigation stack that the back button will come back to.
		std::string current_URL = this->getCurrentURL();

		// Modify the URL to move the player back a metre or so, so they are not right up against the portal, which may be confusing.
		if(adjust_cur_URL_pos_back)
		{
			try
			{
				URLParseResults parse_res = URLParser::parseURL(::stripHeadAndTailWhitespace(current_URL));
				if(parse_res.parsed_x && parse_res.parsed_y && parse_res.parsed_z && parse_res.parsed_heading)
				{
					Vec3d p(parse_res.x, parse_res.y, parse_res.z);
					Vec3d forwards(std::cos(::degreeToRad(parse_res.heading)), std::sin(::degreeToRad(parse_res.heading)), 0);
					p -= forwards * 1.5;

					current_URL = makeURL(parse_res.hostname, parse_res.worldname, p, parse_res.heading);
				}
			}
			catch(glare::Exception& e)
			{
				conPrint("Error while parsing URL: " + e.what());
			}
		}

		navigation_stack.push_back(current_URL);

		// conPrint("-----------------------Pushed entry onto nav stack, new stack:------------------------------");
		// for(int i=(int)navigation_stack.size()-1; i >= 0; --i)
		// 	conPrint(toString(i) + ": " + navigation_stack[i]);
	}

	URLParseResults parse_res = URLParser::parseURL(::stripHeadAndTailWhitespace(URL));

	const std::string hostname  = parse_res.hostname;
	const std::string worldname = parse_res.worldname;

	if(parse_res.parsed_parcel_uid)
		this->url_parcel_uid = parse_res.parcel_uid;
	else
		this->url_parcel_uid = -1;

	// If we have explicit coordinates in the URL, use those, otherwise use the world settings spawn pos.
	this->go_to_world_spawn_pos = !parse_res.parsed_x && !parse_res.parsed_y && !parse_res.parsed_z;

	const bool change_to_different_world_msg_supported = server_protocol_version >= 44; // ChangeToDifferentWorld message was added in protocol version 44.

	if((hostname != this->server_hostname) || ((worldname != this->server_worldname) && !change_to_different_world_msg_supported))
	{
		// Connect to a different server, or reconnect to the same server
		connectToServer(parse_res);
	}
	else if(worldname != this->server_worldname)
	{
		changeToDifferentWorld(parse_res);
	}

	// When the player spawns, gravity will be turned off, so they don't e.g. fall through buildings before they have been loaded.
	// Turn it on as soon as the player tries to move.
	this->player_physics.setGravityEnabled(false);

	// If we had a URL with a parcel UID, like sub://substrata.info/parcel/10, then look up the parcel to get its position, then go there.
	// Note that this could fail if the parcels are not loaded yet.
	if(parse_res.parsed_parcel_uid)
	{
		Lock lock(this->world_state->mutex);
		const auto res = this->world_state->parcels.find(ParcelID(parse_res.parcel_uid));
		if(res != this->world_state->parcels.end())
		{
			this->cam_controller.setFirstAndThirdPersonPositions(res->second->getVisitPosition());
			this->player_physics.setEyePosition(res->second->getVisitPosition());
			showInfoNotification("Jumped to parcel " + toString(parse_res.parcel_uid));
		}
		else
			throw glare::Exception("Could not find parcel with id " + toString(parse_res.parcel_uid));
	}
	else
	{
		this->cam_controller.setAngles(Vec3d(/*heading=*/::degreeToRad(parse_res.heading), /*pitch=*/Maths::pi_2<double>(), /*roll=*/0));
		this->cam_controller.setFirstAndThirdPersonPositions(Vec3d(parse_res.x, parse_res.y, parse_res.z));
		this->player_physics.setEyePosition(Vec3d(parse_res.x, parse_res.y, parse_res.z));
	}

	// Enable materialise effect on our avatar
	{
		WorldStateLock lock(this->world_state->mutex);
		Avatar* avatar = getOurAvatar(lock);
		if(avatar && avatar->graphics.skinned_gl_ob)
		{
			const float current_time = (float)Clock::getTimeSinceInit();
			for(size_t z=0; z<avatar->graphics.skinned_gl_ob->materials.size(); ++z)
			{
				avatar->graphics.skinned_gl_ob->materials[z].materialise_effect = true;
				avatar->graphics.skinned_gl_ob->materials[z].materialise_start_time = current_time;
			}
			opengl_engine->objectMaterialsUpdated(*avatar->graphics.skinned_gl_ob);
		}
	}
}


void GUIClient::disconnectFromServerAndClearAllObjects() // Remove any WorldObjectRefs held by GUIClient.
{
	ui_interface->clientDisconnectingFromServer();

	// Destroying photo mode also waits for photo uploads, which use client_tls_config.
	if(photo_mode_ui)
		setPhotoModeEnabled(false);

	udp_socket = NULL;

	load_item_queue.clear();
	model_and_texture_loader_task_manager.cancelAndWaitForTasksToComplete();
	model_loaded_messages_to_process.clear();
	texture_loaded_messages_to_process.clear();
	splat_loaded_messages_to_process.clear();
	splat_data_cache.clear();

	upload_queue.clear();

	// Kill any existing threads connected to the server
	net_resource_download_thread_manager.killThreadsBlocking();
	client_udp_handler_thread_manager.killThreadsBlocking();
	mic_read_thread_manager.killThreadsBlocking();

#if defined(EMSCRIPTEN)
	emscripten_resource_downloader.shutdown();
#endif

	this->client_thread_manager.killThreadsNonBlocking(); // Suggests to client_thread to quit, by calling ClientThread::kill(), which sets should_die = 1.
	resource_download_thread_manager.killThreadsNonBlocking(); // Suggests to DownloadResourcesThreads to quit, by calling DownloadResourcesThread::kill(), which sets should_die = 1.
	resource_upload_thread_manager.killThreadsNonBlocking(); // Suggests to UploadResourcesThreads to quit, by calling UploadResourcesThread::kill(), which sets should_die = 1.

	// Wait for some period of time to see if client_thread and resource download threads quit.  If not, hard-kill them by calling killConnection().
	Timer timer;
	while((this->client_thread_manager.getNumThreads() > 0) || (resource_download_thread_manager.getNumThreads() > 0) || (resource_upload_thread_manager.getNumThreads() > 0)) // While client_thread or a resource download thread is still running:
	{
		if(timer.elapsed() > 1.0)
		{
			logAndConPrintMessage("Reached time limit waiting for client_thread or resource download threads to close.  Hard-killing connection(s)");
			logAndConPrintMessage("this->client_thread_manager.getNumThreads(): " + toString(this->client_thread_manager.getNumThreads()));
			logAndConPrintMessage("this->resource_download_thread_manager.getNumThreads(): " + toString(this->resource_download_thread_manager.getNumThreads()));
			logAndConPrintMessage("this->resource_upload_thread_manager.getNumThreads(): " + toString(this->resource_upload_thread_manager.getNumThreads()));

			if(this->client_thread_manager.getNumThreads() > 0)
			{
				if(client_thread.nonNull())
					this->client_thread->killConnection(); // Calls shutdownAndClose on socket, which should interrupt any blocking socket calls.

				this->client_thread = NULL;
				this->client_thread_manager.killThreadsBlocking();
			}

			if(resource_download_thread_manager.getNumThreads() > 0)
			{
				Lock lock(resource_download_thread_manager.getMutex());
				for(auto it = resource_download_thread_manager.getThreads().begin(); it != resource_download_thread_manager.getThreads().end(); ++it)
				{
					Reference<MessageableThread> thread = *it;
					assert(thread.isType<DownloadResourcesThread>());
					if(thread.isType<DownloadResourcesThread>())
						thread.downcastToPtr<DownloadResourcesThread>()->killConnection();
				}
			}

			if(resource_upload_thread_manager.getNumThreads() > 0)
			{
				Lock lock(resource_upload_thread_manager.getMutex());
				for(auto it = resource_upload_thread_manager.getThreads().begin(); it != resource_upload_thread_manager.getThreads().end(); ++it)
				{
					Reference<MessageableThread> thread = *it;
					assert(thread.isType<UploadResourceThread>());
					if(thread.isType<UploadResourceThread>())
						thread.downcastToPtr<UploadResourceThread>()->killConnection();
				}
			}

			break;
		}

		PlatformUtils::Sleep(10);
	}
	this->client_thread = NULL; // Need to make sure client_thread is destroyed, since it hangs on to a bunch of references.
	resource_download_thread_manager.killThreadsBlocking();
	resource_upload_thread_manager.killThreadsBlocking();

	this->client_avatar_uid = UID::invalidUID();
	this->server_protocol_version = 0;


	this->logged_in_user_id = UserID::invalidUserID();
	this->logged_in_user_name = "";
	this->logged_in_user_flags = 0;
	this->logged_in_avatar_settings = AvatarSettings();
	this->logged_in_equipped_gear = GearItems();

	this->server_using_lod_chunks = false;

	if(ui_interface)
	{
		ui_interface->setTextAsNotLoggedIn();

		ui_interface->updateWorldSettingsControlsEditable();

		ui_interface->updateOnlineUsersList();
		//ui->onlineUsersTextEdit->clear();
		ui_interface->clearChatMessages();
		//ui->chatMessagesTextEdit->clear();
	}

	gesture_ui.untoggleMicButton(); // Since mic_read_thread_manager has thread killed above.

	minimap = nullptr;

	builder_ai_ui = nullptr; // We want to reset the Builder AI UI state (turn in progress etc.) so just close the builder AI UI on disconnect from server.

	if(lua_script_ui)
		lua_script_ui->removeAllWidgets();

	if(lua_script_particles)
		lua_script_particles->removeAllEmitters();

	clearAllObjects();
	world_state = nullptr;

	if(particle_manager)
	{
		assert(particle_manager->getRefCount() == 1);
		particle_manager = NULL;
	}

	if(terrain_decal_manager)
	{
		assert(terrain_decal_manager->getRefCount() == 1);
		terrain_decal_manager = NULL;
	}

	snow_track_map = NULL;

#if EMSCRIPTEN
	async_texture_loader = NULL;
#endif

	// Clear textures_processing set etc.
	textures_processing.clear();
	models_processing.clear();
	audio_processing.clear();
	script_content_processing.clear();

	// Clear maps from loading resources to the objects etc. waiting for them, as the objects belong to the world we are leaving.
	loading_model_URL_to_world_ob_UID_map.clear();
	loading_model_URL_to_avatar_UID_map.clear();
	loading_texture_URL_to_world_ob_UID_map.clear();
	loading_texture_URL_to_avatar_UID_map.clear();
	loading_texture_key_to_hypercard_UID_map.clear();
	loading_audio_URL_to_world_ob_UID_map.clear();
	loading_script_contents_to_world_ob_UID_map.clear();
	loading_mesh_URL_to_chunk_coords_map.clear();
	loading_texture_URL_to_chunk_coords_map.clear();

	tex_paths_being_server_processed.clear();
}


// Remove all objects, parcels, avatars etc.. from OpenGL engine and physics engine, and clear world state.
// Remove all particles, decals, deselect all objects etc.
void GUIClient::clearAllObjects()
{
	deselectAllObjects();

	// The precipitation emitter belongs to the world being left.  It's re-added when the next world's settings are received, if they enable precipitation.
	removePrecipitationEmitter();

	vehicle_controller_inside = nullptr;
	vehicle_controllers.clear();

	seat_sitting_on = nullptr;

	if(world_state)
	{
		Lock lock(this->world_state->mutex);
		
		// Remove all objects, parcels, avatars etc.. from OpenGL engine and physics engine.
		for(auto it = world_state->objects.valuesBegin(); it != world_state->objects.valuesEnd(); ++it)
		{
			WorldObject* ob = it.getValue().ptr();

			if(ob->opengl_engine_ob)
			{
				removeAnimatedTextureUse(*ob->opengl_engine_ob, *animated_texture_manager);
				opengl_engine->removeObject(ob->opengl_engine_ob);
			}

			if(ob->opengl_light)
				opengl_engine->removeLight(ob->opengl_light);

			checkRemoveObAndSetRefToNull(physics_world, ob->physics_object);

			ob->splat_handle = GaussianSplatRenderer::invalid_handle; // Cleared en masse by the removeAllObjects() call below.

			removeParticleEmitterForObject(*ob);

			if(ob->audio_source)
			{
				this->audio_engine.removeSource(ob->audio_source);
				ob->audio_state = WorldObject::AudioState_NotLoaded;
			}

			removeInstancesOfObject(ob);

			ob->move_to_controller = nullptr; // Break reference cycle (the ObjectMoveToController has a ref to the object)
		}

		// Remove all splat clouds in one go, rather than one per object: removing a member of a merged cloud re-uploads
		// the rest of that cloud.
		if(opengl_engine) // Will be null if OpenGL initialisation failed.
			opengl_engine->getSplatRenderer().removeAllObjects();

		for(auto it = world_state->parcels.begin(); it != world_state->parcels.end(); ++it)
		{
			Parcel* parcel = it->second.ptr();
			checkRemoveObAndSetRefToNull(opengl_engine, parcel->opengl_engine_ob);
			checkRemoveObAndSetRefToNull(physics_world, parcel->physics_object);
		}

		for(auto it = world_state->avatars.begin(); it != world_state->avatars.end(); ++it)
		{
			Avatar* avatar = it->second.ptr();

			avatar->entered_vehicle = NULL;

			avatar->sitting_on_seat = NULL;

			checkRemoveObAndSetRefToNull(opengl_engine, avatar->nametag_gl_ob);
			checkRemoveObAndSetRefToNull(opengl_engine, avatar->speaker_gl_ob);

			avatar->graphics.destroy(*opengl_engine, *physics_world, /*destroy gear models=*/true);

			hud_ui.removeMarkerForAvatar(avatar); // Remove any marker for the avatar from the HUD
			if(minimap)
				minimap->removeMarkerForAvatar(avatar); // Remove any marker for the avatar from the minimap
		}

		for(auto it = world_state->lod_chunks.begin(); it != world_state->lod_chunks.end(); ++it)
		{
			LODChunk* chunk = it->second.ptr();
			if(chunk->graphics_ob)
			{
				opengl_engine->removeObject(chunk->graphics_ob);
				chunk->graphics_ob = NULL;
				chunk->mesh_manager_data = NULL;
			}
			chunk->loading_graphics_ob = NULL; // Discard any partially loaded replacement graphics for the chunk.
			chunk->loading_mesh_manager_data = NULL;
			chunk->loading_combined_array_texture = NULL;
		}

		world_state->clear();
	}

	active_objects.clear();
	obs_with_animated_tex.clear();
	web_view_obs.clear();
	browser_vid_player_obs.clear();
	audio_obs.clear();
	obs_with_scripts.clear();
	obs_with_diagnostic_vis.clear();

	selected_obs.clear();
	selected_parcel = NULL;

	scripted_ob_proximity_checker.clear();

	path_controllers.clear();
	active_move_to_controllers.clear();

	objs_with_lightmap_rebuild_needed.clear();

	proximity_loader.clearAllObjects();

	cur_loading_mesh_data = NULL;

	if(terrain_decal_manager)
		terrain_decal_manager->clearDecals();

	if(snow_track_map)
		snow_track_map->clear();

	if(particle_manager)
		particle_manager->clearParticles();


	discardTerrainEditor();

	if(terrain_system)
	{
		terrain_system->shutdown();
		terrain_system = NULL;
	}
	connected_world_settings.clear();

	if(physics_world)
	{
		assert(physics_world->getNumObjects() == 0);
		physics_world->clear();
	}
}


// Throw away all data that is cached between connections: meshes, physics shapes, textures, animations, splat clouds.
// All objects must have been removed from the OpenGL and physics engines first (e.g. with disconnectFromServerAndClearAllObjects()), otherwise
// the cached items will still be in use, and so won't be freed.
void GUIClient::clearCachedData()
{
	mesh_manager.clear();

	animation_manager.clear();

	splat_data_cache.clear();

	if(biome_manager)
		biome_manager->clearTexturesAndModels(); // Note: must be done before clearTextureCache(), so the biome textures are unused by the time we clear the texture cache.

	if(opengl_engine.nonNull())
		opengl_engine->clearTextureCache();

	if(texture_server.nonNull())
		texture_server->clear();

	// Everything using the shared vertex and index buffers has been destroyed by this point, but the blocks they used are
	// quarantined until the GPU has finished with them (see VertexBufferAllocator.h).  Since we're about to reload the
	// world, wait for the GPU here and get the blocks back, so we start from empty buffers rather than reloading into
	// what looks like a full, fragmented one.  A stall is fine here - we're in the middle of a force-refresh anyway.
	if(opengl_engine.nonNull() && opengl_engine->vert_buf_allocator.nonNull())
		opengl_engine->vert_buf_allocator->waitForGPUAndReleaseAllPendingFrees();
}


void GUIClient::forceRefresh(const URLParseResults& parse_res)
{
	// Do the disconnect process before clearing the cached data, so that the objects using the cached meshes and textures have been removed
	// from the OpenGL and physics engines, and hence the cached items are unused and can be freed.
	disconnectFromServerAndClearAllObjects();

	clearCachedData();

	connectToServer(parse_res);
}


void GUIClient::connectToServer(const URLParseResults& parse_res)
{
	ZoneScoped; // Tracy profiler

	this->last_url_parse_results = parse_res;

	// By default, randomly vary the spawn position a bit so players don't spawn inside other players.
	const double spawn_r = 4.0;
	Vec3d spawn_pos = Vec3d(-spawn_r + 2 * spawn_r * rng.unitRandom(), -spawn_r + 2 * spawn_r * rng.unitRandom(), PlayerPhysics::getEyeHeight());

	this->server_hostname = parse_res.hostname;
	this->server_worldname = parse_res.worldname;

	if(lua_script_ui) // lua_script_ui is created in afterGLInitInitialise(), after the initial connectToServer() call, and loads the hidden lists then.
		lua_script_ui->loadHiddenLists(server_hostname);

	if(parse_res.parsed_parcel_uid)
		this->url_parcel_uid = parse_res.parcel_uid;
	else
		this->url_parcel_uid = -1;

	if(parse_res.parsed_x)
		spawn_pos.x = parse_res.x;
	if(parse_res.parsed_y)
		spawn_pos.y = parse_res.y;
	if(parse_res.parsed_z)
		spawn_pos.z = parse_res.z;

	// If we have explicit coordinates in the URL, use those, otherwise use the world settings spawn pos.
	this->go_to_world_spawn_pos = !parse_res.parsed_x && !parse_res.parsed_y && !parse_res.parsed_z;

	//-------------------------------- Do disconnect process --------------------------------
	disconnectFromServerAndClearAllObjects();
	//-------------------------------- End disconnect process --------------------------------


	//-------------------------------- Do connect process --------------------------------

	// Move player position back to near origin.
	this->cam_controller.setAngles(Vec3d(/*heading=*/::degreeToRad(parse_res.heading), /*pitch=*/Maths::pi_2<double>(), /*roll=*/0));
	this->cam_controller.setFirstAndThirdPersonPositions(spawn_pos);

	if(parse_res.parsed_sun_vert_angle || parse_res.parsed_sun_azimuth_angle)
	{
		const float theta = myClamp(::degreeToRad((float)parse_res.sun_vert_angle), 0.01f, Maths::pi<float>() - 0.01f);
		const float phi   = ::degreeToRad((float)parse_res.sun_azimuth_angle);
		const Vec4f sundir = GeometrySampling::dirForSphericalCoords(phi, theta);
		opengl_engine->setSunDir(sundir);
	}

	world_state = new WorldState();

	TracyMessageL("Creating ClientThread");

#if !defined(EMSCRIPTEN)
	// Previous connections have stopped. Reset verification so the localhost exception cannot carry over to another server.
	tls_config_verify(client_tls_config);
	if(server_hostname == "localhost")
	{
		tls_config_insecure_noverifycert(client_tls_config);
		tls_config_insecure_noverifyname(client_tls_config);
	}
#endif

	client_thread = new ClientThread(&msg_queue, server_hostname, server_port, server_worldname, this->client_tls_config, this->world_ob_pool_allocator, this->world_state);
	client_thread_manager.addThread(client_thread);


	checkCreateResourceDownloadThreads();


	if(physics_world.isNull())
	{
		physics_world = new PhysicsWorld(high_priority_task_manager, &this->stack_allocator, low_memory_mode);
		physics_world->event_listener = this;
		player_physics.init(*physics_world, spawn_pos);
	}
	else
	{
		this->player_physics.setEyePosition(spawn_pos);
	}

	// When the player spawns, gravity will be turned off, so they don't e.g. fall through buildings before they have been loaded.
	// Turn it on as soon as the player tries to move.
	this->player_physics.setGravityEnabled(false);

	this->sent_perform_gesture_without_stop_gesture = false;

#if EMSCRIPTEN
	// For Emscripten, since this data is loaded from the webserver, now we know the server hostname, start loading these textures asynchronously.
	this->async_texture_loader = new AsyncTextureLoader(this->server_hostname, /*url_path_prefix=*/"/webclient/data", opengl_engine.ptr());
	opengl_engine->startAsyncLoadingData(this->async_texture_loader.ptr());
#endif

	minimap = nullptr;
	builder_ai_ui = nullptr;
	checkCreateManagersAndMinimapAndBuilderAIUI();

	// Try and log in automatically if we have saved credentials for this domain, and auto_login is true.
	// Do this before sending QueryObjectsInAABB, since the server handles messages from a client in order, and the reply to QueryObjectsInAABB
	// (all the initial objects) can take a long time to send.  This way we get the LoggedInMessage (with our avatar settings) back before the objects,
	// and can start loading our avatar early.  The message is buffered by the ClientThread and sent once it has connected.
	{
		const std::string username = getAutoLoginUsername(server_hostname);
		if(!username.empty())
		{
			const std::string password = ui_interface->getDecryptedPasswordForDomain(server_hostname);

			// Make LogInMessage packet and enqueue to send
			MessageUtils::initPacket(scratch_packet, Protocol::LogInMessage);
			scratch_packet.writeStringLengthFirst(username);
			scratch_packet.writeStringLengthFirst(password);

			enqueueMessageToSend(*this->client_thread, scratch_packet);
		}
	}

	// Note that getFirstPersonPosition() is used for consistency with proximity_loader.updateCamPos() calls, where getFirstPersonPosition() is used also.
	const js::AABBox initial_aabb = proximity_loader.setCameraPosForNewConnection(this->cam_controller.getFirstPersonPosition().toVec4fPoint());

	// Send QueryObjectsInAABB for initial volume around camera to server
	{
		// Make QueryObjectsInAABB packet and enqueue to send
		MessageUtils::initPacket(scratch_packet, Protocol::QueryObjectsInAABB);
		writeToStream<double>(this->cam_controller.getPosition(), scratch_packet); // Send camera position
		scratch_packet.writeFloat((float)initial_aabb.min_[0]);
		scratch_packet.writeFloat((float)initial_aabb.min_[1]);
		scratch_packet.writeFloat((float)initial_aabb.min_[2]);
		scratch_packet.writeFloat((float)initial_aabb.max_[0]);
		scratch_packet.writeFloat((float)initial_aabb.max_[1]);
		scratch_packet.writeFloat((float)initial_aabb.max_[2]);

		enqueueMessageToSend(*this->client_thread, scratch_packet);
	}


	this->connection_state = ServerConnectionState_Connecting;
	this->received_world_settings_since_connect_or_world_change = false;
	this->world_settings_locally_dirty = false;
}


std::string GUIClient::getAutoLoginUsername(const std::string& hostname)
{
	if(settings->getBoolValue("LoginDialog/auto_login", /*default=*/true))
		return ui_interface->getUsernameForDomain(hostname); // Will be empty if we don't have saved credentials for this domain.
	else
		return std::string();
}


void GUIClient::createOurAvatarLocally(const Avatar& avatar_state, WorldStateLock& lock)
{
	assert(this->world_state->avatars.count(this->client_avatar_uid) == 0);

	AvatarRef avatar = new Avatar();
	avatar->uid = this->client_avatar_uid;
	avatar->our_avatar = true;
	avatar->copyNetworkStateFrom(avatar_state);
	avatar->state = Avatar::State_JustCreated;
	avatar->other_dirty = true;
	avatar->generatePseudoRandomNameColour();
	avatar->setTransformAndHistory(avatar_state.pos, avatar_state.rotation);
	this->world_state->avatars.insert(std::make_pair(avatar->uid, avatar));

	msg_queue.enqueue(new AvatarCreatedMessage(avatar->uid)); // Show the 'joined' message now, rather than when the server sends back AvatarCreated.
}


void GUIClient::changeToDifferentWorld(const URLParseResults& parse_res)
{
	ZoneScoped; // Tracy profiler

	this->last_url_parse_results = parse_res;

	// By default, randomly vary the spawn position a bit so players don't spawn inside other players.
	const double spawn_r = 4.0;
	Vec3d spawn_pos = Vec3d(-spawn_r + 2 * spawn_r * rng.unitRandom(), -spawn_r + 2 * spawn_r * rng.unitRandom(), PlayerPhysics::getEyeHeight());

	//this->server_hostname = parse_res.hostname;
	this->server_worldname = parse_res.worldname;

	if(parse_res.parsed_parcel_uid)
		this->url_parcel_uid = parse_res.parcel_uid;
	else
		this->url_parcel_uid = -1;

	if(parse_res.parsed_x)
		spawn_pos.x = parse_res.x;
	if(parse_res.parsed_y)
		spawn_pos.y = parse_res.y;
	if(parse_res.parsed_z)
		spawn_pos.z = parse_res.z;


	clearAllObjects();


	// Send AvatarDestroyed message to remove avatar in the current world
	if(this->client_avatar_uid.valid())
	{
		MessageUtils::initPacket(scratch_packet, Protocol::AvatarDestroyed);
		writeToStream(this->client_avatar_uid, scratch_packet);
		enqueueMessageToSend(*this->client_thread, scratch_packet);
	}


	// Send ChangeToDifferentWorld message to server
	{
		MessageUtils::initPacket(scratch_packet, Protocol::ChangeToDifferentWorld);
		scratch_packet.writeStringLengthFirst(this->server_worldname);
		enqueueMessageToSend(*this->client_thread, scratch_packet);
	}


	// Move player position back to near origin or the position in the URL.
	this->cam_controller.setAngles(Vec3d(/*heading=*/::degreeToRad(parse_res.heading), /*pitch=*/Maths::pi_2<double>(), /*roll=*/0));
	this->cam_controller.setFirstAndThirdPersonPositions(spawn_pos);

	if(parse_res.parsed_sun_vert_angle || parse_res.parsed_sun_azimuth_angle)
	{
		const float theta = myClamp(::degreeToRad((float)parse_res.sun_vert_angle), 0.01f, Maths::pi<float>() - 0.01f);
		const float phi   = ::degreeToRad((float)parse_res.sun_azimuth_angle);
		const Vec4f sundir = GeometrySampling::dirForSphericalCoords(phi, theta);
		opengl_engine->setSunDir(sundir);
	}


	if(physics_world.isNull())
	{
		physics_world = new PhysicsWorld(high_priority_task_manager, &this->stack_allocator, low_memory_mode);
		physics_world->event_listener = this;
		player_physics.init(*physics_world, spawn_pos);
	}
	else
	{
		this->player_physics.setEyePosition(spawn_pos);
	}

	// When the player spawns, gravity will be turned off, so they don't e.g. fall through buildings before they have been loaded.
	// Turn it on as soon as the player tries to move.
	this->player_physics.setGravityEnabled(false);

	this->sent_perform_gesture_without_stop_gesture = false;


	minimap = nullptr;
	builder_ai_ui = nullptr;
	checkCreateManagersAndMinimapAndBuilderAIUI();


	// Send CreateAvatar packet for this client's avatar
	{
		const Vec3d cam_angles = this->cam_controller.getAvatarAngles();

		Avatar avatar;
		avatar.uid = this->client_avatar_uid;
		avatar.pos = Vec3d(this->cam_controller.getFirstPersonPosition());
		avatar.rotation = Vec3f(0, (float)cam_angles.y, (float)cam_angles.x);
		avatar.avatar_settings = this->logged_in_avatar_settings;
		avatar.name = this->logged_in_user_name;
		avatar.equipped_gear = this->logged_in_equipped_gear;

		MessageUtils::initPacket(scratch_packet, Protocol::CreateAvatar);
		writeAvatarToNetworkStream(avatar, scratch_packet);
		enqueueMessageToSend(*this->client_thread, scratch_packet);
	}


	// Note that getFirstPersonPosition() is used for consistency with proximity_loader.updateCamPos() calls, where getFirstPersonPosition() is used also.
	const js::AABBox initial_aabb = proximity_loader.setCameraPosForNewConnection(this->cam_controller.getFirstPersonPosition().toVec4fPoint());

	// Send QueryObjectsInAABB for initial volume around camera to server
	{
		// Make QueryObjectsInAABB packet and enqueue to send
		MessageUtils::initPacket(scratch_packet, Protocol::QueryObjectsInAABB);
		writeToStream<double>(this->cam_controller.getPosition(), scratch_packet); // Send camera position
		scratch_packet.writeFloat((float)initial_aabb.min_[0]);
		scratch_packet.writeFloat((float)initial_aabb.min_[1]);
		scratch_packet.writeFloat((float)initial_aabb.min_[2]);
		scratch_packet.writeFloat((float)initial_aabb.max_[0]);
		scratch_packet.writeFloat((float)initial_aabb.max_[1]);
		scratch_packet.writeFloat((float)initial_aabb.max_[2]);

		enqueueMessageToSend(*this->client_thread, scratch_packet);
	}

	this->received_world_settings_since_connect_or_world_change = false;
	this->world_settings_locally_dirty = false;


	audio_engine.playOneShotSound(resources_dir_path + "/sounds/462089__newagesoup__ethereal-woosh_normalised_mono.mp3", 
		(this->cam_controller.getFirstPersonPosition() + Vec3d(0, 0, -1)).toVec4fPoint());
}


void GUIClient::checkCreateResourceDownloadThreads()
{
	if(resource_manager.nonNull())
	{
#if defined(EMSCRIPTEN)
		emscripten_resource_downloader.init(&msg_queue, resource_manager, server_hostname, server_port, &this->num_non_net_resources_downloading, &this->download_queue, this);
#else
		
		if(resource_download_thread_manager.getNumThreads() == 0)
		{
			for(int z=0; z<4; ++z)
				resource_download_thread_manager.addThread(new DownloadResourcesThread(&msg_queue, resource_manager, server_hostname, server_port, &this->num_non_net_resources_downloading, this->client_tls_config,
					&this->download_queue));

			for(int i=0; i<4; ++i)
				net_resource_download_thread_manager.addThread(new NetDownloadResourcesThread(&msg_queue, resource_manager, &num_net_resources_downloading));
		}
#endif // end if !defined(EMSCRIPTEN)
	}
}


// These objects are created once we are connecting to a server, but they also require the OpenGL engine to be initialised.
void GUIClient::checkCreateManagersAndMinimapAndBuilderAIUI()
{
	if(opengl_engine && async_texture_loader && gl_ui)
	{
		if(!terrain_decal_manager)
			terrain_decal_manager = new TerrainDecalManager(this->base_dir_path, async_texture_loader.ptr(), opengl_engine.ptr());
		
		if(!particle_manager)
			particle_manager = new ParticleManager(this->base_dir_path, async_texture_loader.ptr(), opengl_engine.ptr(), physics_world.ptr(), terrain_decal_manager.ptr());

		if(!snow_track_map)
			snow_track_map = new SnowTrackMap(opengl_engine.ptr());

		if(!minimap)
			minimap = new MiniMap(opengl_engine, /*gui_client_=*/this, gl_ui);

		if(!builder_ai_ui)
		{
			builder_ai_ui = new BuilderAIUI(/*gui_client_=*/this, gl_ui);
			if(false) // Testing:
			{
				builder_ai_ui->on_send_message = [this](const std::string& text)
				{
					this->builder_ai_ui->appendAssistantTextDelta("Hello\nWhat's up?");
					this->builder_ai_ui->turnComplete();
				};
				builder_ai_ui->on_cancel       = [this]() { this->cancelBuilderAI(); };
			}
			else
			{
				builder_ai_ui->on_send_message = [this](const std::string& text) { this->sendBuilderAIMessage(text); };
				builder_ai_ui->on_cancel       = [this]() { this->cancelBuilderAI(); };
			}
		}
	}
}


Vec4f GUIClient::getDirForPixelTrace(int pixel_pos_x, int pixel_pos_y) const
{
	return opengl_engine->pixelToRayDirWS(Vec2f((float) pixel_pos_x, (float)pixel_pos_y));
}


bool GUIClient::getPixelForPoint(const Vec4f& point_ws, Vec2f& pixel_coords_out) const // Returns true if point is visible from camera.
{
	return opengl_engine->worldSpacePosToPixel(point_ws, pixel_coords_out);
}


/*
Returns OpenGL UI coords on GL widget, for a world space point.   See GLUI.h for a description of the GL UI coordinate space.
Let r_x = (cam_to_point, forw) / (cam_to_point, right)

From similar triangles,
r_x = s_x / lens_sensor_dist, where s_x is distance left on sensor.
so s_x = r_x lens_sensor_dist

Let normalised coord left on sensor  n_x = s_x / (sensor_width/2)

so n_x = (r_x lens_sensor_dist) / (sensor_width/2) = 2 r_x lens_sensor_dist / sensor_width
*/
bool GUIClient::getGLUICoordsForPoint(const Vec4f& point_ws, Vec2f& coords_out) const// Returns true if point is visible from camera.
{
	const Vec4f forwards = cam_controller.getForwardsVec().toVec4fVector();
	const Vec4f right    = cam_controller.getRightVec().toVec4fVector();
	const Vec4f up       = cam_controller.getUpVec().toVec4fVector();

	const float sensor_width     = opengl_engine->getCurrentScene()->use_sensor_width;
	const float lens_sensor_dist = opengl_engine->getCurrentScene()->lens_sensor_dist;

	const Vec4f cam_to_point = point_ws - this->cam_controller.getPosition().toVec4fPoint();
	if(dot(cam_to_point, forwards) < 0.001)
		return false; // point behind camera.

	const float r_x = dot(cam_to_point, right) / dot(cam_to_point, forwards);
	const float r_y = dot(cam_to_point, up)    / dot(cam_to_point, forwards);

	const float n_x = 2.f * (lens_sensor_dist * r_x) / sensor_width;
	const float n_y = 2.f * (lens_sensor_dist * r_y) / sensor_width;

	coords_out = Vec2f(n_x, n_y);
	return true;
}


// Delegate that connects TransformGizmo events to GUIClient's object editing.
struct GUIClientGizmoDelegate : public GizmoDelegateInterface
{
	GUIClientGizmoDelegate(GUIClient* c) : client(c) {}

	// desired_new_ob_pos is the desired new position of the gizmo, which is at the selection pivot.
	void onTranslationDrag(const Vec4f& total_translation, const Vec4f& desired_new_ob_pos) override
	{
		if(client->selected_obs.nonEmpty())
			client->tryToMoveSelectedObjects(desired_new_ob_pos - client->getSelectionPivotWS());
	}

	void onRotationDrag(const Vec4f& axis, float total_angle_change, float delta_angle) override
	{
		client->rotateSelectedObjects(axis, delta_angle);
	}

	// Record the whole drag, of all the selected objects, as a single undo step.
	void onGrabStart(bool /*is_rotation*/) override
	{
		client->ui_interface->setCamRotationOnMouseDragEnabled(false);
		client->undo_buffer.startWorldObjectsEdit(client->selected_obs);
	}

	void onGrabEnd() override
	{
		client->undo_buffer.finishWorldObjectsEdit(client->selected_obs);
	}

	GUIClient* client;
};


void GUIClient::mousePressed(MouseEvent& e)
{
	// conPrint("GUIClient::mousePressed");

	if(gl_ui.nonNull())
	{
		gl_ui->handleMousePress(e);
		if(e.accepted)
		{
			ui_interface->setCamRotationOnMouseDragEnabled(false); // If the user clicked on a UI widget, we don't want click+mouse dragging to move the camera.
			return;
		}
	}

	// If painting terrain masks, and the user CTRL or ALT-clicked on the terrain, start a brush stroke instead of rotating the camera.
	// CTRL+left click paints additively, ALT+left click paints subtractively.
	const bool ctrl_down = BitUtils::isBitSet(e.modifiers, (uint32)Modifiers::Ctrl);
	const bool alt_down  = BitUtils::isBitSet(e.modifiers, (uint32)Modifiers::Alt);
	if(terrain_mask_painting_enabled && (ctrl_down || alt_down) && (e.button == MouseButton::Left))
	{
		terrain_mask_brush.target_value = ctrl_down ? 1.f : 0.f;

		TerrainEditor* editor = getOrCreateTerrainEditor();
		if(editor && editor->updateCursor(cam_controller.getPosition().toVec4fPoint(), getDirForPixelTrace(e.cursor_pos.x, e.cursor_pos.y), terrain_mask_brush, /*paint_mode_active=*/true))
		{
			editor->startStroke(terrain_mask_brush);
			ui_interface->setCamRotationOnMouseDragEnabled(false);
			e.accepted = true;
			return;
		}
	}

	ui_interface->setCamRotationOnMouseDragEnabled(true);

	// Trace through scene to see if we are clicking on a web-view.  Send mousePressed events to the web view if so.
	if(this->physics_world.nonNull())
	{
		// Trace ray through scene
		const Vec4f origin = this->cam_controller.getPosition().toVec4fPoint();
		const Vec4f dir = getDirForPixelTrace(e.cursor_pos.x, e.cursor_pos.y);

		RayTraceResult results;
		this->physics_world->traceRay(origin, dir, /*max_t=*/1.0e5f, /*ignore body id=*/JPH::BodyID(), results);

		if(results.hit_object && results.hit_object->userdata && results.hit_object->userdata_type == 0)
		{
			WorldObject* ob = static_cast<WorldObject*>(results.hit_object->userdata);

			const Vec4f hitpos_ws = origin + dir * results.hit_t;
			const Vec4f hitpos_os = results.hit_object->getWorldToObMatrix() * hitpos_ws;

			const Vec2f uvs = (hitpos_os[1] < 0.5f) ? // if y coordinate is closer to y=0 than y=1:
				Vec2f(hitpos_os[0],     hitpos_os[2]) : // y=0 face:
				Vec2f(1 - hitpos_os[0], hitpos_os[2]); // y=1 face:

			if(ob->web_view_data.nonNull()) // If this is a web-view object:
			{
				ob->web_view_data->mousePressed(&e, uvs);
			}
			else if(ob->browser_vid_player.nonNull()) // If this is a video object:
			{
				ob->browser_vid_player->mousePressed(&e, uvs);
			}
		}
	}

	// NOTE: don't require a non-null opengl_engine_ob - splat objects don't have one, but their transform gizmo still needs
	// to respond to being grabbed.
	if(selected_obs.nonEmpty())
	{
		// Don't try and grab an axis etc.. when we are clicking on a voxel group to add/remove voxels.
		//bool mouse_trace_hit_selected_ob = false;
		//if(areEditingVoxels())
		//{
		//	RayTraceResult results;
		//	this->physics_world->traceRay(cam_controller.getPosition().toVec4fPoint(), getDirForPixelTrace(e->pos().x(), e->pos().y()), /*max_t=*/1.0e10f, results);
		//	
		//	mouse_trace_hit_selected_ob = results.hit_object && results.hit_object->userdata && results.hit_object->userdata_type == 0 && // If we hit an object,
		//		static_cast<WorldObject*>(results.hit_object->userdata) == this->selected_ob.ptr(); // and it was the selected ob
		//}

		//if(!mouse_trace_hit_selected_ob)
		if(transform_gizmo) // The axis arrows and rotation arcs only exist if we can modify all the selected objects, see selectionChanged().
		{
			GUIClientGizmoDelegate delegate(this);
			transform_gizmo->mousePressed(Vec2f((float)e.cursor_pos.x, (float)e.cursor_pos.y), getSelectionPivotWS(), &delegate);
		}
	}

	if(selectedObjectIsVoxelOb())
	{
		const Vec4f origin = this->cam_controller.getPosition().toVec4fPoint();
		const Vec4f dir = getDirForPixelTrace(e.cursor_pos.x, e.cursor_pos.y);
		RayTraceResult results;
		this->physics_world->traceRay(origin, dir, /*max_t=*/1.0e5f, /*ignore body id=*/JPH::BodyID(), results);
		if(results.hit_object)
		{
			const Vec4f hitpos_ws = origin + dir*results.hit_t;

			Vec2f pixel_coords;
			/*const bool visible = */getPixelForPoint(hitpos_ws, pixel_coords);

			WorldObjectRef selected_ob = getSingleSelectedOb();

			// Only edit voxels when clicking on the selected voxel object itself, not when ctrl/alt-clicking another object nearby.
			const bool hit_selected_ob = results.hit_object->userdata && (results.hit_object->userdata_type == 0) && (static_cast<WorldObject*>(results.hit_object->userdata) == selected_ob.ptr());

			if(selected_ob.nonNull() && hit_selected_ob)
			{
				selected_ob->decompressVoxels(); // Make sure voxels are decompressed for this object.

				if(BitUtils::isBitSet(e.modifiers, (uint32)Modifiers::Ctrl) || BitUtils::isBitSet(e.modifiers, (uint32)Modifiers::Alt)) // If user is trying to edit voxels:
				{
					const bool have_edit_permissions = objectModificationAllowedWithMsg(*selected_ob, "edit");
					if(have_edit_permissions)
					{
						const float current_voxel_w = 1;

						const Matrix4f world_to_ob = worldToObMatrix(*selected_ob);

						bool voxels_changed = false;

						if(BitUtils::isBitSet(e.modifiers, (uint32)Modifiers::Ctrl))
						{
							const Vec4f point_off_surface = hitpos_ws + results.hit_normal_ws * (current_voxel_w * 1.0e-3f);

							// Don't allow voxel creation if it is too far from existing voxels.
							// This is to prevent misclicks where the mouse pointer is just off an existing object, which may sometimes create a voxel very far away (after the ray intersects the ground plane for example)
							const float dist_from_aabb = selected_ob->opengl_engine_ob.nonNull() ? selected_ob->opengl_engine_ob->aabb_ws.distanceToPoint(point_off_surface) : 0.f;
							if(dist_from_aabb < 2.f)
							{
								undo_buffer.startWorldObjectEdit(*selected_ob);

								const Vec4f point_os = world_to_ob * point_off_surface;
								const Vec4f point_os_voxel_space = point_os / current_voxel_w;
								Vec3<int> voxel_indices((int)floor(point_os_voxel_space[0]), (int)floor(point_os_voxel_space[1]), (int)floor(point_os_voxel_space[2]));

								// Add the voxel!
								selected_ob->getDecompressedVoxels().push_back(Voxel());
								selected_ob->getDecompressedVoxels().back().pos = voxel_indices;
								selected_ob->getDecompressedVoxels().back().mat_index = ui_interface->getSelectedMatIndex();

								voxels_changed = true;

								undo_buffer.finishWorldObjectEdit(*selected_ob);
							}
							else
							{
								showErrorNotification("Can't create voxel that far away from rest of voxels.");
							}
						}
						if(BitUtils::isBitSet(e.modifiers, (uint32)Modifiers::Alt))
						{
							if(selected_ob->getDecompressedVoxels().size() > 1)
							{
								undo_buffer.startWorldObjectEdit(*selected_ob);

								const Vec4f point_under_surface = hitpos_ws - results.hit_normal_ws * (current_voxel_w * 1.0e-3f);

								const Vec4f point_os = world_to_ob * point_under_surface;
								const Vec4f point_os_voxel_space = point_os / current_voxel_w;
								Vec3<int> voxel_indices((int)floor(point_os_voxel_space[0]), (int)floor(point_os_voxel_space[1]), (int)floor(point_os_voxel_space[2]));

								// Remove the voxel, if present
								for(size_t z=0; z<selected_ob->getDecompressedVoxels().size(); ++z)
								{
									if(selected_ob->getDecompressedVoxels()[z].pos == voxel_indices)
										selected_ob->getDecompressedVoxels().erase(selected_ob->getDecompressedVoxels().begin() + z);
								}

								voxels_changed = true;

								undo_buffer.finishWorldObjectEdit(*selected_ob);
							}
							else
							{
								showErrorNotification("Can't delete last voxel in voxel group.  Delete entire voxel object ('delete' key) to remove it.");
							}
						}

						if(voxels_changed)
						{
							updateObjectModelForChangedDecompressedVoxels(selected_ob);
						}
					}
				}
			}
		}
	}

	// If we didn't grab any control, we will be in camera-rotate mode, so hide the mouse cursor.
	if(!(transform_gizmo && transform_gizmo->isGrabbed()))
	{
		ui_interface->hideCursor();
	}
}


void GUIClient::mouseReleased(MouseEvent& e)
{
	if(terrain_editor && terrain_editor->isStrokeActive())
	{
		terrain_editor->finishStroke();
		e.accepted = true;
		return;
	}

	if(gl_ui.nonNull())
	{
		gl_ui->handleMouseRelease(e);
		if(e.accepted)
			return;
	}

	// If we were dragging an object along a movement axis/arc, finish the undo edit.
	if(transform_gizmo)
	{
		GUIClientGizmoDelegate delegate(this);
		transform_gizmo->mouseReleased(&delegate);
	}

	// Trace through scene to see if we are clicking on a web-view.  Send mouseReleased events to the web view if so.
	if(this->physics_world.nonNull())
	{
		// Trace ray through scene
		const Vec4f origin = this->cam_controller.getPosition().toVec4fPoint();
		const Vec4f dir = getDirForPixelTrace(e.cursor_pos.x, e.cursor_pos.y);

		RayTraceResult results;
		this->physics_world->traceRay(origin, dir, /*max_t=*/1.0e5f, /*ignore body id=*/JPH::BodyID(), results);

		if(results.hit_object && results.hit_object->userdata && results.hit_object->userdata_type == 0)
		{
			WorldObject* ob = static_cast<WorldObject*>(results.hit_object->userdata);

			const Vec4f hitpos_ws = origin + dir * results.hit_t;
			const Vec4f hitpos_os = results.hit_object->getWorldToObMatrix() * hitpos_ws;

			const Vec2f uvs = (hitpos_os[1] < 0.5f) ? // if y coordinate is closer to y=0 than y=1:
				Vec2f(hitpos_os[0],     hitpos_os[2]) : // y=0 face:
				Vec2f(1 - hitpos_os[0], hitpos_os[2]); // y=1 face:

			if(ob->web_view_data.nonNull()) // If this is a web-view object:
			{
				ob->web_view_data->mouseReleased(&e, uvs);
			}
			else if(ob->browser_vid_player.nonNull()) // If this is a video object:
			{
				ob->browser_vid_player->mouseReleased(&e, uvs);
			}
		}
	}
}


void GUIClient::mouseDoubleClicked(MouseEvent& mouse_event)
{
	if(gl_ui.nonNull())
	{
		gl_ui->handleMouseDoubleClick(mouse_event);
		if(mouse_event.accepted)
			return;
	}

	doObjectSelectionTraceForMouseEvent(mouse_event);
}


void GUIClient::updateObjectModelForChangedDecompressedVoxels(WorldObjectRef& ob)
{
	Lock lock(this->world_state->mutex);

	ob->compressVoxels();

	ob->last_modified_time = TimeStamp::currentTime(); // Gets set on server as well, this is just for updating the local display.

	// Clear lightmap URL, since the lightmap will be invalid now the voxels (and hence the UV map) will have changed.
	ob->lightmap_url = "";

	// Remove any existing OpenGL and physics model
	if(ob->opengl_engine_ob)
	{
		removeAnimatedTextureUse(*ob->opengl_engine_ob, *animated_texture_manager);
		opengl_engine->removeObject(ob->opengl_engine_ob);
		ob->opengl_engine_ob = nullptr;
	}

	if(ob->opengl_light.nonNull())
		opengl_engine->removeLight(ob->opengl_light);

	destroyVehiclePhysicsControllingObject(ob.ptr()); // Destroy any vehicle controller controlling this object, as vehicle controllers have pointers to physics bodies.

	checkRemoveObAndSetRefToNull(physics_world, ob->physics_object);

	// Update in Indigo view
	//ui->indigoView->objectRemoved(*ob);

	if(!ob->getDecompressedVoxels().empty())
	{
		const Matrix4f ob_to_world = obToWorldMatrix(*ob);

		const int ob_lod_level = getObjectLODLevel(*ob, cam_controller.getPosition());

		js::Vector<bool, 16> mat_transparent(ob->materials.size());
		for(size_t i=0; i<ob->materials.size(); ++i)
			mat_transparent[i] = ob->materials[i]->opacity.val < 1.f;

		const PhysicsObject::ShapeType shape_type = getShapeTypeWantedForOb(*ob);

		// Add updated model!
		PhysicsShape physics_shape;
		const int subsample_factor = 1;
		Reference<OpenGLMeshRenderData> gl_meshdata = ModelLoading::makeModelForVoxelGroup(ob->getDecompressedVoxelGroup(), subsample_factor, ob_to_world,
			opengl_engine->vert_buf_allocator.ptr(), /*do_opengl_stuff=*/true, /*need_lightmap_uvs=*/false, mat_transparent, shape_type,
			worker_allocator.ptr(),
			physics_shape);

		GLObjectRef gl_ob = opengl_engine->allocateObject();
		gl_ob->ob_to_world_matrix = ob_to_world;
		gl_ob->mesh_data = gl_meshdata;

		glare::ArenaFrame frame(arena_allocator);

		gl_ob->materials.resize(ob->materials.size());
		for(uint32 i=0; i<ob->materials.size(); ++i)
		{
			ModelLoading::setGLMaterialFromWorldMaterial(*ob->materials[i], ob_lod_level, ob->lightmap_url, /*tex_format_prefs=*/this->tex_format_prefs, *this->resource_manager, &arena_allocator, gl_ob->materials[i]);
			gl_ob->materials[i].gen_planar_uvs = true;
			gl_ob->materials[i].draw_planar_uv_grid = true;
		}

		Reference<PhysicsObject> physics_ob = new PhysicsObject(/*collidable=*/ob->isCollidable());

		PhysicsShape use_shape = physics_shape;
		if(ob->centre_of_mass_offset_os != Vec3f(0.f))
			use_shape = PhysicsWorld::createCOMOffsetShapeForShape(use_shape, ob->centre_of_mass_offset_os.toVec4fVector());

		physics_ob->shape = use_shape;
		physics_ob->pos = ob->pos.toVec4fPoint();
		physics_ob->rot = Quatf::fromAxisAndAngle(normalise(ob->axis), ob->angle);
		physics_ob->scale = useScaleForWorldOb(ob->scale);

		ob->opengl_engine_ob = gl_ob;
		updateDrawSnowForObject(*ob);
		opengl_engine->addObject(gl_ob);
		assignLoadedOpenGLTexturesToMats(ob.ptr());

		// Update in Indigo view
		//ui->indigoView->objectAdded(*ob, *this->resource_manager);

		opengl_engine->selectObject(gl_ob);

		physics_ob->is_sensor = ob->isSensor();

		assert(ob->physics_object.isNull());
		ob->physics_object = physics_ob;
		physics_ob->userdata = (void*)(ob.ptr());
		physics_ob->userdata_type = 0;
		physics_ob->ob_uid = ob->uid;
		physics_ob->motion_type = ob->isDynamic() ? PhysicsObject::MotionType_dynamic : ((!ob->script.empty()) ? PhysicsObject::MotionType_kinematic : PhysicsObject::MotionType_static);

		physics_world->addObject(physics_ob);

		ob->setAABBOS(gl_meshdata->aabb_os);
	}

	// Mark as from-local-dirty to send an object updated message to the server
	ob->from_local_dirty |= WorldObject::OTHER_DIRTY;
	this->world_state->dirty_from_local_objects.insert(ob);
}


void GUIClient::pickUpSelectedObjects()
{
	if(selected_obs.nonEmpty())
	{
		const bool have_edit_permissions = allSelectedObjectsModifiable("move");
		if(have_edit_permissions)
		{
			// Get selection_vec_cs
			const Vec4f origin = this->cam_controller.getPosition().toVec4fPoint();
			const Vec4f forwards = cam_controller.getForwardsVec().toVec4fVector();
			const Vec4f right = cam_controller.getRightVec().toVec4fVector();
			const Vec4f up = cam_controller.getUpVec().toVec4fVector();

			const Vec4f selection_vec_ws = selection_point_ws - origin;
			this->selection_vec_cs = Vec4f(dot(selection_vec_ws, right), dot(selection_vec_ws, forwards), dot(selection_vec_ws, up), 0.f);

			opengl_engine->setSelectionOutlineColour(PICKED_UP_OUTLINE_COLOUR);

			// Send UserSelectedObject messages to server
			for(auto it = selected_obs.begin(); it != selected_obs.end(); ++it)
			{
				MessageUtils::initPacket(scratch_packet, Protocol::UserSelectedObject);
				writeToStream((*it)->uid, scratch_packet);
				enqueueMessageToSend(*this->client_thread, scratch_packet);
			}

			showInfoNotification((selected_obs.size() == 1) ? "Picked up object." : "Picked up objects.");

			ui_interface->objectEditorObjectPickedUp();

			selected_ob_picked_up = true;

			undo_buffer.startWorldObjectsEdit(selected_obs);

			// Play pick up sound, in the direction of the selection point
			const Vec4f to_pickup_point = normalise(selection_point_ws - origin);
			audio_engine.playOneShotSound(resources_dir_path + "/sounds/select_mono.wav", origin + to_pickup_point * 0.4f);
		}
	}
}


void GUIClient::dropSelectedObjects()
{
	if(selected_obs.nonEmpty() && selected_ob_picked_up)
	{
		// Send UserDeselectedObject messages to server
		if(client_thread.nonNull())
		{
			for(auto it = selected_obs.begin(); it != selected_obs.end(); ++it)
			{
				MessageUtils::initPacket(scratch_packet, Protocol::UserDeselectedObject);
				writeToStream((*it)->uid, scratch_packet);
				enqueueMessageToSend(*this->client_thread, scratch_packet);
			}
		}

		opengl_engine->setSelectionOutlineColour(DEFAULT_OUTLINE_COLOUR);

		showInfoNotification((selected_obs.size() == 1) ? "Dropped object." : "Dropped objects.");

		ui_interface->objectEditorObjectDropped();

		selected_ob_picked_up = false;

		undo_buffer.finishWorldObjectsEdit(selected_obs);

		// Play drop item sound, in the direction of the selection point.
		const Vec4f campos = this->cam_controller.getPosition().toVec4fPoint();
		const Vec4f to_pickup_point = normalise(selection_point_ws - campos);

		audio_engine.playOneShotSound(base_dir_path + "/resources/sounds/deselect_mono.wav", campos + to_pickup_point * 0.4f);
	}
}


void GUIClient::doObjectSelectionTraceForMouseEvent(MouseEvent& e)
{
	// Trace ray through scene, select object (if any) that is clicked on.
	const Vec4f origin = this->cam_controller.getPosition().toVec4fPoint();
	const Vec4f dir = getDirForPixelTrace(e.cursor_pos.x, e.cursor_pos.y);

	RayTraceResult results;
	this->physics_world->traceRay(origin, dir, /*max_t=*/1.0e5f, /*ignore body id=*/JPH::BodyID(), results);

	const bool shift_down = BitUtils::isBitSet(e.modifiers, (uint32)Modifiers::Shift);

	if(results.hit_object)
	{
		// Debugging: Add an object at the hit point
		//this->glWidget->addObject(glWidget->opengl_engine->makeAABBObject(this->selection_point_ws - Vec4f(0.03f, 0.03f, 0.03f, 0.f), this->selection_point_ws + Vec4f(0.03f, 0.03f, 0.03f, 0.f), Colour4f(0.6f, 0.6f, 0.2f, 1.f)));

		const bool hit_world_ob = results.hit_object->userdata && (results.hit_object->userdata_type == 0);

		if(this->selected_parcel.nonNull())
			deselectParcel();

		if(hit_world_ob && shift_down) // If the user shift+double-clicked on an object, add it to or remove it from the selection:
		{
			toggleObjectSelected(static_cast<WorldObject*>(results.hit_object->userdata), results.hit_mat_index);
		}
		else if(hit_world_ob) // Else if we hit an object:
		{
			selectObject(static_cast<WorldObject*>(results.hit_object->userdata), results.hit_mat_index);
		}
		else if(results.hit_object->userdata && results.hit_object->userdata_type == 1) // Else if we hit a parcel:
		{
			deselectAllObjects();

			this->selected_parcel = static_cast<Parcel*>(results.hit_object->userdata);

			opengl_engine->selectObject(selected_parcel->opengl_engine_ob);
			opengl_engine->setSelectionOutlineColour(PARCEL_OUTLINE_COLOUR);

			// Show parcel editor, hide object editor.
			ui_interface->setParcelEditorForParcel(*selected_parcel);
			ui_interface->setParcelEditorEnabled(true);
			ui_interface->showParcelEditor();
			ui_interface->showEditorDockWidget(); // Show the object editor dock widget if it is hidden.
		}
		else if(results.hit_object->userdata && results.hit_object->userdata_type == 2) // If we hit an instance:
		{
			deselectAllObjects();
			//InstanceInfo* instance = static_cast<InstanceInfo*>(results.hit_object->userdata);
			//selectObject(instance->prototype_object, results.hit_mat_index); // Select the original prototype object that the hit object is an instance of.
		}
		else // Else if the trace didn't hit anything:
		{
			deselectAllObjects();
			ui_interface->setObjectEditorEnabled(false);
		}

		// If the hit object is now selected, store the hit point.  This will be used for picking up the selection.
		// Note: we set this after the selectObject() call above, which sets selection_point_ws to the object position.
		if(hit_world_ob && static_cast<WorldObject*>(results.hit_object->userdata)->is_selected)
			this->selection_point_ws = origin + dir*results.hit_t;

		// Add gl object to show selection position:
		// opengl_engine->addObject(opengl_engine->makeAABBObject(selection_point_ws - Vec4f(0.05, 0.05, 0.05, 0), selection_point_ws + Vec4f(0.05, 0.05, 0.05, 0), Colour4f(0,0,1,1)));
	}
	else
	{
		// Deselect any currently selected objects, unless shift is held, which only adds to or removes from the selection.
		if(!shift_down)
			deselectAllObjects();
		deselectParcel();
	}
}


// cursor_pos is in glWidget local coordinates.
// mouse_event is non-null if this is called from a mouse-move event
// If cursor_is_mouse_cursor is false, the cursor is the crosshair.
void GUIClient::updateInfoUIForMousePosition(const Vec2i& cursor_pos, const Vec2f& cursor_gl_coords, MouseEvent* mouse_event, bool cursor_is_mouse_cursor)
{
	// New for object mouseover hyperlink showing, and webview mouse-move events:
	if(this->physics_world.nonNull())
	{
		// Trace ray through scene
		const Vec4f origin = this->cam_controller.getPosition().toVec4fPoint();
		const Vec4f dir = getDirForPixelTrace(cursor_pos.x, cursor_pos.y);

		RayTraceResult results;
		this->physics_world->traceRay(origin, dir, /*max_t=*/1.0e5f, /*ignore body id=*/JPH::BodyID(), results);

		bool show_mouseover_info_ui = false;
		if(results.hit_object)
		{
			const string_view use_action_prefix = !cursor_is_mouse_cursor ? "Press [A] on gamepad" : (last_input_was_touch ? "Tap" : "Press [E]");

			if(results.hit_object->userdata && results.hit_object->userdata_type == 0) // If we hit an object:
			{
				WorldObject* ob = static_cast<WorldObject*>(results.hit_object->userdata);

				const Vec4f hitpos_ws = origin + dir * results.hit_t;
				const Vec4f hitpos_os = results.hit_object->getWorldToObMatrix() * hitpos_ws;

				const Vec2f uvs = (hitpos_os[1] < 0.5f) ? // if y coordinate is closer to y=0 than y=1:
					Vec2f(hitpos_os[0],     hitpos_os[2]) : // y=0 face:
					Vec2f(1 - hitpos_os[0], hitpos_os[2]); // y=1 face:

				if(ob->web_view_data.nonNull() && mouse_event) // If this is a web-view object:
				{
					ob->web_view_data->mouseMoved(mouse_event, uvs);
				}
				else if(ob->browser_vid_player.nonNull() && mouse_event) // If this is a video object:
				{
					ob->browser_vid_player->mouseMoved(mouse_event, uvs);
				}
				else 
				{
					if(!ob->target_url.empty() && !ob->isGearItem() && (ob->web_view_data.isNull() && ob->browser_vid_player.isNull())) // If the object has a target URL (and is not a web-view and not a video object):
					{
						// If the mouse-overed ob is currently selected, and is editable, don't show the hyperlink, because 'E' is the key to pick up the object.
						const bool selected_editable_ob = ob->is_selected && objectModificationAllowed(*ob);

						if(!selected_editable_ob)
						{
							const int MAX_LEN = 60;
							std::string trimmed_URL = ob->target_url;
							if(trimmed_URL.size() > MAX_LEN)
								trimmed_URL = trimmed_URL.substr(0, MAX_LEN) + "...";

							if(ob->isPortal())
								ob_info_ui.showMessage("Walk through to visit " + trimmed_URL, cursor_gl_coords);
							else
							{
								StackStringBuilder builder(this->stack_allocator);
								builder.append(use_action_prefix);
								builder.append(" to open ");
								builder.append(trimmed_URL);
								ob_info_ui.showMessage(builder.getStringView(), cursor_gl_coords);
							}

							show_mouseover_info_ui = true;
						}
					}

					if((ob->object_type == WorldObject::ObjectType_Seat) && seat_sitting_on.isNull() && vehicle_controller_inside.isNull() && !isAvatarSittingOnSeat(*ob))
					{
						StackStringBuilder builder(this->stack_allocator);
						builder.append(use_action_prefix);
						builder.append(" to sit");
						ob_info_ui.showMessage(builder.getStringView(), cursor_gl_coords);
						show_mouseover_info_ui = true;
					}

					if(ob->object_type == WorldObject::ObjectType_GearItem)
					{
						StackStringBuilder builder(this->stack_allocator);
						builder.append(use_action_prefix);
						builder.append(" to pick up gear item '");
						builder.append(ob->getGearItemName());
						builder.append("'");
						ob_info_ui.showMessage(builder.getStringView(), cursor_gl_coords);
						show_mouseover_info_ui = true;
					}

					if(ob->vehicle_script.nonNull() && vehicle_controller_inside.isNull()) // If this is a vehicle, and we are not already in a vehicle:
					{
						// If the vehicle is rightable (e.g. bike), display righting message if the vehicle is upside down.  Otherwise just display enter message.
						const Vec4f up_z_up(0,0,1,0);
						const Vec4f vehicle_up_os = ob->vehicle_script->getZUpToModelSpaceTransform() * up_z_up;
						const Vec4f vehicle_up_ws = normalise(obToWorldMatrix(*ob) * vehicle_up_os);
						const bool upright = dot(vehicle_up_ws, up_z_up) > 0.5f;

						StackStringBuilder builder(this->stack_allocator);
						builder.append(use_action_prefix);
						builder.append(" to ");
						builder.append((upright || !ob->vehicle_script->isRightable()) ? "enter" : "right");
						builder.append(" vehicle.");
						ob_info_ui.showMessage(builder.getStringView(), cursor_gl_coords);
						show_mouseover_info_ui = true;
					}

					if(ob->event_handlers && ob->event_handlers->onUserUsedObject_handlers.nonEmpty())
					{
						StackStringBuilder builder(this->stack_allocator);
						builder.append(use_action_prefix);
						builder.append(" to use");
						ob_info_ui.showMessage(builder.getStringView(), cursor_gl_coords);
						show_mouseover_info_ui = true;
					}

					if(show_mouseover_info_ui)
					{
						// Remove outline around any previously mouse-overed object (unless it is the main selected ob)
						if(this->mouseover_selected_gl_ob.nonNull())
						{
							if(!ob->is_selected)
								opengl_engine->deselectObject(this->mouseover_selected_gl_ob);
							this->mouseover_selected_gl_ob = NULL;
						}

						// Add outline around object
						if(ob->opengl_engine_ob.nonNull())
						{
							this->mouseover_selected_gl_ob = ob->opengl_engine_ob;
							opengl_engine->selectObject(ob->opengl_engine_ob);
						}
					}
				}
			}
			else if(results.hit_object->userdata && results.hit_object->userdata_type == 3) // If we hit an avatar:
			{
				const Avatar* avatar = (const Avatar*)results.hit_object->userdata;
				if(avatar && !avatar->current_gesture_name.empty())
				{
					StackStringBuilder builder(this->stack_allocator);
					builder.append(use_action_prefix);
					builder.append(" to join gesture");
					ob_info_ui.showMessage(builder.getStringView(), cursor_gl_coords);
					show_mouseover_info_ui = true;
				}
			}
		}

		if(!show_mouseover_info_ui)
		{
			// Remove outline around any previously mouse-overed object (unless it is the main selected ob)
			if(this->mouseover_selected_gl_ob.nonNull())
			{
				bool mouseover_is_selected_ob = false;
				for(auto it = selected_obs.begin(); it != selected_obs.end(); ++it)
					if((*it)->opengl_engine_ob == this->mouseover_selected_gl_ob)
						mouseover_is_selected_ob = true;
				if(!mouseover_is_selected_ob)
					opengl_engine->deselectObject(this->mouseover_selected_gl_ob);
				this->mouseover_selected_gl_ob = NULL;
			}
			ob_info_ui.hideMessage();
		}
	}
}


void GUIClient::mouseMoved(MouseEvent& mouse_event)
{
	last_cursor_movement_was_from_mouse = true;
	hud_ui.setCrosshairDotVisible(false);

	if(gl_ui.nonNull())
	{
		const bool accepted = gl_ui->handleMouseMoved(mouse_event);
		if(accepted)
		{
			mouse_event.accepted = true;
			return;
		}

		chat_ui.handleMouseMoved(mouse_event);
		if(builder_ai_ui)
			builder_ai_ui->handleMouseMoved(mouse_event);
		if(minimap)
			minimap->handleMouseMoved(mouse_event);
	}

	if(!ui_interface->isCursorHidden())
		updateInfoUIForMousePosition(mouse_event.cursor_pos, mouse_event.gl_coords, &mouse_event, /*cursor_is_mouse_cursor=*/true);


	if(selected_obs.nonEmpty())
	{
		GUIClientGizmoDelegate delegate(this);
		const Vec4f pivot = getSelectionPivotWS(); // The gizmo is at the selection pivot.
		const float grid_spacing = ui_interface->snapToGridCheckBoxChecked() ? (float)ui_interface->gridSpacing() : 0.f;
		if(transform_gizmo && transform_gizmo->mouseMoved(Vec2f((float)mouse_event.cursor_pos.x, (float)mouse_event.cursor_pos.y), pivot, &delegate, grid_spacing))
		{
			if(selected_ob_picked_up)
			{
				// Update selection_vec_cs if we have picked up the selected objects.
				const Vec4f origin = cam_controller.getPosition().toVec4fPoint();
				const Vec4f selection_vec_ws = selection_point_ws - origin;
				selection_vec_cs = cam_controller.vectorToCamSpace(selection_vec_ws);
			}
		}
		else
		{
			if(transform_gizmo)
				transform_gizmo->updateMouseoverHighlight(Vec2f((float)mouse_event.cursor_pos.x, (float)mouse_event.cursor_pos.y));
		}
	}
}


// The user wants to rotate the object 'ob'.
void GUIClient::rotateObject(WorldObjectRef ob, const Vec4f& axis, float angle)
{
	const bool allow_modification = objectModificationAllowedWithMsg(*ob, "rotate");
	if(allow_modification)
	{
		const Quatf current_q = Quatf::fromAxisAndAngle(normalise(ob->axis), ob->angle);
		const Quatf new_q     = Quatf::fromAxisAndAngle(toVec3f(normalise(axis)), angle) * current_q;

		Vec4f new_axis;
		new_q.toAxisAndAngle(new_axis, ob->angle);
		ob->axis = toVec3f(new_axis);

		const Matrix4f new_ob_to_world = obToWorldMatrix(*ob);

		updateSplatObjectTransform(*ob); // NOTE: before the early-out below, since splat objects have no opengl_engine_ob.
		updateParticleEmitterForObject(*ob); // Likewise for particle emitter objects.

		// Update in opengl engine.
		GLObjectRef opengl_ob = ob->opengl_engine_ob;
		if(!opengl_ob)
			return;

		opengl_ob->ob_to_world_matrix = new_ob_to_world;
		opengl_engine->updateObjectTransformData(*opengl_ob);

		// Update physics object
		if(ob->physics_object)
			physics_world->setNewObToWorldTransform(*ob->physics_object, ob->pos.toVec4fVector(), new_q, useScaleForWorldOb(ob->scale).toVec4fVector());

		// Update in Indigo view
		//ui->indigoView->objectTransformChanged(*ob);

		// Set a timer to call updateObjectEditorObTransformSlot() later.  Not calling this every frame avoids stutters with webviews playing back videos interacting with Qt updating spinboxes.
		ui_interface->startObEditorTimerIfNotActive();

		ob->transformChanged();

		ob->last_modified_time = TimeStamp::currentTime(); // Gets set on server as well, this is just for updating the local display.

		// Mark as from-local-dirty to send an object updated message to the server.
		{
			Lock lock(world_state->mutex);
			ob->from_local_dirty |= WorldObject::TRANSFORM_DIRTY;
			this->world_state->dirty_from_local_objects.insert(ob);
		}

		if(ob->object_type == WorldObject::ObjectType_Spotlight)
		{
			GLLightRef light = ob->opengl_light;
			if(light.nonNull())
			{
				light->gpu_data.dir = normalise(new_ob_to_world * Vec4f(0, 0, -1, 0));
				opengl_engine->lightUpdated(light);
			}
		}

		if(this->terrain_system.nonNull() && ::hasPrefix(ob->content, "biome:"))
			this->terrain_system->invalidateVegetationMap(ob->getAABBWS());

		// Trigger sending update-lightmap update flag message later.
		//ob->flags |= WorldObject::LIGHTMAP_NEEDS_COMPUTING_FLAG;
		//objs_with_lightmap_rebuild_needed.insert(ob);
		//lightmap_flag_timer->start(/*msec=*/2000); 
	}
}


void GUIClient::rotateSelectedObjects(const Vec4f& axis, float angle)
{
	if(selected_obs.empty() || !allSelectedObjectsModifiable("rotate"))
		return;

	if(selected_obs.size() == 1)
	{
		rotateObject(*selected_obs.begin(), axis, angle);
		return;
	}

	// With several objects selected, each object turns about the selection pivot, so its position changes too.
	const Quatf rot = Quatf::fromAxisAndAngle(toVec3f(normalise(axis)), angle);
	const Vec4f pivot = getSelectionPivotWS();

	// Work out the new positions, and check they are allowed, before changing anything.  As for tryToMoveSelectedObjects(), if any object would be constrained, don't rotate any of them.
	std::vector<Vec3d> new_ob_positions;
	new_ob_positions.reserve(selected_obs.size());
	{
		Lock lock(world_state->mutex);

		for(auto it = selected_obs.begin(); it != selected_obs.end(); ++it)
		{
			const WorldObject* ob = it->ptr();

			const Vec4f new_pos = pivot + rot.rotateVector(ob->pos.toVec4fPoint() - pivot);
			const Quatf new_q = rot * Quatf::fromAxisAndAngle(normalise(ob->axis), ob->angle);
			const Matrix4f tentative_new_to_world = Matrix4f::translationMatrix(new_pos) * new_q.toMatrix() * Matrix4f::scaleMatrix(ob->scale.x, ob->scale.y, ob->scale.z);

			js::Vector<EdgeMarker, 16> edge_markers;
			Vec3d clamped_new_pos;
			const bool valid = clampObjectPositionToParcelForNewTransform(*ob, ob->pos, tentative_new_to_world, edge_markers, clamped_new_pos);
			if(!valid || !edge_markers.empty())
			{
				showErrorNotification("Can't rotate the selected objects - they must stay inside parcels you have write permissions for.");
				return;
			}

			new_ob_positions.push_back(Vec3d(new_pos[0], new_pos[1], new_pos[2]));
		}
	}

	size_t i = 0;
	for(auto it = selected_obs.begin(); it != selected_obs.end(); ++it)
	{
		WorldObjectRef ob = *it;
		rotateObject(ob, axis, angle); // Rotate in place

		{
			Lock lock(world_state->mutex);
			doMoveObject(ob, new_ob_positions[i], ob->getAABBOS()); // Then move to the rotated position.
		}
		i++;
	}

	this->selection_point_ws = pivot + rot.rotateVector(this->selection_point_ws - pivot);
}


void GUIClient::deleteSelectedObjects()
{
	if(selected_obs.empty() || !allSelectedObjectsModifiable("delete"))
		return;

	// Record the deletion of all the objects as a single undo step.
	undo_buffer.addDeleteObjectsEdit(selected_obs);

	for(auto it = selected_obs.begin(); it != selected_obs.end(); ++it)
	{
		// Send DestroyObject packet
		MessageUtils::initPacket(scratch_packet, Protocol::DestroyObject);
		writeToStream((*it)->uid, scratch_packet);

		enqueueMessageToSend(*this->client_thread, scratch_packet);
	}

	const size_t num_deleted = selected_obs.size();

	deselectAllObjects();

	showInfoNotification((num_deleted == 1) ? "Object deleted." : (toString(num_deleted) + " objects deleted."));
}


ObjectPathController* GUIClient::getPathControllerForOb(const WorldObject& ob)
{
	for(size_t i=0; i<path_controllers.size(); ++i)
		if(path_controllers[i]->controlled_ob.ptr() == &ob)
			return path_controllers[i].ptr();
	return NULL;
}


void GUIClient::createPathControlledPathVisObjects(const WorldObject& ob)
{
	// Remove any existing ones
	for(size_t i=0; i<selected_ob_vis_gl_obs.size(); ++i)
		opengl_engine->removeObject(this->selected_ob_vis_gl_obs[i]);
	selected_ob_vis_gl_obs.clear();

	{
		ObjectPathController* path_controller = getPathControllerForOb(ob);
		if(path_controller)
		{
			OpenGLMaterial material;
			material.albedo_linear_rgb = toLinearSRGB(Colour3f(0.8f, 0.3f, 0.3f));
			material.transparent = true;
			material.alpha = 0.9f;

			Reference<OpenGLMeshRenderData> cylinder_meshdata = MeshPrimitiveBuilding::makeCylinderMesh(*opengl_engine->vert_buf_allocator, /*end caps=*/false);

			js::AABBox waypoints_aabb = js::AABBox::emptyAABBox();
			for(size_t i=0; i<path_controller->waypoints.size(); ++i)
				waypoints_aabb.enlargeToHoldPoint(path_controller->waypoints[i].pos);

			const float half_w = myClamp(waypoints_aabb.longestLength() * 0.01f, 0.2f, 2.f);
			const float cylinder_r = myClamp(waypoints_aabb.longestLength() * 0.002f, 0.03f, 0.3f);

			// Draw path by making opengl objects
			for(size_t i=0; i<path_controller->waypoints.size(); ++i)
			{
				const Vec4f begin_pos = path_controller->waypoints[i].pos;

				// Add cube at vertex
				const Colour4f col = 
					(path_controller->waypoints[i].waypoint_type == PathWaypointIn::CurveIn) ? Colour4f(0.1f, 0.8f, 0.1f, 0.9f) : // green
					((path_controller->waypoints[i].waypoint_type == PathWaypointIn::CurveOut) ? Colour4f(0.1f, 0.1f, 0.8f, 0.9f) :  // blue
						 Colour4f(0.8f, 0.1f, 0.1f, 0.9f)); // red

				GLObjectRef vert_gl_ob = opengl_engine->makeAABBObject(begin_pos - Vec4f(half_w, half_w, half_w, 0), begin_pos + Vec4f(half_w, half_w, half_w, 0), col);
				opengl_engine->addObject(vert_gl_ob);
				opengl_engine->selectObject(vert_gl_ob);
				selected_ob_vis_gl_obs.push_back(vert_gl_ob); // Keep track of these objects we added.


				// Add text above cube saying the index
				{
					const int font_size_px = 42;
					const std::string use_text = "Waypoint " + toString(i);

					std::vector<GLUIText::CharPositionInfo> char_positions_font_coords;
					Rect2f rect_os, line_box_rect_os;
					OpenGLTextureRef atlas_texture;
					Reference<OpenGLMeshRenderData> meshdata = GLUIText::makeMeshDataForText(opengl_engine.ptr(), gl_ui->font_char_text_cache.ptr(), gl_ui->getFonts(), gl_ui->getEmojiFonts(), use_text, 
						/*font size px=*/font_size_px, 
						/*line spacing px=*/font_size_px * 1.2f, // Not the font's line height, so that existing multi-line text objects in the world keep their layout
						/*vert_pos_scale=*/(1.f / font_size_px), /*render SDF=*/true, this->stack_allocator, rect_os, line_box_rect_os, atlas_texture, char_positions_font_coords);

					GLObjectRef opengl_ob = opengl_engine->allocateObject();
					opengl_ob->ob_to_world_matrix = Matrix4f::translationMatrix(begin_pos) * Matrix4f::uniformScaleMatrix(half_w);
					opengl_ob->mesh_data = meshdata;
					opengl_ob->materials.resize(1);
					opengl_ob->materials[0].alpha_blend = true; // Make use alpha blending
					opengl_ob->materials[0].sdf_text = true;
					opengl_ob->materials[0].albedo_texture = atlas_texture;
					opengl_ob->materials[0].albedo_linear_rgb = Colour3f(0.0f, 0.2f, 0.0f);
					opengl_ob->materials[0].fresnel_scale = 0;

					opengl_engine->addObject(opengl_ob);
					opengl_engine->selectObject(opengl_ob);
					selected_ob_vis_gl_obs.push_back(opengl_ob); // Keep track of these objects we added.
				}

				if(path_controller->waypoints[i].waypoint_type == PathWaypointIn::CurveIn)
				{
					// Divide curve into multiple segments
					const int N = 16;
					for(size_t n=0; n<N; ++n)
					{
						const Vec4f curve_pos_n   = path_controller->evalSegmentCurvePos((int)i, /*frac=*/(float)n       / N);
						const Vec4f curve_pos_n_1 = path_controller->evalSegmentCurvePos((int)i, /*frac=*/(float)(n + 1) / N);

						if(curve_pos_n_1.getDist(curve_pos_n) > 1.0e-6f)
						{
							GLObjectRef edge_gl_ob = opengl_engine->allocateObject();

							const Matrix4f dir_matrix = Matrix4f::constructFromVectorStatic(normalise(curve_pos_n_1 - curve_pos_n));
							const Matrix4f scale_matrix = Matrix4f::scaleMatrix(/*radius=*/cylinder_r,/*radius=*/cylinder_r, curve_pos_n.getDist(curve_pos_n_1));
							const Matrix4f ob_to_world = Matrix4f::translationMatrix(curve_pos_n) * dir_matrix * scale_matrix;

							edge_gl_ob->ob_to_world_matrix = ob_to_world;
							edge_gl_ob->mesh_data = cylinder_meshdata;
							edge_gl_ob->setSingleMaterial(material);

							opengl_engine->addObject(edge_gl_ob);
							opengl_engine->selectObject(edge_gl_ob);

							// Keep track of these objects we added.
							selected_ob_vis_gl_obs.push_back(edge_gl_ob);
						}
					}
				}
				else
				{
					
					const Vec4f end_pos = path_controller->waypoints[Maths::intMod((int)i + 1, (int)path_controller->waypoints.size())].pos;

					GLObjectRef edge_gl_ob = opengl_engine->allocateObject();

					const Matrix4f dir_matrix = Matrix4f::constructFromVectorStatic(normalise(end_pos - begin_pos));
					const Matrix4f scale_matrix = Matrix4f::scaleMatrix(/*radius=*/cylinder_r,/*radius=*/cylinder_r, begin_pos.getDist(end_pos));
					const Matrix4f ob_to_world = Matrix4f::translationMatrix(begin_pos) * dir_matrix * scale_matrix;

					edge_gl_ob->ob_to_world_matrix = ob_to_world;
					edge_gl_ob->mesh_data = cylinder_meshdata;
					edge_gl_ob->setSingleMaterial(material);

					opengl_engine->addObject(edge_gl_ob);
					opengl_engine->selectObject(edge_gl_ob);

					// Keep track of these objects we added.
					selected_ob_vis_gl_obs.push_back(edge_gl_ob);
				}
			}
		}
	}
}


static bool isObjectDecal(const WorldObject& ob)
{
	for(size_t i=0; i<ob.materials.size(); ++i)
		if(ob.materials[i]->isDecal())
			return true;
	return false;
}


void GUIClient::addSelectionVisualsForObject(WorldObject& ob)
{
	// Add to the OpenGL engine's selected objects, which are drawn with the selection outline.
	if(ob.opengl_engine_ob)
		opengl_engine->selectObject(ob.opengl_engine_ob);

	// Turn on voxel grid drawing if this is a voxel object
	if((ob.object_type == WorldObject::ObjectType_VoxelGroup) && ob.opengl_engine_ob.nonNull())
	{
		for(size_t z=0; z<ob.opengl_engine_ob->materials.size(); ++z)
			ob.opengl_engine_ob->materials[z].draw_planar_uv_grid = true;

		opengl_engine->objectMaterialsUpdated(*ob.opengl_engine_ob);
	}

	if(isObjectDecal(ob) && ob.edit_aabb.isNull())
	{
		const float edge_w = DECAL_EDGE_AABB_WIDTH;
		ob.edit_aabb = opengl_engine->makeCuboidEdgeAABBObject(
			ob.getAABBOS().min_,
			ob.getAABBOS().max_ + Vec4f(2*edge_w, 2*edge_w, 2*edge_w, 0),  // Extend cube slightly so decal isn't applied to edges.
			Colour4f(0.6f, 0.8f, 0.7f, 1.f),
			/*edge_width_scale=*/edge_w
		);

		ob.edit_aabb->ob_to_world_matrix = obToWorldMatrix(ob) * Matrix4f::translationMatrix(-edge_w, -edge_w, -edge_w);
		opengl_engine->addObject(ob.edit_aabb);
	}
}


void GUIClient::removeSelectionVisualsForObject(WorldObject& ob)
{
	// Remove edit box
	if(ob.edit_aabb)
	{
		opengl_engine->removeObject(ob.edit_aabb);
		ob.edit_aabb = nullptr;
	}

	// Remove from the OpenGL engine's selected objects, so it is no longer drawn with the selection outline.
	if(ob.opengl_engine_ob)
		opengl_engine->deselectObject(ob.opengl_engine_ob);

	// Turn off voxel grid drawing if this is a voxel object
	if((ob.object_type == WorldObject::ObjectType_VoxelGroup) && ob.opengl_engine_ob.nonNull())
	{
		for(size_t z=0; z<ob.opengl_engine_ob->materials.size(); ++z)
			ob.opengl_engine_ob->materials[z].draw_planar_uv_grid = false;

		opengl_engine->objectMaterialsUpdated(*ob.opengl_engine_ob);
	}
}


Vec4f GUIClient::getSelectionPivotWS() const
{
	assert(selected_obs.nonEmpty());

	Vec3d sum(0.0);
	for(auto it = selected_obs.begin(); it != selected_obs.end(); ++it)
		sum += (*it)->pos;

	return (sum / (double)selected_obs.size()).toVec4fPoint();
}


bool GUIClient::allSelectedObjectsModifiable(const std::string& action)
{
	for(auto it = selected_obs.begin(); it != selected_obs.end(); ++it)
		if(!objectModificationAllowedWithMsg(**it, action))
			return false;
	return true;
}


// If ob is already the only selected object, it stays selected (and stays picked up, if it is), and the object editor is updated for selected_mat_index,
// e.g. when the user double-clicks another material on the same object.
void GUIClient::selectObject(const WorldObjectRef& ob, int selected_mat_index)
{
	assert(ob.nonNull());

	if((selected_obs.size() == 1) && selected_obs.contains(ob))
	{
		addSelectionVisualsForObject(*ob);
		selectionChanged(/*update_object_editor=*/true, selected_mat_index);
		return;
	}

	deselectAllObjects();

	selected_obs.insert(ob);
	ob->is_selected = true;
	addSelectionVisualsForObject(*ob);

	this->selection_point_ws = ob->pos.toVec4fPoint(); // Default value, until set to where the selection ray hit the object.

	selectionChanged(/*update_object_editor=*/true, selected_mat_index);
}


void GUIClient::toggleObjectSelected(const WorldObjectRef& ob, int selected_mat_index)
{
	assert(ob.nonNull());

	// Drop the selection if it is picked up, so that the drop (undo edit end, UserDeselectedObject messages) covers the same objects as the pick-up did.
	dropSelectedObjects();

	if(selected_obs.contains(ob))
	{
		if(selected_obs.size() == 1) // If ob is the only selected object, deselect everything, which also removes the gizmo, placement beam etc.
		{
			deselectAllObjects();
			return;
		}

		removeSelectionVisualsForObject(*ob);
		ob->is_selected = false;
		selected_obs.erase(ob);
	}
	else
	{
		selected_obs.insert(ob);
		ob->is_selected = true;
		addSelectionVisualsForObject(*ob);
	}

	selectionChanged(/*update_object_editor=*/true, selected_mat_index);
}


void GUIClient::createObjectsAndSelectThem(const std::vector<WorldObjectRef>& obs)
{
	if(obs.empty() || client_thread.isNull())
		return;

	deselectAllObjects();

	// Forget any objects from a previous call that haven't arrived yet.
	if(select_created_end_token != select_created_begin_token)
		create_object_tracker->forgetRange(select_created_begin_token, select_created_end_token);

	select_created_begin_token = create_object_tracker->makeTokens(obs.size());
	select_created_end_token = select_created_begin_token + obs.size();
	num_created_obs_selected = 0;

	for(size_t i=0; i<obs.size(); ++i)
	{
		// The server will assign a new UID.  Send a token in the UID field, which we will receive back in a CreateObjectResponse msg, allowing us to select the object.
		obs[i]->uid = UID(select_created_begin_token + i);

		MessageUtils::initPacket(scratch_packet, Protocol::CreateObject);
		obs[i]->writeToNetworkStream(scratch_packet);
		enqueueMessageToSend(*this->client_thread, scratch_packet);
	}

	// Record the creation of the objects as a single undo step.  The objects' UIDs are filled in as the CreateObjectResponses arrive.
	undo_buffer.addCreateObjectsEdit(obs);
}


void GUIClient::addCreatedObjectToSelectionIfPending(const WorldObjectRef& ob)
{
	if((select_created_end_token == select_created_begin_token) || ob->is_selected)
		return;

	std::vector<UID> created_uids;
	create_object_tracker->getCreatedUIDsForRange(select_created_begin_token, select_created_end_token, created_uids);
	if(!ContainerUtils::contains(created_uids, ob->uid))
		return;

	if(selected_obs.empty())
		selectObject(ob, /*selected_mat_index=*/0);
	else
		toggleObjectSelected(ob, /*selected_mat_index=*/0); // Adds ob to the selection, as it isn't selected.

	this->selection_point_ws = getSelectionPivotWS();

	num_created_obs_selected++;
	checkFinishedSelectingCreatedObjects();
}


// Once every object from the last createObjectsAndSelectThem() call has had a response, and the created objects have been selected, stop tracking them.
void GUIClient::checkFinishedSelectingCreatedObjects()
{
	if(select_created_end_token == select_created_begin_token)
		return;

	size_t num_responses, num_refused;
	std::string first_error;
	create_object_tracker->getOutcomesForRange(select_created_begin_token, select_created_end_token, num_responses, num_refused, first_error);

	if((num_responses == select_created_end_token - select_created_begin_token) && (num_created_obs_selected == num_responses - num_refused))
	{
		create_object_tracker->forgetRange(select_created_begin_token, select_created_end_token);
		select_created_begin_token = select_created_end_token = 0;
	}
}


void GUIClient::selectionChanged(bool update_object_editor, int selected_mat_index)
{
	opengl_engine->setSelectionOutlineColour(DEFAULT_OUTLINE_COLOUR);

	// Remove any edge markers
	while(ob_denied_move_markers.size() > 0)
	{
		opengl_engine->removeObject(ob_denied_move_markers.back());
		ob_denied_move_markers.pop_back();
	}

	// Remove visualisation objects for the single selected object.  Re-added below if there is still a single selected object.
	checkRemoveObAndSetRefToNull(opengl_engine, this->aabb_os_vis_gl_ob);
	checkRemoveObAndSetRefToNull(opengl_engine, this->aabb_ws_vis_gl_ob);

	for(size_t i=0; i<selected_ob_vis_gl_obs.size(); ++i)
		opengl_engine->removeObject(this->selected_ob_vis_gl_obs[i]);
	selected_ob_vis_gl_obs.clear();

	bool all_modifiable = true;
	for(auto it = selected_obs.begin(); it != selected_obs.end(); ++it)
		if(!objectModificationAllowed(**it))
			all_modifiable = false;

	const WorldObjectRef single_selected_ob = getSingleSelectedOb();

	// Object placement beam, only shown for a single object.
	if(single_selected_ob && all_modifiable)
	{
		if(!opengl_engine->isObjectAdded(ob_placement_beam))
		{
			opengl_engine->addObject(ob_placement_beam);
			opengl_engine->addObject(ob_placement_marker);
		}
	}
	else
	{
		opengl_engine->removeObject(this->ob_placement_beam);
		opengl_engine->removeObject(this->ob_placement_marker);
	}

	// Transform gizmo, at the selection pivot.  Only shown if all selected objects can be modified.
	if(all_modifiable && ui_interface->posAndRot3DControlsEnabled())
	{
		if(transform_gizmo.isNull())
			transform_gizmo = new TransformGizmo(opengl_engine.ptr(), getSelectionPivotWS());
	}
	else
		transform_gizmo = nullptr;

	if(single_selected_ob)
	{
		// If diagnostics widget is shown, show an AABB visualisation as well.
		if(ui_interface->diagnosticsVisible() && ui_interface->showObAABBsEnabled())
		{
			// Add object-space AABB visualisation gl ob.
			this->aabb_os_vis_gl_ob = opengl_engine->makeAABBObject(single_selected_ob->getAABBOS().min_, single_selected_ob->getAABBOS().max_, Colour4f(0.3f, 0.7f, 0.3f, 0.5f));
			aabb_os_vis_gl_ob->ob_to_world_matrix = single_selected_ob->obToWorldMatrix() * OpenGLEngine::AABBObjectTransform(single_selected_ob->getAABBOS().min_, single_selected_ob->getAABBOS().max_);
			opengl_engine->addObject(this->aabb_os_vis_gl_ob);

			// Add world-space AABB visualisation gl ob.
			this->aabb_ws_vis_gl_ob = opengl_engine->makeAABBObject(single_selected_ob->getAABBWS().min_, single_selected_ob->getAABBWS().max_, Colour4f(0.7f, 0.3f, 0.3f, 0.5f));
			opengl_engine->addObject(this->aabb_ws_vis_gl_ob);
		}

		createPathControlledPathVisObjects(*single_selected_ob);

		// Show object editor, hide parcel editor.
		if(update_object_editor)
		{
			ui_interface->setObjectEditorFromOb(*single_selected_ob, selected_mat_index, /*ob in editing user's world=*/connectedToUsersWorldOrGodUser()); // Update the editor widget with values from the selected object
			ui_interface->setObjectEditorEnabled(true);
			ui_interface->showObjectEditor();
			ui_interface->setObjectEditorControlsEditable(all_modifiable);
			ui_interface->showEditorDockWidget(); // Show the object editor dock widget if it is hidden.
		}
	}
	else
	{
		// The object editor only edits a single object.
		ui_interface->setObjectEditorEnabled(false);
	}

	ui_interface->setUIForSelectedObject();

	// Update help text
	if(all_modifiable)
	{
		std::string text;
		if(single_selected_ob && (single_selected_ob->object_type == WorldObject::ObjectType_VoxelGroup))
			text += "Ctrl + left-click: Add voxel.\n"
			"Alt + left-click: Delete voxel.\n"
			"\n";

		if(!single_selected_ob)
			text += toString(selected_obs.size()) + " objects selected.\n";

		text += "Shift + double-click: Add/remove object from selection.\n"
			"'P' key: Pick up/drop object.\n"
			"Click and drag the mouse to move the object around when picked up.\n"
			"'[' and  ']' keys rotate the object.\n"
			"PgUp and  pgDown keys rotate the object.\n"
			"'-' and '+' keys move object near/far.\n"
			"Esc key: deselect object.";

		ui_interface->setHelpInfoLabel(text);
	}
	else
		ui_interface->setHelpInfoLabelToDefaultText();
}


void GUIClient::deselectAllObjects()
{
	if(selected_obs.nonEmpty())
	{
		dropSelectedObjects();

		for(auto it = selected_obs.begin(); it != selected_obs.end(); ++it)
		{
			WorldObject* ob = it->ptr();
			ob->is_selected = false;
			removeSelectionVisualsForObject(*ob);
		}
		selected_obs.clear();

		// Remove placement beam from 3d engine
		opengl_engine->removeObject(this->ob_placement_beam);
		opengl_engine->removeObject(this->ob_placement_marker);

		transform_gizmo = nullptr;

		// Remove any edge markers
		while(ob_denied_move_markers.size() > 0)
		{
			opengl_engine->removeObject(ob_denied_move_markers.back());
			ob_denied_move_markers.pop_back();
		}

		// Remove visualisation objects
		checkRemoveObAndSetRefToNull(opengl_engine, this->aabb_os_vis_gl_ob);
		checkRemoveObAndSetRefToNull(opengl_engine, this->aabb_ws_vis_gl_ob);

		for(size_t i=0; i<selected_ob_vis_gl_obs.size(); ++i)
			opengl_engine->removeObject(this->selected_ob_vis_gl_obs[i]);
		selected_ob_vis_gl_obs.clear();

		ui_interface->setObjectEditorEnabled(false);

		this->shown_object_modification_error_msg = false;

		ui_interface->setHelpInfoLabelToDefaultText();

		ui_interface->setUIForSelectedObject();
	}
}


void GUIClient::deselectParcel()
{
	if(this->selected_parcel.nonNull())
	{
		// Deselect any currently selected object
		opengl_engine->deselectObject(this->selected_parcel->opengl_engine_ob);

		ui_interface->setParcelEditorEnabled(false);

		this->selected_parcel = NULL;

		//this->shown_object_modification_error_msg = false;

		ui_interface->setHelpInfoLabelToDefaultText();
	}
}


void GUIClient::onMouseWheelEvent(MouseWheelEvent& e)
{
	if(gl_ui)
	{
		gl_ui->handleMouseWheelEvent(e);
		if(e.accepted)
			return;
	}

	// Trace through scene to see if the mouse is over a web-view
	if(this->physics_world.nonNull())
	{
		const Vec4f origin = this->cam_controller.getPosition().toVec4fPoint();
		const Vec4f dir = getDirForPixelTrace(e.cursor_pos.x, e.cursor_pos.y);
	
		RayTraceResult results;
		this->physics_world->traceRay(origin, dir, /*max_t=*/1.0e5f, /*ignore body id=*/JPH::BodyID(), results);
	
		if(results.hit_object && results.hit_object->userdata && results.hit_object->userdata_type == 0)
		{
			WorldObject* ob = static_cast<WorldObject*>(results.hit_object->userdata);
	
			const Vec4f hitpos_ws = origin + dir * results.hit_t;
			const Vec4f hitpos_os = results.hit_object->getWorldToObMatrix() * hitpos_ws;

			const Vec2f uvs = (hitpos_os[1] < 0.5f) ? // if y coordinate is closer to y=0 than y=1:
				Vec2f(hitpos_os[0],     hitpos_os[2]) : // y=0 face:
				Vec2f(1 - hitpos_os[0], hitpos_os[2]); // y=1 face:

			if(ob->web_view_data.nonNull()) // If this is a web-view object:
			{
				ob->web_view_data->wheelEvent(&e, uvs);
				e.accepted = true;
				return;
			}
			else if(ob->browser_vid_player.nonNull()) // If this is a video object:
			{
				ob->browser_vid_player->wheelEvent(&e, uvs);
				e.accepted = true;
				return;
			}
		}
	}

	if(selected_obs.nonEmpty() && selected_ob_picked_up)
	{
		this->selection_vec_cs[1] *= (1.0f + e.angle_delta.y * 0.004f);
	}
	else
	{
		if(!cam_controller.thirdPersonEnabled() && (e.angle_delta.y < 0)) // If we were in first person view, and scrolled down, change to third-person view.
		{
			ui_interface->enableThirdPersonCamera();
		}
		else if(cam_controller.thirdPersonEnabled())
		{
			const bool scrolled_all_way_in = cam_controller.handleScrollWheelEvent((float)e.angle_delta.y);
			const bool change_to_first_person = scrolled_all_way_in && !photo_mode_ui;
			if(change_to_first_person)
			{
				ui_interface->enableFirstPersonCamera();
			}
		}
	}
}


void GUIClient::gamepadButtonXChanged(bool pressed)
{
	//if(pressed)
	//	useActionTriggered(/*use_mouse_cursor=*/false);
}


void GUIClient::gamepadButtonAChanged(bool pressed)
{
	if(pressed)
		useActionTriggered(/*use_mouse_cursor=*/false);
}


void GUIClient::touchInputReceived()
{
	if(!misc_info_ui.movement_button)
	{
		misc_info_ui.createMovementButtonIfNotCreated();

		// Lay out the UI again, so that the chat UI moves above the movement button.
		if(opengl_engine)
			viewportResized(opengl_engine->getViewPortWidth(), opengl_engine->getViewPortHeight());
	}
}


void GUIClient::viewportResized(int w, int h)
{
	if(gl_ui.nonNull())
		gl_ui->viewportResized(w, h);
	gesture_ui.viewportResized(w, h);
	ob_info_ui.viewportResized(w, h);
	misc_info_ui.viewportResized(w, h);
	hud_ui.viewportResized(w, h);

	// Chat UI should be drawn above the movement button if present.
	if(gl_ui)
	{
		const float bottom_left_y = misc_info_ui.movement_button ? misc_info_ui.movement_button->getRect().getMax().y : -gl_ui->getViewportMinMaxY();
		chat_ui.setDrawAreaBottomLeftY(bottom_left_y);
	}

	chat_ui.viewportResized(w, h);
	if(key_help_ui)
		key_help_ui->viewportResized(w, h);
	if(builder_ai_ui)
		builder_ai_ui->viewportResized(w, h);
	if(photo_mode_ui)
		photo_mode_ui->viewportResized(w, h);
	if(gear_inventory_ui)
		gear_inventory_ui->viewportResized(w, h);
	if(minimap)
		minimap->viewportResized(w, h);
	if(lua_script_ui)
		lua_script_ui->viewportResized();
}


GLObjectRef GUIClient::makeNameTagGLObject(const std::string& nametag)
{
	ZoneScopedN("makeNameTagGLObject"); // Tracy profiler

	const int FONT_SIZE_PX = 36;
	TextRendererFontFace*       font = gl_ui->getFont(FONT_SIZE_PX, /*emoji=*/false);
	TextRendererFontFace* emoji_font = gl_ui->getFont(FONT_SIZE_PX, /*emoji=*/true);

	const TextRenderer::SizeInfo size_info = font->renderer->getTextSize(nametag, font, emoji_font);

	const int use_font_height = FONT_SIZE_PX;
	const int padding_x = (int)(use_font_height * 1.0f);
	const int padding_y = (int)(use_font_height * 0.7f);

	ImageMapUInt8Ref map = new ImageMapUInt8(size_info.glyphSize().x + padding_x * 2, use_font_height + padding_y * 2, 3);
	map->set(240);

	font->renderer->drawText(*map, nametag, padding_x, padding_y + use_font_height, Colour3f(0.05f), /*render SDF=*/false, font, emoji_font);


	GLObjectRef gl_ob = opengl_engine->allocateObject();
	const float mesh_h = (float)map->getHeight() / (float)map->getWidth();
	gl_ob->mesh_data = MeshPrimitiveBuilding::makeRoundedCornerRect(*opengl_engine->vert_buf_allocator, Vec4f(1,0,0,0), Vec4f(0,0,1,0), /*w=*/1.f, /*h=*/mesh_h, /*corner radius=*/mesh_h / 4.f, /*tris_per_corner=*/8);
	gl_ob->materials.resize(1);
	gl_ob->materials[0].fresnel_scale = 0.1f;
	gl_ob->materials[0].albedo_linear_rgb = toLinearSRGB(Colour3f(0.8f));
	TextureParams tex_params;
	tex_params.allow_compression = false;
	gl_ob->materials[0].albedo_texture = opengl_engine->getOrLoadOpenGLTextureForMap2D("nametag_" + OpenGLTextureKey(nametag), *map, tex_params);
	gl_ob->materials[0].cast_shadows = false;
	gl_ob->materials[0].tex_matrix = Matrix2f(1,0,0,-1); // Compensate for OpenGL loading textures upside down (row 0 in OpenGL is considered to be at the bottom of texture)
	gl_ob->materials[0].tex_translation = Vec2f(0, 1);
	return gl_ob;
}


GLObjectRef GUIClient::makeSpeakerGLObject()
{
	GLObjectRef gl_ob = opengl_engine->allocateObject();
	gl_ob->mesh_data = MeshPrimitiveBuilding::makeRoundedCornerRect(*opengl_engine->vert_buf_allocator, Vec4f(1,0,0,0), Vec4f(0,0,1,0), /*w=*/1.f, /*h=*/1.f, /*corner radius=*/1.f / 4.f, /*tris_per_corner=*/8);
	gl_ob->materials.resize(1);
	gl_ob->materials[0].fresnel_scale = 0.1f;
	gl_ob->materials[0].albedo_linear_rgb = toLinearSRGB(Colour3f(0.8f));
	gl_ob->materials[0].albedo_texture = opengl_engine->getTexture(resources_dir_path + "/buttons/vol_icon.png");
	gl_ob->materials[0].cast_shadows = false;
	return gl_ob;
}


// The URL of the version of a terrain detail map to download and use: the .basis or _bc13.ktx2 version, if the server generates them (see checkForBasisTexturesToGenerateForURL() in MeshLODGenThread.cpp),
// otherwise the original.
static URLString getTerrainDetailMapURLToUse(const URLString& URL, bool server_has_basis_detail_maps, bool use_bc13_ktx2)
{
	if(use_bc13_ktx2)
		return removeDotAndExtension(URL) + "_bc13.ktx2";
	if(!server_has_basis_detail_maps)
		return URL;
	return toURLString(eatExtension(toStdString(URL)) + "basis");
}


void GUIClient::updateGroundPlane()
{
	if(this->world_state.isNull())
		return;

	if(opengl_engine.isNull() || !opengl_engine->initSucceeded())
		return;

	// If we are not connected to a server, or we have not received the world settings (which include the terrain settings),
	// Then don't create the terrain, as it will likely just have to be destroyed immediately when we connect and receive the actual settings.
	if((connection_state != ServerConnectionState_Connected) || !received_world_settings_since_connect_or_world_change)
		return;

	if(terrain_system.isNull())
	{
		try
		{
			biome_manager->initTexturesAndModels(resources_dir_path, *opengl_engine, *resource_manager); // TEMP NEW
		}
		catch(glare::Exception& e)
		{
			/*conPrint(e.what());
			QMessageBox msgBox;
			msgBox.setText(QtUtils::toQString(e.what()));
			msgBox.exec();*/
			ui_interface->showHTMLMessageBox("Error", e.what());
			return;
		}


		// Convert URL-based terrain spec to path-based spec
		const TerrainSpec& spec = this->connected_world_settings.terrain_spec;
		TerrainPathSpec path_spec;
		path_spec.section_specs.resize(spec.section_specs.size());
		for(size_t i=0; i<spec.section_specs.size(); ++i)
		{
			path_spec.section_specs[i].x = spec.section_specs[i].x;
			path_spec.section_specs[i].y = spec.section_specs[i].y;
			if(!spec.section_specs[i].heightmap_URL.empty())
				path_spec.section_specs[i].heightmap_path = resource_manager->pathForURL(spec.section_specs[i].heightmap_URL);
			if(!spec.section_specs[i].mask_map_URL.empty())
				path_spec.section_specs[i].mask_map_path  = resource_manager->pathForURL(spec.section_specs[i].mask_map_URL);
			if(!spec.section_specs[i].tree_mask_map_URL.empty())
				path_spec.section_specs[i].tree_mask_map_path  = resource_manager->pathForURL(spec.section_specs[i].tree_mask_map_URL);
		}

		// Convert to .basis or _bc13.ktx2 URLs if the server generates them for terrain detail maps.
		const bool use_bc13_ktx2 = this->tex_format_prefs.use_bc13_ktx2;
		URLString use_detail_col_map_URLs[4];
		URLString use_detail_height_map_URLs[4];
		URLString use_detail_normal_map_URLs[4];
		for(int i=0; i<4; ++i)
		{
			if(!spec.detail_col_map_URLs[i].empty())
				use_detail_col_map_URLs[i] = getTerrainDetailMapURLToUse(spec.detail_col_map_URLs[i], this->server_has_basisu_terrain_detail_maps, use_bc13_ktx2);
			if(!spec.detail_height_map_URLs[i].empty())
				use_detail_height_map_URLs[i] = getTerrainDetailMapURLToUse(spec.detail_height_map_URLs[i], this->server_has_basisu_terrain_detail_maps, use_bc13_ktx2);
			if(!spec.detail_normal_map_URLs[i].empty())
				use_detail_normal_map_URLs[i] = getTerrainDetailMapURLToUse(spec.detail_normal_map_URLs[i], this->server_has_basisu_terrain_detail_maps, use_bc13_ktx2);
		}

		for(int i=0; i<4; ++i)
		{
			if(!use_detail_col_map_URLs[i].empty())
				path_spec.detail_col_map_paths[i]    = resource_manager->pathForURL(use_detail_col_map_URLs[i]);
			if(!use_detail_height_map_URLs[i].empty())
				path_spec.detail_height_map_paths[i] = resource_manager->pathForURL(use_detail_height_map_URLs[i]);
			if(!use_detail_normal_map_URLs[i].empty())
				path_spec.detail_normal_map_paths[i] = resource_manager->pathForURL(use_detail_normal_map_URLs[i]);
		}

		const float terrain_section_width_m = myClamp(spec.terrain_section_width_m, 8.f, 1000000.f);

		path_spec.terrain_section_width_m = terrain_section_width_m;
		path_spec.terrain_height_scale = spec.terrain_height_scale;
		path_spec.default_terrain_z = spec.default_terrain_z;
		path_spec.water_z = spec.water_z;
		path_spec.flags = spec.flags;


		const float aabb_ws_longest_len = terrain_section_width_m;

		//----------------------------- Start downloading textures, if not already present on disk in resource manager -----------------------------
		TextureParams heightmap_tex_params;
		heightmap_tex_params.use_sRGB = false;
		heightmap_tex_params.allow_compression = false;
		heightmap_tex_params.filtering = OpenGLTexture::Filtering_Bilinear;
		heightmap_tex_params.use_mipmaps = false;

		TextureParams maskmap_tex_params;
		maskmap_tex_params.use_sRGB = false;
		maskmap_tex_params.allow_compression = false;
		maskmap_tex_params.wrapping = OpenGLTexture::Wrapping::Wrapping_Clamp;

		TextureParams detail_colourmap_tex_params;

		// As for WorldMaterial normal maps (see startLoadingTextureForObjectOrAvatar() calls)
		TextureParams detail_normal_map_tex_params;
		detail_normal_map_tex_params.use_sRGB = false;
		detail_normal_map_tex_params.allow_compression = false;

		for(size_t i=0; i<spec.section_specs.size(); ++i)
		{
			const TerrainSpecSection& section_spec = spec.section_specs[i];
			const Vec4f centroid_ws(section_spec.x  * terrain_section_width_m, section_spec.y  * terrain_section_width_m, 0, 1);

			if(!section_spec.heightmap_URL.empty())
			{
				DownloadingResourceInfo info;
				info.texture_params = heightmap_tex_params;
				info.pos = Vec3d(centroid_ws);
				info.size_factor = LoadItemQueueItem::sizeFactorForAABBWS(aabb_ws_longest_len, /*importance_factor=*/1.f);
				info.used_by_terrain = true;
				startDownloadingResource(section_spec.heightmap_URL, centroid_ws, aabb_ws_longest_len, info);
			}
			if(!section_spec.mask_map_URL.empty())
			{
				DownloadingResourceInfo info;
				info.texture_params = maskmap_tex_params;
				info.pos = Vec3d(centroid_ws);
				info.size_factor = LoadItemQueueItem::sizeFactorForAABBWS(aabb_ws_longest_len, /*importance_factor=*/1.f);
				info.used_by_terrain = true;
				startDownloadingResource(section_spec.mask_map_URL, centroid_ws, aabb_ws_longest_len, info);
			}
			if(!section_spec.tree_mask_map_URL.empty())
			{
				DownloadingResourceInfo info;
				info.texture_params = maskmap_tex_params;
				info.pos = Vec3d(centroid_ws);
				info.size_factor = LoadItemQueueItem::sizeFactorForAABBWS(aabb_ws_longest_len, /*importance_factor=*/1.f);
				info.used_by_terrain = true;
				startDownloadingResource(section_spec.tree_mask_map_URL, centroid_ws, aabb_ws_longest_len, info);
			}
		}

		for(int i=0; i<4; ++i)
		{
			if(i == 0) // TEMP: don't load detail colour + height map 0 (rock), as it's not used currently in the terrain shader (see phong_frag_shader.glsl #if TERRAIN section)
				continue; 

			if(!use_detail_col_map_URLs[i].empty())
			{
				DownloadingResourceInfo info;
				info.texture_params = detail_colourmap_tex_params;
				info.pos = Vec3d(0,0,0);
				info.size_factor = LoadItemQueueItem::sizeFactorForAABBWS(aabb_ws_longest_len, /*importance_factor=*/1.f);
				info.used_by_terrain = true;
				startDownloadingResource(use_detail_col_map_URLs[i], /*centroid_ws=*/Vec4f(0,0,0,1), aabb_ws_longest_len, info);
			}
			if(!use_detail_height_map_URLs[i].empty())
			{
				DownloadingResourceInfo info;
				info.texture_params = heightmap_tex_params;
				info.pos = Vec3d(0,0,0);
				info.size_factor = LoadItemQueueItem::sizeFactorForAABBWS(aabb_ws_longest_len, /*importance_factor=*/1.f);
				info.used_by_terrain = true;
				startDownloadingResource(use_detail_height_map_URLs[i], /*centroid_ws=*/Vec4f(0,0,0,1), aabb_ws_longest_len, info);
			}
			if(!use_detail_normal_map_URLs[i].empty())
			{
				DownloadingResourceInfo info;
				info.texture_params = detail_normal_map_tex_params;
				info.pos = Vec3d(0,0,0);
				info.size_factor = LoadItemQueueItem::sizeFactorForAABBWS(aabb_ws_longest_len, /*importance_factor=*/1.f);
				info.used_by_terrain = true;
				startDownloadingResource(use_detail_normal_map_URLs[i], /*centroid_ws=*/Vec4f(0,0,0,1), aabb_ws_longest_len, info);
			}
		}
		//--------------------------------------------------------------------------------------------------------------------------


		//----------------------------- Start loading textures, if the resource is already present on disk -----------------------------
		for(size_t i=0; i<spec.section_specs.size(); ++i)
		{
			const TerrainSpecSection& section_spec = spec.section_specs[i];
			TerrainPathSpecSection& path_section = path_spec.section_specs[i];

			const Vec4f centroid_ws(section_spec.x  * terrain_section_width_m, section_spec.y  * terrain_section_width_m, 0, 1);
			
			if(!section_spec.heightmap_URL.empty() && this->resource_manager->isFileForURLPresent(section_spec.heightmap_URL))
				load_item_queue.enqueueItem(LoadItemQueueKey(section_spec.heightmap_URL, LoadItemQueueKey::Type_Texture), centroid_ws, aabb_ws_longest_len, 
					new LoadTextureTask(opengl_engine, resource_manager, &this->msg_queue, path_section.heightmap_path, this->resource_manager->getOrCreateResourceForURL(section_spec.heightmap_URL),
						heightmap_tex_params, /*is terrain map=*/true, worker_allocator, texture_loaded_msg_allocator, opengl_upload_thread, getMaxTextureDim()), 
					/*max_dist_for_ob_lod_level=*/std::numeric_limits<float>::max(), /*importance_factor=*/1.f);

			if(!section_spec.mask_map_URL.empty() && this->resource_manager->isFileForURLPresent(section_spec.mask_map_URL))
				load_item_queue.enqueueItem(LoadItemQueueKey(section_spec.mask_map_URL, LoadItemQueueKey::Type_Texture), centroid_ws, aabb_ws_longest_len, 
					new LoadTextureTask(opengl_engine, resource_manager, &this->msg_queue, path_section.mask_map_path, this->resource_manager->getOrCreateResourceForURL(section_spec.mask_map_URL),
						maskmap_tex_params, /*is terrain map=*/true, worker_allocator, texture_loaded_msg_allocator, opengl_upload_thread, getMaxTextureDim()), 
					/*max_dist_for_ob_lod_level=*/std::numeric_limits<float>::max(), /*importance_factor=*/1.f);

			if(!section_spec.tree_mask_map_URL.empty() && this->resource_manager->isFileForURLPresent(section_spec.tree_mask_map_URL))
				load_item_queue.enqueueItem(LoadItemQueueKey(section_spec.tree_mask_map_URL, LoadItemQueueKey::Type_Texture), centroid_ws, aabb_ws_longest_len, 
					new LoadTextureTask(opengl_engine, resource_manager, &this->msg_queue, path_section.tree_mask_map_path, this->resource_manager->getOrCreateResourceForURL(section_spec.tree_mask_map_URL), 
						maskmap_tex_params, /*is terrain map=*/true, worker_allocator, texture_loaded_msg_allocator, opengl_upload_thread, getMaxTextureDim()), 
					/*max_dist_for_ob_lod_level=*/std::numeric_limits<float>::max(), /*importance_factor=*/1.f);
		}

		for(int i=0; i<4; ++i)
		{
			if(i == 0) // TEMP: don't load detail colour + height map 0 (rock), as it's not used currently in the terrain shader (see phong_frag_shader.glsl #if TERRAIN section)
				continue; 

			if(!use_detail_col_map_URLs[i].empty() && this->resource_manager->isFileForURLPresent(use_detail_col_map_URLs[i]))
				load_item_queue.enqueueItem(LoadItemQueueKey(use_detail_col_map_URLs[i], LoadItemQueueKey::Type_Texture), Vec4f(0,0,0,1), aabb_ws_longest_len, 
					new LoadTextureTask(opengl_engine, resource_manager, &this->msg_queue, path_spec.detail_col_map_paths[i], this->resource_manager->getOrCreateResourceForURL(use_detail_col_map_URLs[i]), 
						detail_colourmap_tex_params, /*is terrain map=*/true, worker_allocator, texture_loaded_msg_allocator, opengl_upload_thread, getMaxTextureDim()), 
					/*max_dist_for_ob_lod_level=*/std::numeric_limits<float>::max(), /*importance_factor=*/1.f);

			if(!use_detail_height_map_URLs[i].empty() && this->resource_manager->isFileForURLPresent(use_detail_height_map_URLs[i]))
				load_item_queue.enqueueItem(LoadItemQueueKey(use_detail_height_map_URLs[i], LoadItemQueueKey::Type_Texture), Vec4f(0,0,0,1), aabb_ws_longest_len, 
					new LoadTextureTask(opengl_engine, resource_manager, &this->msg_queue, path_spec.detail_height_map_paths[i], this->resource_manager->getOrCreateResourceForURL(use_detail_height_map_URLs[i]), 
						heightmap_tex_params, /*is terrain map=*/true, worker_allocator, texture_loaded_msg_allocator, opengl_upload_thread, getMaxTextureDim()), 
					/*max_dist_for_ob_lod_level=*/std::numeric_limits<float>::max(), /*importance_factor=*/1.f);

			if(!use_detail_normal_map_URLs[i].empty() && this->resource_manager->isFileForURLPresent(use_detail_normal_map_URLs[i]))
				load_item_queue.enqueueItem(LoadItemQueueKey(use_detail_normal_map_URLs[i], LoadItemQueueKey::Type_Texture), Vec4f(0,0,0,1), aabb_ws_longest_len,
					new LoadTextureTask(opengl_engine, resource_manager, &this->msg_queue, path_spec.detail_normal_map_paths[i], this->resource_manager->getOrCreateResourceForURL(use_detail_normal_map_URLs[i]),
						detail_normal_map_tex_params, /*is terrain map=*/true, worker_allocator, texture_loaded_msg_allocator, opengl_upload_thread, getMaxTextureDim()),
					/*max_dist_for_ob_lod_level=*/std::numeric_limits<float>::max(), /*importance_factor=*/1.f);
		}
		//--------------------------------------------------------------------------------------------------------------------------------


		terrain_system = new TerrainSystem();
		terrain_system->init(path_spec, this->base_dir_path, opengl_engine.ptr(), this->physics_world.ptr(), biome_manager, this->cam_controller.getPosition(), &this->model_and_texture_loader_task_manager, stack_allocator, &this->msg_queue, low_memory_mode);
	}

#if 0
	// Trace some rays against the ground, in order to test terrain physics.  Place a sphere where the rays intersect the ground.
	if(!done_terrain_test && total_timer.elapsed() > 6)
	{
		for(int x=0; x<100; ++x)
		for(int y=0; y<100; ++y)
		{
			float px = -500.f + x * 10;
			float py = -500.f + y * 10;
			RayTraceResult results;
			physics_world->traceRay(Vec4f(px,py,500,1), Vec4f(0,0,-1,0), 10000.f, results);

			GLObjectRef ob = opengl_engine->makeSphereObject(0.02f, Colour4f(1,0,0,1));
			ob->ob_to_world_matrix = Matrix4f::translationMatrix(Vec4f(px,py,500,1) + Vec4f(0,0,-1,0) * results.hitdist_ws) *  Matrix4f::uniformScaleMatrix(0.3f);
			opengl_engine->addObject(ob);
		}

		done_terrain_test = true;
	}
#endif
}


void GUIClient::reloadShaders()
{
	try
	{
		makeShaders();
	
		// Assign new portal shader to portal objects
		{
			Lock lock(this->world_state->mutex);

			for(auto it = this->world_state->objects.valuesBegin(); it != this->world_state->objects.valuesEnd(); ++it)
			{
				WorldObject* ob = it.getValue().ptr();
				if(ob->isPortal() && ob->opengl_engine_ob)
				{
					ob->opengl_engine_ob->materials[3].shader_prog = this->portal_shader_prog;
					opengl_engine->objectMaterialsUpdated(*ob->opengl_engine_ob);
				}
			}
		}
	}
	catch(glare::Exception& e)
	{
		conPrint("Error while reloading shaders: " + e.what());
	}
}


void GUIClient::performGestureClicked(const std::string& gesture_name, const URLString& anim_resource_URL, uint32 gesture_flags)
{
	performGestureOnOurAvatar(gesture_name, anim_resource_URL, gesture_flags, world_state->getCurrentGlobalTime());
}


void GUIClient::stopGesture()
{
	const double cur_time = Clock::getTimeSinceInit(); // Used for animation, interpolation etc..

	{
		WorldStateLock lock(this->world_state->mutex);
		Avatar* av = getOurAvatar(lock);
		if(av)
			av->graphics.stopGesture(cur_time/*, gesture_name*/);
	}

	// Send AvatarStopGesture message
	if(sent_perform_gesture_without_stop_gesture) // Make sure we don't spam AvatarStopGesture messages.
	{
		MessageUtils::initPacket(scratch_packet, Protocol::AvatarStopGesture);
		writeToStream(this->client_avatar_uid, scratch_packet);

		enqueueMessageToSend(*this->client_thread, scratch_packet);

		sent_perform_gesture_without_stop_gesture = false;
	}
}


void GUIClient::stopGestureClicked(const std::string& gesture_name)
{
	stopGesture();
}


void GUIClient::performGestureOnOurAvatar(const std::string& gesture_name, const URLString& anim_resource_URL, uint32 gesture_flags, double global_start_time)
{
	const double cur_time = Clock::getTimeSinceInit(); // Used for animation, interpolation etc..

	const double cur_global_time = world_state->getCurrentGlobalTime();

	// Change camera view to third person if it's not already, so we can see the gesture
	ui_interface->enableThirdPersonCameraIfNotAlreadyEnabled();

	if(resource_manager->isFileForURLPresent(anim_resource_URL))
	{
		WorldStateLock lock(this->world_state->mutex);
		Avatar* av = getOurAvatar(lock);
		if(av)
		{
			// Sync playback.
			// Consider at some time t, 10 seconds from now:
			// t = cur_time + 10
			// and global_start_time = 100, cur_global_time = 105 (e.g. anim was started 5 secs ago by another user)
			// then time_in_anim = t + use_time_offset = (cur_time + 10) + (-cur_time + (cur_global_time - global_start_time))
			// = 10 + (105 - 100) = 10 + 5 = 15
			const double time_offset = cur_global_time - global_start_time;

			av->performGesture(cur_time, gesture_name, anim_resource_URL, gesture_flags, global_start_time, time_offset, animation_manager, *resource_manager);
		}
	}
	else
	{
		// Start downloading the animation resource.
		{
			DownloadingResourceInfo info;
			info.pos = cam_controller.getPosition();
			info.size_factor = LoadItemQueueItem::sizeFactorForAABBWS(2.f, /*importance_factor=*/1.f);
			info.used_by_other = true;
			startDownloadingResource(anim_resource_URL, /*centroid_ws=*/cam_controller.getPosition().toVec4fPoint(), 2.f, info);
		}

		// Set a variable on the avatar so we know to start playing the gesture when the animation file is downloaded.
		{
			WorldStateLock lock(this->world_state->mutex);
			Avatar* av = getOurAvatar(lock);
			if(av)
				av->setPendingGesture(gesture_name, anim_resource_URL, gesture_flags, cur_global_time);
		}
	}

	// Send AvatarPerformGesture message
	{
		MessageUtils::initPacket(scratch_packet, Protocol::AvatarPerformGesture);
		writeToStream(this->client_avatar_uid, scratch_packet);
		scratch_packet.writeStringLengthFirst(gesture_name);
		scratch_packet.writeStringLengthFirst(anim_resource_URL);
		scratch_packet.writeUInt32(gesture_flags);
		scratch_packet.writeDouble(global_start_time);

		enqueueMessageToSend(*this->client_thread, scratch_packet);
	}
	sent_perform_gesture_without_stop_gesture = true;
}


void GUIClient::setSelfieModeEnabled(bool enabled)
{
	const double cur_time = Clock::getTimeSinceInit(); // Used for animation, interpolation etc..
	this->cam_controller.setSelfieModeEnabled(cur_time, enabled);

	if(enabled)
	{
		// Enable third-person camera view if not already enabled.
		ui_interface->enableThirdPersonCameraIfNotAlreadyEnabled();
	}
}


void GUIClient::setPhotoModeEnabled(bool enabled)
{
	if(enabled)
	{
		this->photo_mode_ui = new PhotoModeUI(this, gl_ui, this->settings);
	}
	else
	{
		if(this->photo_mode_ui)
			this->photo_mode_ui->resetControlsToNonPhotoModeDefaults();
		this->photo_mode_ui = nullptr;
	}

	this->gesture_ui.setPhotoModeEnabledUIState(enabled);
}


void GUIClient::setMicForVoiceChatEnabled(bool enabled)
{
	if(enabled)
	{
		if(mic_read_thread_manager.getNumThreads() == 0)
		{
			try
			{
				Reference<glare::MicReadThread> mic_read_thread = new glare::MicReadThread(&this->msg_queue, this->udp_socket, this->client_avatar_uid, server_hostname, server_UDP_port,
					settings->getStringValue("setting/input_device_name", "Default"), //MainOptionsDialog::getInputDeviceName(settings),
					settings->getIntValue("setting/input_scale_factor_name", /*default val=*/100) * 0.01f, // NOTE: stored in percent in settings //MainOptionsDialog::getInputScaleFactor(settings), // input_vol_scale_factor
					&mic_read_status
				);
				mic_read_thread_manager.addThread(mic_read_thread);
			}
			catch(glare::Exception& e)
			{
				showInfoNotification("Failed to enable microphone input: " + e.what());
			}
		}
	}
	else
	{
		if(mic_read_thread_manager.getNumThreads() > 0)
		{
			mic_read_thread_manager.killThreadsNonBlocking();
		}
	}
}


void GUIClient::createImageObject(const std::string& local_image_path)
{
	Reference<Map2D> im = ImageDecoding::decodeImage(base_dir_path, local_image_path);

	createImageObjectForWidthAndHeight(local_image_path, (int)im->getMapWidth(), (int)im->getMapHeight(),
		LODGeneration::textureHasAlphaChannel(local_image_path, im) // has alpha
	);
}


// A model path has been drag-and-dropped or pasted.
void GUIClient::createModelObject(const std::string& local_model_path)
{
	const Vec3d ob_pos = cam_controller.getFirstPersonPosition() + cam_controller.getForwardsVec() * 2.0f;

	// Check permissions
	bool ob_pos_in_parcel;
	const bool have_creation_perms = haveParcelObjectCreatePermissions(ob_pos, ob_pos_in_parcel);
	if(!have_creation_perms)
	{
		if(ob_pos_in_parcel)
			showErrorNotification("You do not have write permissions, and are not an admin for this parcel.");
		else
			showErrorNotification("You can only create objects in a parcel that you have write permissions for.");
		return;
	}

	// NOTE: for a .sog Gaussian splat cloud this returns a null gl_ob and batched_mesh, with axis/angle set to the SOG
	// z-up correction.  createObject() then takes its .sog branch and reads the bounds out of the file.
	ModelLoading::MakeGLObjectResults results;
	ModelLoading::makeGLObjectForModelFile(*opengl_engine, *opengl_engine->vert_buf_allocator, worker_allocator.ptr(), local_model_path, /*do_opengl_stuff=*/false,
		results
	);

	const Vec3d adjusted_ob_pos = ob_pos;

	createObject(
		local_model_path, // mesh path
		results.batched_mesh,
		false, // loaded_mesh_is_image_cube
		results.voxels.voxels,
		adjusted_ob_pos,
		results.scale,
		results.axis,
		results.angle,
		results.materials
	);
}


void GUIClient::createImageObjectForWidthAndHeight(const std::string& local_image_path, int w, int h, bool has_alpha)
{
	// NOTE: adapted from AddObjectDialog::makeMeshForWidthAndHeight()

	BatchedMeshRef batched_mesh;
	std::vector<WorldMaterialRef> world_materials;
	Vec3f scale;
	GLObjectRef gl_ob = ModelLoading::makeImageCube(*opengl_engine, *opengl_engine->vert_buf_allocator, local_image_path, w, h, batched_mesh, world_materials, scale);

	WorldObjectRef new_world_object = new WorldObject();
	new_world_object->materials = world_materials;
	new_world_object->scale = scale;


	const float ob_cam_right_translation = -scale.x/2;
	const float ob_cam_up_translation    = -scale.z/2;

	const Vec3d ob_pos = cam_controller.getFirstPersonPosition() + cam_controller.getForwardsVec() * 2.0f + 
		cam_controller.getRightVec() * ob_cam_right_translation + cam_controller.getUpVec() * ob_cam_up_translation; // Centre object in front of camera

	// Check permissions
	bool ob_pos_in_parcel;
	const bool have_creation_perms = haveParcelObjectCreatePermissions(ob_pos, ob_pos_in_parcel);
	if(!have_creation_perms)
	{
		if(ob_pos_in_parcel)
			showErrorNotification("You do not have write permissions, and are not an admin for this parcel.");
		else
			showErrorNotification("You can only create objects in a parcel that you have write permissions for.");
		return;
	}
	
	new_world_object->pos = ob_pos;
	new_world_object->axis = Vec3f(0,0,1);
	new_world_object->angle = Maths::roundToMultipleFloating((float)cam_controller.getAngles().x - Maths::pi_2<float>(), Maths::pi_4<float>()); // Round to nearest 45 degree angle, facing camera.

	new_world_object->setAABBOS(batched_mesh->aabb_os);

	new_world_object->model_url = "image_cube_5438347426447337425.bmesh";

	BitUtils::setOrZeroBit(new_world_object->materials[0]->flags, WorldMaterial::COLOUR_TEX_HAS_ALPHA_FLAG, has_alpha); // Set COLOUR_TEX_HAS_ALPHA_FLAG flag

	// Copy all dependencies (textures etc..) to resources dir.  UploadResourceThread will read from here.
	WorldObject::GetDependencyOptions options;
	options.tex_format_prefs = TextureFormatPreferences(/*use_basis=*/false, /*use_bc13_ktx2=*/false); // Server will want the original non-basis textures.
	options.include_lightmaps = false;
	options.get_optimised_mesh = false; // Server will want the original unoptimised mesh.
	DependencyURLSet paths;
	new_world_object->getDependencyURLSet(/*ob_lod_level=*/0, options, paths);
	for(auto it = paths.begin(); it != paths.end(); ++it)
	{
		const URLString& path = it->URL;
		if(FileUtils::fileExists(path))
		{
			const uint64 hash = FileChecksum::fileChecksum(path);
			const URLString resource_URL = ResourceManager::URLForPathAndHash(toStdString(path), hash);
			resource_manager->copyLocalFileToResourceDir(toStdString(path), resource_URL);
		}
	}

	// Convert texture paths on the object to URLs
	new_world_object->convertLocalPathsToURLS(*resource_manager);

	// Send CreateObject message to server
	new_world_object->uid = UID(nextCreateObjectToken()); // UID will be set by the server. Send a token which we will receive back in a CreateObjectResponse msg, allowing us to select the object.
	MessageUtils::initPacket(scratch_packet, Protocol::CreateObject);
	new_world_object->writeToNetworkStream(scratch_packet);
	enqueueMessageToSend(*client_thread, scratch_packet);

	showInfoNotification("Object created.");
}


// On Mac laptops, the delete key sends a Key_Backspace keycode for some reason.  So check for that as well.
static bool keyIsDeleteKey(int keycode)
{
#if defined(OSX)
	return 
		keycode == Key::Key_Backspace || 
		keycode == Key::Key_Delete;
#else
	return keycode == Key::Key_Delete;
#endif
}


// E.g. 'E' key was pressed, or gamepad A button was pressed.
// if use_mouse_cursor is false, use crosshair as cursor instead.
void GUIClient::useActionTriggered(bool use_mouse_cursor)
{
	const Vec2i widget_pos = use_mouse_cursor ? ui_interface->getMouseCursorWidgetPos() : Vec2i(opengl_engine->getViewPortWidth() / 2, opengl_engine->getViewPortHeight() / 2);
	useActionTriggeredAtPos(widget_pos);
}


// Use object at the given viewport pixel position (or get up from seat / exit vehicle if currently in one).
void GUIClient::useActionTriggeredAtPos(const Vec2i& widget_pos)
{
	// If we are sitting on a seat, get up from it
	if(seat_sitting_on)
	{
		WorldStateLock lock(world_state->mutex);

		WorldObjectRef seat_ob = seat_sitting_on;

		seat_sitting_on = nullptr; // Clear the currently_sitting_on_seat reference

		// Set standing physics shape
		player_physics.setStandingShape(*physics_world);

		// Get up position - move player slightly to the side of the seat
		const Matrix4f ob_to_world = obToWorldMatrix(*seat_ob);
		const Vec4f seat_right_ws = ob_to_world * Vec4f(1,0,0,0); // Right direction in world space
		const Vec4f seat_pos_ws = ob_to_world * Vec4f(0,0,0,1); // Seat position in world space

		Vec4f new_player_pos = seat_pos_ws + normalise(seat_right_ws) * 1.0f + Vec4f(0,0,1.7f,0); // Move to the right and up
		new_player_pos[2] = myMax(new_player_pos[2], 1.67f); // Make sure above ground

		player_physics.setEyePosition(Vec3d(new_player_pos), /*linear vel=*/Vec4f(0,0,0,0));

		// Send AvatarGotUpFromSeat message to server
		MessageUtils::initPacket(scratch_packet, Protocol::AvatarGotUpFromSeat);
		writeToStream(this->client_avatar_uid, scratch_packet);
		enqueueMessageToSend(*this->client_thread, scratch_packet);

		return;
	}

	// If we are controlling a vehicle, exit it
	if(vehicle_controller_inside.nonNull())
	{
		const Vec4f vehicle_eyepos = vehicle_controller_inside->getFirstPersonCamPos(*this->physics_world, this->cur_seat_index, /*use_smoothed_network_transform=*/false);
		const Vec4f vehicle_linear_vel = vehicle_controller_inside->getLinearVel(*this->physics_world);

		const Vec4f vehicle_right_ws = vehicle_controller_inside->getSeatToWorldTransformNoScale(*this->physics_world, this->cur_seat_index, /*use_smoothed_network_transform=*/false) * Vec4f(1,0,0,0);
		const Vec4f vehicle_centre_ws = vehicle_controller_inside->getBodyTransform(*this->physics_world) * Vec4f(0,0,0,1);

		// Work out if we are in a left or right seat
		const float right_dist = dot(vehicle_eyepos - vehicle_centre_ws, vehicle_right_ws);
		const float right_side_sign = Maths::sign(right_dist);

		const Vec4f exit_dir_ws = vehicle_right_ws * right_side_sign;

		vehicle_controller_inside->userExitedVehicle(this->cur_seat_index);
			
		// Execute event handlers in any scripts that are listening for the onUserExitedVehicle event from this object.
		{
			WorldStateLock lock(world_state->mutex);
			WorldObject* vehicle_ob = vehicle_controller_inside->getControlledObject();
			if(vehicle_ob->event_handlers)
				vehicle_ob->event_handlers->executeOnUserExitedVehicleHandlers(this->client_avatar_uid, vehicle_ob->uid, lock);
		}

		vehicle_controller_inside = NULL; // Null out vehicle_controller_inside reference.  Note that the controller will still exist and be referenced from vehicle_controllers.

		const Vec4f new_player_pos = vehicle_eyepos + exit_dir_ws + Vec4f(0,0,0.5f,0); // Position upwards a little to make sure above ground for low-lying vehicle seats.

		player_physics.setEyePosition(Vec3d(new_player_pos), /*linear vel=*/vehicle_linear_vel + Vec4f(0,0,1.5f,0)); // Add a slight upwards velocity (jumping out)

		player_physics.setStandingShape(*physics_world);


		// Send AvatarExitedVehicle message to server
		MessageUtils::initPacket(scratch_packet, Protocol::AvatarExitedVehicle);
		writeToStream(this->client_avatar_uid, scratch_packet);
		enqueueMessageToSend(*this->client_thread, scratch_packet);

		return;
	}
	else if(this->physics_world.nonNull())
	{
		WorldStateLock lock(world_state->mutex);

		// conPrint("glWidgetKeyPressed: widget_pos: " + toString(widget_pos.x()) + ", " + toString(widget_pos.y()));

		// Trace ray through scene
		const Vec4f origin = this->cam_controller.getPosition().toVec4fPoint();
		const Vec4f dir = getDirForPixelTrace(widget_pos.x, widget_pos.y);

		RayTraceResult results;
		this->physics_world->traceRay(origin, dir, /*max_t=*/1.0e5f, /*ignore body id=*/JPH::BodyID(), results);

		if(results.hit_object)
		{
			if(results.hit_object->userdata && results.hit_object->userdata_type == 0) // If we hit an object:
			{
				WorldObject* ob = static_cast<WorldObject*>(results.hit_object->userdata);

				// Handle gear item pickup
				if(ob->object_type == WorldObject::ObjectType_GearItem)
				{
					MessageUtils::initPacket(scratch_packet, Protocol::PickUpGearItem);
					writeToStream(ob->uid, scratch_packet);
					enqueueMessageToSend(*this->client_thread, scratch_packet);

					// Get updated gear list
					MessageUtils::initPacket(scratch_packet, Protocol::QueryUserGear);
					enqueueMessageToSend(*client_thread, scratch_packet);
					return;
				}

				// Handle seat interaction
				if(ob->object_type == WorldObject::ObjectType_Seat)
				{
					// Try to sit on the seat
					if(this->seat_sitting_on.isNull() && !isAvatarSittingOnSeat(*ob)) // If not currently sitting on any seat and no other avatar sitting on the hit seat:
					{
						// Sit on the seat
						this->seat_sitting_on = ob;

						// Set sitting physics shape
						player_physics.setSittingShape(*physics_world);

						// Send AvatarSatOnSeat message to server
						MessageUtils::initPacket(scratch_packet, Protocol::AvatarSatOnSeat);
						writeToStream(this->client_avatar_uid, scratch_packet);
						writeToStream(ob->uid, scratch_packet); // Write seat object UID
						enqueueMessageToSend(*this->client_thread, scratch_packet);
					}

					return;
				}

				if(ob->vehicle_script.nonNull() && ob->physics_object.nonNull())
				{
					if(ob->isDynamic()) // Make sure object is dynamic, which is needed for vehicles
					{
						if(vehicle_controller_inside.isNull()) // If we are not in a vehicle already:
						{
							// Try to enter the vehicle.
							const Vec4f up_z_up(0,0,1,0);
							const Vec4f bike_up_os = ob->vehicle_script->getZUpToModelSpaceTransform() * up_z_up;
							const Vec4f bike_up_ws = normalise(obToWorldMatrix(*ob) * bike_up_os);
							const bool upright = dot(bike_up_ws, up_z_up) > 0.5f;

							// See if there are any spare seats
							int free_seat_index = -1;
							for(size_t z=0; z<ob->vehicle_script->settings->seat_settings.size(); ++z)
							{
								if(!doesVehicleHaveAvatarInSeat(*ob, (uint32)z))
								{
									free_seat_index = (int)z;
									break;
								}
							}

							Reference<VehiclePhysics> controller_for_ob;
							if((ob->vehicle_script->isRightable() && !upright) || (free_seat_index >= 0)) // If we want to have a vehicle controller (for righting vehicle or entering it)
							{
								// If there is not a controller already existing that is controlling the hit object, create the vehicle controller based on the script:
								const auto controller_res = vehicle_controllers.find(ob);
								if(controller_res == vehicle_controllers.end()) // If there is not a vehicle controller for this object yet:
								{
									controller_for_ob = createVehicleControllerForScript(ob);
									vehicle_controllers.insert(std::make_pair(ob, controller_for_ob));
								}
								else // Else if there is already a vehicle controller for this object:
								{
									controller_for_ob = controller_res->second;
								}
							}


							if(!ob->vehicle_script->isRightable() || upright)
							{
								if(free_seat_index == -1) // If we did not find an empty seat:
									showInfoNotification("Vehicle is full, cannot enter");
								else
								{
									// Enter vehicle
									runtimeCheck(controller_for_ob.nonNull()); // Should have been created above if was null, as free_seat_index >= 0
										
									this->cur_seat_index = (uint32)free_seat_index;
										
									this->vehicle_controller_inside = controller_for_ob;
									this->vehicle_controller_inside->userEnteredVehicle(/*seat index=*/free_seat_index);
								
									if(free_seat_index == 0) // If taking driver's seat:
										takePhysicsOwnershipOfObject(*ob, world_state->getCurrentGlobalTime());

									player_physics.setSittingShape(*physics_world);

									// Execute event handlers in any scripts that are listening for the onUserEnteredVehicle event from this object.
									if(ob->event_handlers)
										ob->event_handlers->executeOnUserEnteredVehicleHandlers(this->client_avatar_uid, ob->uid, lock);

									// Send AvatarEnteredVehicle message to server
									MessageUtils::initPacket(scratch_packet, Protocol::AvatarEnteredVehicle);
									writeToStream(this->client_avatar_uid, scratch_packet);
									writeToStream(ob->uid, scratch_packet); // Write vehicle object UID
									scratch_packet.writeUInt32((uint32)free_seat_index); // Seat index.
									scratch_packet.writeUInt32(0); // Write flags.  Don't set renewal bit.
									enqueueMessageToSend(*this->client_thread, scratch_packet);
								}
							}
							else // Else if vehicle is not upright:
							{
								runtimeCheck(controller_for_ob.nonNull()); // Should have been created above if was null, as upright == false.
								controller_for_ob->startRightingVehicle();
							}

							return;
						}
					}
					else // else if !ob->isDyanmic():
					{
						showErrorNotification("Object dynamic checkbox must be checked to drive");
					}
				}

				if(!ob->target_url.empty() && !ob->isPortal()) // And the object has a target URL: (and is not a portal; portals should be walked through, not E-pressed)
				{
					// If the mouse-overed ob is currently selected, and is editable, don't show the hyperlink, because 'E' is the key to pick up the object.
					const bool selected_editable_ob = ob->is_selected && objectModificationAllowed(*ob);

					if(!selected_editable_ob)
					{
						const std::string url = ob->target_url;
						if(StringUtils::containsString(url, "://"))
						{
							// URL already has protocol prefix
							const std::string protocol = url.substr(0, url.find("://", 0));
							if(protocol == "http" || protocol == "https")
							{
								ui_interface->openURL(url);
							}
							else if(protocol == "sub")
							{
								visitSubURL(url);
							}
							else
							{
								// Don't open this URL, might be something potentially unsafe like a file on disk
								ui_interface->showPlainTextMessageBox("", "This URL is potentially unsafe and will not be opened.");
							}
						}
						else
						{
							ui_interface->openURL("http://" + url);
						}

						return;
					}
				}

				// If the object has scripts that have an onUserUsedObject event handler for the object, send a UserUsedObjectMessage to the server
				// So the script event handler can be run
				if(ob->event_handlers && ob->event_handlers->onUserUsedObject_handlers.nonEmpty())
				{
					// Execute any event handlers
					ob->event_handlers->executeOnUserUsedObjectHandlers(/*avatar_uid=*/this->client_avatar_uid, ob->uid, lock);

					// Make message packet and enqueue to send to execute event handler on server as well
					MessageUtils::initPacket(scratch_packet, Protocol::UserUsedObjectMessage);
					writeToStream(ob->uid, scratch_packet);
					enqueueMessageToSend(*client_thread, scratch_packet);
				}
			} // end if(hit object)
			else if(results.hit_object->userdata && results.hit_object->userdata_type == 3) // else if we hit an avatar:
			{
				const Avatar* hit_avatar = (const Avatar*)results.hit_object->userdata;

				if(hit_avatar && !hit_avatar->current_gesture_name.empty()) // If the avatar is performing a gesture:
				{
					// Perform the same gesture on our avatar
					performGestureOnOurAvatar(hit_avatar->current_gesture_name, hit_avatar->current_gesture_URL, 
						hit_avatar->current_gesture_flags,
						hit_avatar->current_gesture_start_global_time);
				}
			}
		}
	}
}


void GUIClient::loginButtonClicked()
{
	ui_interface->loginButtonClicked();
}


void GUIClient::signupButtonClicked()
{
	ui_interface->signUpButtonClicked();
}


void GUIClient::loggedInButtonClicked()
{
	ui_interface->loggedInButtonClicked();
}


std::string GUIClient::getCurrentWebClientURLPath() const
{
	std::string url_path = "/visit";

	if(!this->server_worldname.empty()) // Append world if != empty string.
	{
		url_path += "/";
		url_path += URLUtils::URLEscapeWorldName(this->server_worldname);
	}

	url_path += "?";

	const Vec3d pos = this->cam_controller.getFirstPersonPosition();

	const double heading_deg = Maths::doubleMod(::radToDegree(this->cam_controller.getAngles().x), 360.0);

	// Use two decimal places for z coordinate so that when spawning, with gravity enabled initially, we have sufficient vertical resolution to be detected as on ground, so flying animation doesn't play.
	url_path += "x=";
	url_path += doubleToStringNDecimalPlaces(pos.x, 1);
	url_path += "&y=";
	url_path += doubleToStringNDecimalPlaces(pos.y, 1);
	url_path += "&z=";
	url_path += doubleToStringNDecimalPlaces(pos.z, 2);
	url_path += "&heading=";
	url_path += doubleToStringNDecimalPlaces(heading_deg, 1);

	// If the original URL had an explicit sun angle in it, keep it.
	if(this->last_url_parse_results.parsed_sun_azimuth_angle)
		url_path += "&sun_azimuth_angle=" + doubleToStringNDecimalPlaces(this->last_url_parse_results.sun_azimuth_angle, 1);
	if(this->last_url_parse_results.parsed_sun_vert_angle)
		url_path += "&sun_vert_angle=" + doubleToStringNDecimalPlaces(this->last_url_parse_results.sun_vert_angle, 1);
	if(this->last_url_parse_results.parsed_low_memory)
		url_path += "&low_memory=" + std::string(this->last_url_parse_results.low_memory ? "1" : "0");
	if(this->last_url_parse_results.parsed_imgui)
		url_path += "&imgui=" + std::string(this->last_url_parse_results.imgui ? "1" : "0");

	return url_path;
}


std::string GUIClient::getCurrentURL() const
{
	const double heading_deg = Maths::doubleMod(::radToDegree(cam_controller.getAngles().x), 360.0);

	return makeURL(server_hostname, server_worldname, cam_controller.getFirstPersonPosition(), heading_deg);
}


// e.g. user pressed Back button
void GUIClient::goBack()
{
	if(!navigation_stack.empty())
	{
		const std::string URL = navigation_stack.back();
		navigation_stack.pop_back();

		visitSubURL(URL, /*push_prev_URL_on_nav_stack=*/false);
	}
}


void GUIClient::gestureSettingsChanged(const GestureSettings& new_gesture_settings)
{
	// Send UserGestureSettingsChanged message to server
	MessageUtils::initPacket(scratch_packet, Protocol::UserGestureSettingsChanged);
	new_gesture_settings.writeToStream(scratch_packet);
	enqueueMessageToSend(*client_thread, scratch_packet);


	// Update gesture UI.
	gesture_ui.setCurrentGestureSettings(new_gesture_settings);
}

void GUIClient::openGearInventory()
{
	if(gear_inventory_ui)
	{
		gear_inventory_ui = nullptr; // Close
	}
	else
	{
		gear_inventory_ui = new GearInventoryUI(this, gl_ui);

		// If our avatar model is already loaded, pass it to the inventory for preview.
		if(world_state)
		{
			WorldStateLock lock(world_state->mutex);
			Avatar* av = getOurAvatar(lock);
			if(av && av->graphics.skinned_gl_ob)
				gear_inventory_ui->setAvatarGLObject(av->graphics, av->graphics.skinned_gl_ob, av->avatar_settings.pre_ob_to_world_matrix);
		}

		// Populate equipped panel
		gear_inventory_ui->setEquippedGear(this->logged_in_equipped_gear);

		// Ask the server for the full owned-gear list (response populates the All Gear panel).
		conPrint("Gear inventory opened, sending QueryUserGear.");
		MessageUtils::initPacket(scratch_packet, Protocol::QueryUserGear);
		enqueueMessageToSend(*client_thread, scratch_packet);
	}
}


void GUIClient::convertSelectedObjectToGearItem()
{
	const WorldObjectRef selected_ob = getSingleSelectedOb();
	if(selected_ob)
	{
		URLString use_model_url = selected_ob->model_url;

		// If selected ob is a voxels object, convert the voxels to a .subvox file and add the .subvox file to resource system first.
		if(selected_ob->getCompressedVoxels())
		{
			SubVoxVoxelGroup group;
			selected_ob->decompressVoxels();
			const VoxelGroup& src_group = selected_ob->getDecompressedVoxelGroup();
			group.voxels.resize(src_group.voxels.size());
			for(size_t i=0; i<src_group.voxels.size(); ++i)
				group.voxels[i] = SubVoxVoxel(src_group.voxels[i].pos, src_group.voxels[i].mat_index);


			const std::string subvox_path = PlatformUtils::getTempDirPath() + "/temp.subvox";

			FormatDecoderSubVox::writeSubVoxFile(subvox_path, group);

			// Compute hash over model
			const uint64 model_hash = FileChecksum::fileChecksum(subvox_path);

			const std::string original_filename = "voxels";//FileUtils::getFilename(local_model_path); // Use the original filename, not 'temp.igmesh'.
			const URLString subvox_URL = ResourceManager::URLForNameAndExtensionAndHash(original_filename, "subvox", model_hash); // ResourceManager::URLForPathAndHash(igmesh_disk_path, model_hash);

			// Copy model to local resources dir.  UploadResourceThread will read from here.
			resource_manager->copyLocalFileToResourceDir(subvox_path, subvox_URL);

			use_model_url = subvox_URL;
		}



		GearItemRef item = new GearItem();

		// Id will be set by server.
		item->creator_id = logged_in_user_id;
		item->owner_id = logged_in_user_id;
		item->model_url = use_model_url;
		item->materials = selected_ob->materials;
		item->bone_name = "LeftHand";
		item->translation = Vec3f(0.f);
		item->axis = Vec3f(0,0,1);
		item->angle = 0.f;
		item->scale = selected_ob->scale;
		item->name = "New gear item";
		item->aabb_os_min = Vec3f(selected_ob->getAABBOS().min_);
		item->aabb_os_max = Vec3f(selected_ob->getAABBOS().max_);

		MessageUtils::initPacket(scratch_packet, Protocol::CreateGearItem);
		item->writeToStream(scratch_packet);
		enqueueMessageToSend(*client_thread, scratch_packet);
	}
	else
	{
		showErrorNotification("Please select an object first");
	}
}


// The user clicked on an unequipped gear item, so equip it.
void GUIClient::equipGearItem(const GearItemRef& item)
{
	conPrint("Equipping gear item: id=" + item->id.toString() + " name='" + item->name + "'");

	// Don't equip if already equipped
	for(const GearItemRef& g : logged_in_equipped_gear.items)
		if(g->id == item->id)
			return;

	// Append to equipped gear
	logged_in_equipped_gear.items.push_back(item);

	// Update avatar in world state and trigger graphics reload
	{
		WorldStateLock lock(world_state->mutex);
		Avatar* avatar = getOurAvatar(lock);
		if(avatar)
		{
			avatar->equipped_gear.items.push_back(item);
			avatar->graphics.loaded_lod_level = -1; // Force loadModelForAvatar to re-run and load the new gear model
			loadModelForAvatar(avatar);

			// Notify server
			MessageUtils::initPacket(scratch_packet, Protocol::AvatarFullUpdate);
			writeAvatarToNetworkStream(*avatar, scratch_packet);
			enqueueMessageToSend(*client_thread, scratch_packet);
		}
	}

	// Refresh inventory UI
	if(gear_inventory_ui)
		gear_inventory_ui->setEquippedGear(logged_in_equipped_gear);
}


// The user clicked on an equipped gear item, so unequip it.
void GUIClient::unequipGearItem(const GearItemRef& item)
{
	conPrint("Unequipping gear item: id=" + item->id.toString() + " name='" + item->name + "'");

	// Remove from logged_in_equipped_gear
	logged_in_equipped_gear.removeItem(item);

	// Remove from avatar in world state and clean up GL object
	{
		WorldStateLock lock(world_state->mutex);
		Avatar* av = getOurAvatar(lock);
		if(av)
		{
			for(size_t i = 0; i < av->equipped_gear.items.size(); ++i)
			{
				if(av->equipped_gear.items[i]->id == item->id)
				{
					// Remove the GL object from the scene before erasing the slot
					if(i < av->graphics.equipped_gear_graphics.size())
					{
						if(av->graphics.equipped_gear_graphics[i].gear_gl_ob.nonNull())
							opengl_engine->removeObject(av->graphics.equipped_gear_graphics[i].gear_gl_ob);
						av->graphics.equipped_gear_graphics.erase(av->graphics.equipped_gear_graphics.begin() + i);
					}
					av->equipped_gear.items.erase(av->equipped_gear.items.begin() + i);
					break;
				}
			}

			av->graphics.loaded_lod_level = -1; // Force loadModelForAvatar to re-run and load the new gear model
			loadModelForAvatar(av);

			// Notify server
			MessageUtils::initPacket(scratch_packet, Protocol::AvatarFullUpdate);
			writeAvatarToNetworkStream(*av, scratch_packet);
			enqueueMessageToSend(*client_thread, scratch_packet);
		}
	}

	// Refresh inventory UI
	if(gear_inventory_ui)
		gear_inventory_ui->setEquippedGear(logged_in_equipped_gear);
}


void GUIClient::dropGearItem(const GearItemRef& item)
{
	// If currently equipped, unequip first (mirrors equippedGearItemClicked so avatar state stays consistent).
	bool was_equipped = false;
	for(const GearItemRef& g : logged_in_equipped_gear.items)
		if(g->id == item->id) { was_equipped = true; break; }

	if(was_equipped)
		unequipGearItem(item);

	// Drop in front of the camera so the item can fall to the ground under gravity.
	const Vec3d drop_pos = cam_controller.getFirstPersonPosition() + cam_controller.getForwardsVec() * 1.0;

	MessageUtils::initPacket(scratch_packet, Protocol::DropGearItem);
	writeToStream(item->id, scratch_packet);
	writeToStream<double>(drop_pos, scratch_packet);
	enqueueMessageToSend(*client_thread, scratch_packet);

	// Get updated gear list
	MessageUtils::initPacket(scratch_packet, Protocol::QueryUserGear);
	enqueueMessageToSend(*client_thread, scratch_packet);
}


void GUIClient::tryCloneGearItem(const GearItemRef& item)
{
	// Send CloneGearItemInInventory message to server
	MessageUtils::initPacket(scratch_packet, Protocol::CloneGearItemInInventory);
	writeToStream(item->id, scratch_packet);
	enqueueMessageToSend(*client_thread, scratch_packet);

	// Get updated gear list
	MessageUtils::initPacket(scratch_packet, Protocol::QueryUserGear);
	enqueueMessageToSend(*client_thread, scratch_packet);
}


void GUIClient::worldSettingsChangedFromUI(const WorldSettings& new_world_settings)
{
	const bool terrain_changed = !(this->connected_world_settings.terrain_spec == new_world_settings.terrain_spec);

	this->connected_world_settings.copyNetworkStateFrom(new_world_settings);

	// Start a timer to send WorldSettingsUpdate message to server.
	this->world_settings_locally_dirty = true;
	world_settings_local_change_timer.reset();

	// Reload terrain by shutting it down, will be recreated in GUIClient::updateGroundPlane().
	if(terrain_changed)
	{
		if(this->terrain_system)
		{
			terrain_system->shutdown();
			terrain_system = NULL;
		}

		if(physics_world)
		{
			physics_world->setWaterBuoyancyEnabled(BitUtils::isBitSet(this->connected_world_settings.terrain_spec.flags, TerrainSpec::WATER_ENABLED_FLAG));
			const float use_water_z = myClamp(this->connected_world_settings.terrain_spec.water_z, -1.0e8f, 1.0e8f); // Avoid NaNs, Infs etc.
			physics_world->setWaterZ(use_water_z);
		}
	}


	applyWorldSettingsToOpenGLEngine();
}


TerrainEditor* GUIClient::getOrCreateTerrainEditor()
{
	// The editor is tied to a particular terrain system.  If the terrain has been reloaded (e.g. due to a world settings change), any unpublished edits are lost.
	if(terrain_editor && (terrain_editor->getTerrainSystem() != terrain_system.ptr()))
	{
		const bool had_edits = terrain_editor->haveEdits();
		discardTerrainEditor();
		if(had_edits)
			showErrorNotification("The terrain was reloaded, so unpublished terrain mask edits were discarded.");
	}

	if(!terrain_system || !opengl_engine)
		return NULL;

	if(!terrain_editor)
		terrain_editor = new TerrainEditor(opengl_engine.ptr(), terrain_system);

	return terrain_editor.ptr();
}


void GUIClient::discardTerrainEditor()
{
	if(terrain_editor)
	{
		terrain_editor->shutdown();
		terrain_editor = NULL;
	}
}


void GUIClient::setTerrainMaskPaintingEnabled(bool enabled)
{
	if(enabled != terrain_mask_painting_enabled)
	{
		if(enabled)
		{
			std::vector<KeyHelpEntry> entries;
			entries.push_back(KeyHelpEntry("Ctrl + Left drag", "Paint"));
			entries.push_back(KeyHelpEntry("Alt + Left drag", "Erase"));
			entries.push_back(KeyHelpEntry("Ctrl + Z", "Undo stroke"));
			if(key_help_ui)
				key_help_ui->setHelp("terrain_mask_painting", /*title=*/"", entries);
		}
		else
		{
			if(key_help_ui)
				key_help_ui->removeHelp("terrain_mask_painting");
		}
	}

	terrain_mask_painting_enabled = enabled;

	if(!enabled && terrain_editor)
	{
		terrain_editor->finishStroke();
		terrain_editor->hideCursor();
	}
}


void GUIClient::undoTerrainMaskStroke()
{
	TerrainEditor* editor = getOrCreateTerrainEditor();
	if(editor)
		editor->undoStroke();
}


void GUIClient::publishTerrainMaskEdits()
{
	TerrainEditor* editor = getOrCreateTerrainEditor();
	if(!editor || !editor->haveEdits())
	{
		showInfoNotification("There are no terrain mask edits to publish.");
		return;
	}

	if(!connectedToUsersWorldOrGodUser())
	{
		showErrorNotification("You do not have permissions to change the world settings.");
		return;
	}

	editor->finishStroke();

	try
	{
		WorldSettings new_world_settings;
		new_world_settings.copyNetworkStateFrom(this->connected_world_settings);

		editor->publishEdits(*resource_manager, PlatformUtils::getTempDirPath(), new_world_settings.terrain_spec);

		// The terrain will be reloaded with the published maps, so the edits are no longer needed.
		discardTerrainEditor();

		worldSettingsChangedFromUI(new_world_settings);
		ui_interface->updateWorldSettingsUIFromWorldSettings();

		showInfoNotification("Published terrain mask edits.");
	}
	catch(glare::Exception& e)
	{
		showErrorNotification("Failed to publish terrain mask edits: " + e.what());
	}
}


void GUIClient::applyWorldSettingsToOpenGLEngine()
{
	if(opengl_engine)
	{
		const float sun_phi   = this->override_sun_angles ? this->override_sun_phi   : this->connected_world_settings.sun_phi;
		const float sun_theta = this->override_sun_angles ? this->override_sun_theta : this->connected_world_settings.sun_theta;
		const Vec4f sun_dir = Vec4f(std::cos(sun_phi) * sin(sun_theta), std::sin(sun_phi) * sin(sun_theta), cos(sun_theta), 0);
		assert(sun_dir.isUnitLength());
		if(opengl_engine->getSunDir() != sun_dir)
		{
			// Avoid calling setEnvMat if dir not changed as clears env (sky) texture
			OpenGLMaterial env_mat;
			env_mat.tex_matrix = Matrix2f(-1 / Maths::get2Pi<float>(), 0, 0, 1 / Maths::pi<float>());
			//if(opengl_engine->getCurrentScene()->env_ob->materials[0].tex_matrix != env_mat.tex_matrix)
			opengl_engine->setEnvMat(env_mat);

			opengl_engine->setSunDir(sun_dir);
		}

		auto sanitiseA           = [](float value) -> float { return (!isFinite(value)) ? 0.f : myMax(0.f,   value); };
		auto sanitiseScaleHeight = [](float value) -> float { return (!isFinite(value)) ? 1.f : myMax(0.01f, value); };

		opengl_engine->getCurrentScene()->fog_settings.layer_0_A = sanitiseA(this->connected_world_settings.fog_settings.layer_0_A);
		opengl_engine->getCurrentScene()->fog_settings.layer_0_B = 1.f / sanitiseScaleHeight(this->connected_world_settings.fog_settings.layer_0_scale_height);
		opengl_engine->getCurrentScene()->fog_settings.layer_1_A = sanitiseA(this->connected_world_settings.fog_settings.layer_1_A);
		opengl_engine->getCurrentScene()->fog_settings.layer_1_B = 1.f / sanitiseScaleHeight(this->connected_world_settings.fog_settings.layer_1_scale_height);

		opengl_engine->getCurrentScene()->draw_snow = BitUtils::isBitSet(this->connected_world_settings.flags, WorldSettings::SNOW_COVER_FLAG);

		const float turbidity = this->connected_world_settings.water_turbidity;
		opengl_engine->getCurrentScene()->water_turbidity = isFinite(turbidity) ? myClamp(turbidity, 0.f, 1.f) : 0.2f;
	}

	updatePrecipitationEmitter();
}


void GUIClient::updatePrecipitationEmitter()
{
	if(!opengl_engine)
		return;

	if(!BitUtils::isBitSet(connected_world_settings.flags, WorldSettings::PRECIPITATION_ENABLED_FLAG))
	{
		removePrecipitationEmitter();
		return;
	}

	ParticleEmitterSettings emitter_settings = LuaScriptParticles::makeEmitterSettings(connected_world_settings.precipitation_particle_params, cam_controller.getPosition(), /*burst=*/false);
	emitter_settings.wrap = true; // Keep the camera surrounded by particles as it moves.
	emitter_settings.texture = getOrStartLoadingParticleTexture(connected_world_settings.precipitation_particle_params.texture_url, cam_controller.getPosition(), /*ob_uid=*/UID::invalidUID());

	// ParticleRenderer can't change num_particles on an existing emitter, so re-add the emitter if it changed.
	if(precipitation_emitter && (precipitation_emitter->settings.num_particles != emitter_settings.num_particles))
		removePrecipitationEmitter();

	if(precipitation_emitter)
		opengl_engine->getParticleRenderer().updateEmitter(*precipitation_emitter, emitter_settings);
	else
		precipitation_emitter = opengl_engine->getParticleRenderer().addEmitter(emitter_settings);
}


void GUIClient::removePrecipitationEmitter()
{
	if(precipitation_emitter)
	{
		if(opengl_engine)
			opengl_engine->getParticleRenderer().removeEmitter(precipitation_emitter);
		precipitation_emitter = nullptr;
	}
}


class MySSAODebuggingDepthQuerier : public SSAODebugging::DepthQuerier
{
public:
	virtual float depthForPosSS(const Vec2f& pos_ss) // returns positive depth
	{
		const float sensor_width     = gui_client->opengl_engine->getCurrentScene()->use_sensor_width;
		const float sensor_height    = gui_client->opengl_engine->getCurrentScene()->use_sensor_height;
		const float lens_sensor_dist = gui_client->opengl_engine->getCurrentScene()->lens_sensor_dist;

		const Vec4f forwards = gui_client->cam_controller.getForwardsVec().toVec4fVector();
		const Vec4f right = gui_client->cam_controller.getRightVec().toVec4fVector();
		const Vec4f up = gui_client->cam_controller.getUpVec().toVec4fVector();

		//Vec4f trace_dir = gui_client->cam_controller.getForwardsVec().toVec4fVector();
		const float s_x = sensor_width  * (pos_ss.x - 0.5f); // (float)(pixel_pos_x - gl_w/2) / gl_w;  // dist right on sensor from centre of sensor
		const float s_y = sensor_height * (pos_ss.y - 0.5f); // (float)(pixel_pos_y - gl_h/2) / gl_h; // dist down on sensor from centre of sensor

		const float r_x = s_x / lens_sensor_dist;
		const float r_y = s_y / lens_sensor_dist;

		const Vec4f trace_dir = normalise(forwards + right * r_x + up * r_y);

		RayTraceResult results;
		gui_client->physics_world->traceRay(gui_client->cam_controller.getPosition().toVec4fPoint(), trace_dir, 10000.f, JPH::BodyID(), results);
		if(results.hit_object)
			return results.hit_t * dot(trace_dir, gui_client->cam_controller.getForwardsVec().toVec4fVector()); // Adjust from distance to depth
		else
			return 2000000.f;
	}
	
	// Return normal in camera space
	virtual Vec3f normalCSForPosSS(const Vec2f& pos_ss)
	{
		const float sensor_width     = gui_client->opengl_engine->getCurrentScene()->use_sensor_width;
		const float sensor_height    = gui_client->opengl_engine->getCurrentScene()->use_sensor_height;
		const float lens_sensor_dist = gui_client->opengl_engine->getCurrentScene()->lens_sensor_dist;

		const Vec4f forwards = gui_client->cam_controller.getForwardsVec().toVec4fVector();
		const Vec4f right = gui_client->cam_controller.getRightVec().toVec4fVector();
		const Vec4f up = gui_client->cam_controller.getUpVec().toVec4fVector();

		//Vec4f trace_dir = gui_client->cam_controller.getForwardsVec().toVec4fVector();
		const float s_x = sensor_width  * (pos_ss.x - 0.5f); // (float)(pixel_pos_x - gl_w/2) / gl_w;  // dist right on sensor from centre of sensor
		const float s_y = sensor_height * (pos_ss.y - 0.5f); // (float)(pixel_pos_y - gl_h/2) / gl_h; // dist down on sensor from centre of sensor

		const float r_x = s_x / lens_sensor_dist;
		const float r_y = s_y / lens_sensor_dist;

		const Vec4f trace_dir = normalise(forwards + right * r_x + up * r_y);

		RayTraceResult results;
		gui_client->physics_world->traceRay(gui_client->cam_controller.getPosition().toVec4fPoint(), trace_dir, 10000.f, JPH::BodyID(), results);

		return normalise(Vec3f(gui_client->opengl_engine->getCurrentScene()->last_view_matrix * results.hit_normal_ws));
	}
	GUIClient* gui_client;
};


void GUIClient::keyPressed(KeyEvent& e)
{
	if(gl_ui)
		gl_ui->handleKeyPressedEvent(e);
	if(e.accepted)
		return;

	if(gear_inventory_ui)
	{
		gear_inventory_ui->keyPressed(e);
		if(e.accepted)
			return;
	}

	// Update our key-state variables, jump if space was pressed.
	{
		SHIFT_down = BitUtils::isBitSet(e.modifiers, (uint32)Modifiers::Shift);// (e->modifiers() & ShiftModifier);
		CTRL_down  = BitUtils::isBitSet(e.modifiers, (uint32)Modifiers::Ctrl);// (e->modifiers() & ControlModifier);

		if(e.key == Key::Key_Space)
		{
			//if(cam_move_on_key_input_enabled)
			if(ui_interface->isKeyboardCameraMoveEnabled() && !(cam_controller.current_cam_mode == CameraController::CameraMode_FreeCamera))
				player_physics.processJump(this->cam_controller, /*cur time=*/Clock::getTimeSinceInit());
			space_down = true;
		}
		else if(e.key == Key::Key_W)
		{
			W_down = true;
		}
		else if(e.key == Key::Key_S)
		{
			S_down = true;
		}
		else if(e.key == Key::Key_A)
		{
			A_down = true;
		}
		if(e.key == Key::Key_D)
		{
			D_down = true;
		}
		else if(e.key == Key::Key_C)
		{
			C_down = true;
		}
		else if(e.key == Key::Key_Left)
		{
			left_down = true;
		}
		else if(e.key == Key::Key_Right)
		{
			right_down = true;
		}
		else if(e.key == Key::Key_Up)
		{
			up_down = true;
		}
		else if(e.key == Key::Key_Down)
		{
			down_down = true;
		}
		else if(e.key == Key::Key_B)
		{
			B_down = true;
		}
	}


	if(e.key == Key::Key_Escape)
	{
		if(selected_obs.nonEmpty())
			deselectAllObjects();

		if(this->selected_parcel.nonNull())
			deselectParcel();

		unhideUIIfHidden();

		if(video_recorder.isRecording())
			stop_video_recording_requested = true;
	}

	const WorldObjectRef selected_ob = getSingleSelectedOb();
	if(selected_ob.nonNull() && selected_ob->web_view_data.nonNull()) // If we have a single web-view object selected, send keyboard input to it:
	{
		ui_interface->setKeyboardCameraMoveEnabled(false); // We don't want WASD keys etc. to move the camera while we enter text into the webview, so disable camera moving from the keyboard.
		selected_ob->web_view_data->keyPressed(&e);

		if(keyIsDeleteKey(e.key))
			showInfoNotification("Use Edit > Delete Object menu command to delete object.");
		return;
	}
	else
		ui_interface->setKeyboardCameraMoveEnabled(true);

	
	if(keyIsDeleteKey(e.key))
	{
		deleteSelectedObjects();
	}
	else if(e.key == Key::Key_O)
	{
		// SSAODebugging debugging;
		// MySSAODebuggingDepthQuerier depth_querier;
		// depth_querier.gui_client = this;
		// debugging.computeReferenceAO(*opengl_engine, depth_querier);
	}
	else if(e.key == Key::Key_P)
	{
		// Spawn particle for testing
		//for(int i=0; i<1; ++i)
		//{
		//	Particle particle;
		//	particle.pos = (cam_controller.getFirstPersonPosition() + cam_controller.getForwardsVec()).toVec4fPoint(); // Vec4f(0,0,1.5,1);

		//	particle.vel = Vec4f(-1 + 2*rng.unitRandom(),-1 + 2*rng.unitRandom(),rng.unitRandom() * 2,0) * 1.f;
		//
		//	particle.area = 0.01; // 0.000001f;

		//	particle.colour = Colour3f(0.75f);

		//	particle.particle_type = Particle::ParticleType_Smoke;

		//	particle.dwidth_dt = 0;
		//	particle.theta = rng.unitRandom() * Maths::get2Pi<float>();

		//	particle.dopacity_dt = 0;//-0.01f;

		//	particle_manager->addParticle(particle);
		//}


#if 0
		// TEMP HACK: play materialise effect on selected object.
		//if(selected_ob.nonNull())
		//	enableMaterialisationEffectOnOb(*selected_ob);

		//ui->glWidget->opengl_engine->add_debug_obs = true;

		//-------------------------------- Add a test decal object ----------------------------------------
		const QPoint widget_pos = ui->glWidget->mapFromGlobal(QCursor::pos());

		// conPrint("glWidgetKeyPressed: widget_pos: " + toString(widget_pos.x()) + ", " + toString(widget_pos.y()));

		// Trace ray through scene
		const Vec4f origin = this->cam_controller.getPosition().toVec4fPoint();
		const Vec4f dir = getDirForPixelTrace(widget_pos.x(), widget_pos.y());

		RayTraceResult results;
		this->physics_world->traceRay(origin, dir, /*max_t=*/1.0e5f, results);

		const Planef waterplane(Vec4f(0,0, this->connected_world_settings.terrain_spec.water_z, 1), Vec4f(0,0,1,0));

		if(waterplane.rayIntersect(origin, dir) > 0 && waterplane.rayIntersect(origin, dir) < results.hitdist_ws)
		{
			results.hitdist_ws = waterplane.rayIntersect(origin, dir);
			results.hit_normal_ws = Vec4f(0,0,1,0);
		}

		if(results.hit_object)
		{
			const Vec4f hitpos = origin + dir * results.hitdist_ws;
			const Vec4f hitnormal = results.hit_normal_ws;

			// Add plane quad
			GLObjectRef ob = new GLObject();
			ob->decal = true;
			ob->mesh_data = ui->glWidget->opengl_engine->getCubeMeshData();
			ob->materials.resize(1);
			ob->materials[0].albedo_linear_rgb = Colour3f(1.f);
			ob->materials[0].alpha = 1;
			ob->materials[0].transparent = false;
			ob->materials[0].double_sided = true;
			ob->materials[0].decal = true;
			ob->materials[0].albedo_texture = ui->glWidget->opengl_engine->getTexture("C:\\programming\\cyberspace\\output\\vs2022\\cyberspace_x64\\RelWithDebInfo\\foam.png");
			ob->ob_to_world_matrix = Matrix4f::translationMatrix(hitpos) * Matrix4f::constructFromVectorStatic(hitnormal) * 
				Matrix4f::scaleMatrix(1, 1, 0.1f) * Matrix4f::translationMatrix(-0.5f, -0.5f, -0.5f);
			ui->glWidget->opengl_engine->addObject(ob);
		}
		//-------------------------------- End add a test decal object ----------------------------------------
#endif
	}
	else if(e.key == Key::Key_E)
	{
		useActionTriggered(/*use_mouse_cursor=*/true);
	}
	else if(e.key == Key::Key_F)
	{
		ui_interface->toggleFlyMode();
	}
	else if(e.key == Key::Key_V)
	{
		if(BitUtils::isBitSet(e.modifiers, (uint32)Modifiers::Shift))
			toggleVideoRecording();
		else
			ui_interface->toggleThirdPersonCameraMode();
	}
	else if(e.key == Key::Key_B)
	{
		if(BitUtils::isBitSet(e.modifiers, (uint32)Modifiers::Ctrl))
		{
			if(BitUtils::isBitSet(e.modifiers, (uint32)Modifiers::Shift))
			{
				conPrint("CTRL+SHIFT+B detected, summoning boat...");
				try
				{
					summonBoat();
				}
				catch(glare::Exception& e)
				{
					showErrorNotification(e.what());
				}
			}
			else
			{
				conPrint("CTRL+B detected, summoning bike...");
				try
				{
					summonBike();
				}
				catch(glare::Exception& e)
				{
					showErrorNotification(e.what());
				}
			}
		}
	}
	else if(e.key == Key::Key_C)
	{
		if(BitUtils::isBitSet(e.modifiers, (uint32)Modifiers::Ctrl) && BitUtils::isBitSet(e.modifiers, (uint32)Modifiers::Shift))
		{
			conPrint("CTRL+SHIFT+C detected, summoning car...");
			try
			{
				summonCar();
			}
			catch(glare::Exception& e)
			{
				showErrorNotification(e.what());
			}
		}
	}
	else if(e.key == Key::Key_H)
	{
		if(BitUtils::isBitSet(e.modifiers, (uint32)Modifiers::Ctrl))
		{
			conPrint("CTRL+H detected, summoning hovercar...");
			try
			{
				summonHovercar();
			}
			catch(glare::Exception& e)
			{
				showErrorNotification(e.what());
			}
		}
	}
	else if(e.key == Key::Key_I)
	{
		openGearInventory();
	}
	if(selected_obs.nonEmpty())
	{
		const float angle_step = Maths::pi<float>() / 32;
		if(e.key == Key::Key_LeftBracket)
		{
			// Rotate objects clockwise around z axis
			rotateSelectedObjects(Vec4f(0,0,1,0), -angle_step);
		}
		else if(e.key == Key::Key_RightBracket)
		{
			rotateSelectedObjects(Vec4f(0,0,1,0), angle_step);
		}
		else if(e.key == Key::Key_PageUp)
		{
			// Rotate objects clockwise around camera right-vector
			rotateSelectedObjects(this->cam_controller.getRightVec().toVec4fVector(), -angle_step);
		}
		else if(e.key == Key::Key_PageDown)
		{
			// Rotate objects counter-clockwise around camera right-vector
			rotateSelectedObjects(this->cam_controller.getRightVec().toVec4fVector(), angle_step);
		}
		else if(e.key == Key::Key_Equals || e.key == Key::Key_Plus)
		{
			this->selection_vec_cs[1] *= 1.05f;
		}
		else if(e.key == Key::Key_Minus)
		{
			this->selection_vec_cs[1] *= (1/1.05f);
		}
		else if(e.key == Key::Key_P)
		{
			if(!this->selected_ob_picked_up)
				pickUpSelectedObjects();
			else
				dropSelectedObjects();
		}
	}

	if(e.key == Key::Key_F5)
	{
		URLParseResults url_parse_results;
		url_parse_results.hostname = this->server_hostname;
		url_parse_results.worldname = this->server_worldname;
		url_parse_results.x = this->cam_controller.getPosition().x;
		url_parse_results.y = this->cam_controller.getPosition().y;
		url_parse_results.z = this->cam_controller.getPosition().z;
		url_parse_results.parsed_x = url_parse_results.parsed_y = url_parse_results.parsed_z = true;
		url_parse_results.heading =  Maths::doubleMod(::radToDegree(this->cam_controller.getAngles().x), 360.0);

		if(SHIFT_down)
		{
			// Shift + F5 does a force-refresh: like F5, but throws away all cached data first, so everything is loaded and built again from scratch.
			showInfoNotification("Force-refreshing...");
			this->forceRefresh(url_parse_results);
		}
		else
			this->connectToServer(url_parse_results);
	}
}


void GUIClient::keyReleased(KeyEvent& e)
{
	SHIFT_down = BitUtils::isBitSet(e.modifiers, (uint32)Modifiers::Shift);// (e->modifiers() & ShiftModifier);
	CTRL_down  = BitUtils::isBitSet(e.modifiers, (uint32)Modifiers::Ctrl);// (e->modifiers() & ControlModifier);

	if(e.key == Key::Key_Space)
	{
		space_down = false;
	}
	else if(e.key == Key::Key_W)
	{
		W_down = false;
	}
	else if(e.key == Key::Key_S)
	{
		S_down = false;
	}
	else if(e.key == Key::Key_A)
	{
		A_down = false;
	}
	else if(e.key == Key::Key_D)
	{
		D_down = false;
	}
	else if(e.key == Key::Key_C)
	{
		C_down = false;
	}
	else if(e.key == Key::Key_Left)
	{
		left_down = false;
	}
	else if(e.key == Key::Key_Right)
	{
		right_down = false;
	}
	else if(e.key == Key::Key_Up)
	{
		up_down = false;
	}
	else if(e.key == Key::Key_Down)
	{
		down_down = false;
	}
	else if(e.key == Key::Key_B)
	{
		B_down = false;
	}
}


void GUIClient::handleTextInputEvent(TextInputEvent& text_input_event)
{
	if(gl_ui.nonNull())
	{
		gl_ui->handleTextInputEvent(text_input_event);
		if(text_input_event.accepted)
			return;
	}

	const WorldObjectRef selected_ob = getSingleSelectedOb();
	if(selected_ob.nonNull() && selected_ob->web_view_data.nonNull()) // If we have a single web-view object selected, send keyboard input to it:
	{
		ui_interface->setKeyboardCameraMoveEnabled(false); // We don't want WASD keys etc. to move the camera while we enter text into the webview, so disable camera moving from the keyboard.
		selected_ob->web_view_data->handleTextInputEvent(text_input_event);
	}
}


void GUIClient::focusOut()
{
	SHIFT_down = false;
	CTRL_down = false;
	A_down = false;
	W_down = false;
	S_down = false;
	D_down = false;
	space_down = false;
	C_down = false; 
	left_down = false;
	right_down = false;
	up_down = false;
	down_down = false;
	B_down = false;
}


static const size_t MAX_NUM_NOTIFICATIONS = 5;
static const double NOTIFICATION_DISPLAY_TIME = 5.0;



void GUIClient::updateNotifications(double cur_time)
{
	// Check to see if we should remove any old notifications
	for(auto it = notifications.begin(); it != notifications.end();)
	{
		if(cur_time >  it->creation_time + NOTIFICATION_DISPLAY_TIME)
		{
			gl_ui->removeWidget(it->text_view); // Remove the notification from the UI
			it = notifications.erase(it); // remove from list
		}
		else
			++it;
	}

	// Go through list again and update position of all notifications
	int i=0;
	for(auto it = notifications.begin(); it != notifications.end(); ++it, ++i)
	{
		it->text_view->setPos( 
			Vec2f(
				myMax(-1.f, -it->text_view->getRect().getWidths().x / 2.f),
				//-gl_ui->getUIWidthForDevIndepPixelWidth(150), 
				gl_ui->getViewportMinMaxY() - gl_ui->getUIWidthForDevIndepPixelWidth(40 + i * 40.f)
			)
		);

		// Make the notification fade out when it is nearly time to remove it.
		const float frac = (float)((cur_time - it->creation_time) / NOTIFICATION_DISPLAY_TIME);
		const float alpha = myClamp(1.f - Maths::smoothStep(0.8f, 1.2f, frac) * 2, 0.f, 1.f);

		it->text_view->setTextAlpha(alpha);
		it->text_view->setBackgroundAlpha(alpha);
	}
}


void GUIClient::setNotificationsVisible(bool visible)
{
	for(auto it = notifications.begin(); it != notifications.end(); ++it)
		it->text_view->setVisible(visible);
}


void GUIClient::hideUI()
{
	gesture_ui.setVisible(false);
	misc_info_ui.setVisible(false);
	chat_ui.setVisible(false);
	if(key_help_ui)
		key_help_ui->setVisible(false);
	if(photo_mode_ui)
		photo_mode_ui->setVisible(false);
	if(minimap)
		minimap->setVisible(false);
	if(lua_script_ui)
		lua_script_ui->setVisible(false);

	showInfoNotification("Hiding user interface.  Press [ESC] to unhide");

	ui_hidden = true;
}


void GUIClient::unhideUIIfHidden()
{
	if(ui_hidden)
	{
		gesture_ui.setVisible(true);
		misc_info_ui.setVisible(true);
		chat_ui.setVisible(true);
		if(key_help_ui)
			key_help_ui->setVisible(true);
		if(photo_mode_ui)
			photo_mode_ui->setVisible(true);
		if(minimap)
			minimap->setVisible(true);
		if(lua_script_ui)
			lua_script_ui->setVisible(true);

		ui_hidden = false;
	}
}


void GUIClient::toggleVideoRecording()
{
	if(video_recorder.isRecording())
		stop_video_recording_requested = true; // Handled in updateVideoRecording(), where the GL context is current.
	else
		startVideoRecording();
}


// Encodes a video while it's being recorded, then saves the poster frame image.  Runs for the length of the recording.  Posts a VideoSavedMessage when done.
class VideoEncodeTask : public glare::Task
{
public:
	virtual void run(size_t thread_index) override
	{
		Reference<VideoSavedMessage> msg = new VideoSavedMessage();
		msg->video_path = job->path;
		msg->poster_path = poster_path;
		try
		{
			job->run();

			// Save the poster frame image, which is uploaded with the video and used for thumbnails on the website.
			const VideoEncodeJob::FrameRef poster_frame = job->getPosterFrame();
			ImageMapUInt8Ref poster = new ImageMapUInt8(job->width, job->height, 3);
			std::memcpy(poster->getData(), poster_frame->data.data(), (size_t)job->width * job->height * 3);
			JPEGDecoder::save(poster, poster_path, JPEGDecoder::SaveOptions(/*quality=*/95));

			msg->succeeded = true;
		}
		catch(glare::Exception& e)
		{
			msg->error_msg = e.what();
		}

		job = nullptr; // Free the poster frame now rather than when the task is destroyed.

		out_msg_queue->enqueue(msg);
	}

	VideoEncodeJobRef job;
	std::string poster_path;
	ThreadSafeQueue<Reference<ThreadMessage> >* out_msg_queue;
};


void GUIClient::startVideoRecording()
{
#if EMSCRIPTEN
	showErrorNotification("Video recording is not supported in the web client yet.");
#else
	const int viewport_w = opengl_engine->getViewPortWidth();
	const int viewport_h = opengl_engine->getViewPortHeight();
	if(viewport_w <= 0 || viewport_h <= 0)
		return;

	// Scale down to at most 1280 pixels wide, keeping the aspect ratio.  H.264 needs even dimensions.
	const int max_video_w = 1280;
	const int w = myMin(viewport_w, max_video_w);
	const int h = (int)((double)w * viewport_h / viewport_w);
	video_w = w & ~1;
	video_h = h & ~1;
	if(video_w < 16 || video_h < 16)
		return;

	if(saving_video)
	{
		showErrorNotification("Still saving the previous video, please wait.");
		return;
	}

	// The video/frame_rate setting is 30 or 60, or 0 to choose from the recent rendering frame rate.
	const int frame_rate_setting = settings->getIntValue("video/frame_rate", /*default=*/0);
	const int fps = (frame_rate_setting == 30 || frame_rate_setting == 60) ? frame_rate_setting : ((last_fps >= 58) ? 60 : 30);
	const uint32 bitrate = (fps == 60) ? 8'000'000 : 6'000'000;

	try
	{
		const std::string base_path = this->appdata_path + "/screenshots/substrata_video_" + toString((uint64)Clock::getSecsSince1970());
		FileUtils::createDirIfDoesNotExist(FileUtils::getDirectory(base_path));

		if(video_frame_grabber.isNull())
			video_frame_grabber = new AsyncFrameGrabber(opengl_engine.ptr());

		if(!video_encode_task_manager)
			video_encode_task_manager = new glare::TaskManager("video encode task manager", /*num threads=*/1);

		stop_video_recording_requested = false;

		Reference<VideoEncodeTask> task = new VideoEncodeTask();
		task->job = video_recorder.startRecording(base_path + ".mp4", video_w, video_h, /*cur time=*/Clock::getTimeSinceInit(), fps, /*max duration (s)=*/15, bitrate);
		task->poster_path = base_path + "_poster.jpg";
		task->out_msg_queue = &this->msg_queue;
		video_encode_task_manager->addTask(task);

		saving_video = true;
	}
	catch(glare::Exception& e)
	{
		logMessage("Failed to start video recording: " + e.what());
		showErrorNotification("Failed to start video recording: " + e.what());
		return;
	}

	if(photo_mode_ui)
		photo_mode_ui->setVideoRecordingState(true);

	// Notifications are UI overlay objects, which aren't included in grabbed frames.
	showInfoNotification("Recording video (" + toString(fps) + " fps).  Press [Shift+V] or [ESC] to stop.");
#endif
}


void GUIClient::stopVideoRecordingAndSave()
{
	if(photo_mode_ui)
		photo_mode_ui->setVideoRecordingState(false);
	checkRemoveAndDeleteWidget(gl_ui, video_recording_indicator);
	opengl_engine->requestFrameGrab(/*grabber=*/nullptr, 0, 0, 0); // Cancel any pending grab request.

	// Add frames from any grabs still in flight, before ending the recording.  This needs the GL context, so is done here on the main thread.
	temp_grabbed_frames.clear();
	video_frame_grabber->waitForAllFrames(temp_grabbed_frames);
	for(size_t i=0; i<temp_grabbed_frames.size(); ++i)
		video_recorder.addFrame(temp_grabbed_frames[i].data, temp_grabbed_frames[i].width, temp_grabbed_frames[i].height, temp_grabbed_frames[i].frame_time);
	temp_grabbed_frames.clear();

	const bool encoding_failed = video_recorder.encodingFailed();

	video_recorder.stopRecording(/*stop time=*/Clock::getTimeSinceInit());

	if(video_recorder.getNumDroppedFrames() > 0)
		logMessage("Video recording: dropped " + toString(video_recorder.getNumDroppedFrames()) + " frames because the encoder fell behind.");

	if(!encoding_failed) // If encoding failed, the VideoEncodeTask posts a VideoSavedMessage with the error.
		showInfoNotification("Saving video...");
}


// Formats a duration as e.g. "1:05".
static std::string minsAndSecsString(int secs)
{
	return toString(secs / 60) + ":" + leftPad(toString(secs % 60), '0', 2);
}


// Called at the start of timerEvent(), before the frame is drawn.
void GUIClient::updateVideoRecording()
{
	if(video_frame_grabber.isNull())
		return;

	// Add any completed frame grabs to the recorder.
	temp_grabbed_frames.clear();
	video_frame_grabber->pollCompletedFrames(temp_grabbed_frames);
	for(size_t i=0; i<temp_grabbed_frames.size(); ++i)
		video_recorder.addFrame(temp_grabbed_frames[i].data, temp_grabbed_frames[i].width, temp_grabbed_frames[i].height, temp_grabbed_frames[i].frame_time);
	temp_grabbed_frames.clear();

	if(video_recorder.isRecording())
	{
		const double cur_time = Clock::getTimeSinceInit();

		if(stop_video_recording_requested || video_recorder.reachedMaxDuration(cur_time) || video_recorder.encodingFailed())
		{
			stop_video_recording_requested = false;
			stopVideoRecordingAndSave();
		}
		else
		{
			if(video_recorder.shouldCaptureFrame(cur_time))
			{
				// The frame about to be drawn in this timerEvent is the first in a new output frame slot, so grab it.
				opengl_engine->requestFrameGrab(video_frame_grabber.ptr(), video_w, video_h, /*frame time=*/cur_time);
			}

			// Update the recording indicator.  Like notifications, it's a UI overlay object, so isn't included in grabbed frames.
			if(!video_recording_indicator)
			{
				GLUITextView::CreateArgs args;
				args.background_colour = toLinearSRGB(Colour3f(0.75f, 0.1f, 0.1f));
				args.background_alpha = 0.9f;
				args.background_corner_radius_px = 6;
				args.text_colour = Colour3f(1.f);
				args.font_size_px = 16;
				args.text_selectable = false;
				args.z = -0.4f;
				video_recording_indicator = new GLUITextView(*gl_ui, "REC", args);
				gl_ui->addWidget(video_recording_indicator);
			}

			video_recording_indicator->setText("REC " + minsAndSecsString((int)video_recorder.getElapsedTime(cur_time)) + " / " + minsAndSecsString((int)video_recorder.getMaxDuration()));

			// Centre horizontally, below the first 3 notifications.  Done every frame so it stays centred if the viewport is resized.
			const float top_margin = gl_ui->getUIWidthForDevIndepPixelWidth(140);
			const Vec2f dims = video_recording_indicator->rect.getWidths();
			video_recording_indicator->setPos(Vec2f(-dims.x / 2, gl_ui->getViewportMinMaxY() - top_margin - dims.y));
		}
	}
}


void GUIClient::showErrorNotification(const std::string& message)
{
	GLUITextView::CreateArgs args;
	args.background_colour = toLinearSRGB(Colour3f(1, 200/255.f, 200/255.f));
	//args.background_alpha = 0.8f;
	args.text_colour = Colour3f(0.f);
	args.padding_px = 8;
	GLUITextViewRef text_view = new GLUITextView(*gl_ui, UTF8Utils::sanitiseUTF8String(message), args);

	gl_ui->addWidget(text_view);

	Notification n;
	n.creation_time = Clock::getTimeSinceInit();
	n.text_view = text_view;
	notifications.push_back(n);

	if(notifications.size() > MAX_NUM_NOTIFICATIONS)
	{
		// Remove the first (oldest) notification
		Notification& notification = notifications.front();
		gl_ui->removeWidget(notification.text_view);
		notifications.pop_front(); // remove from list
	}
}


void GUIClient::showInfoNotification(const std::string& message)
{
	GLUITextView::CreateArgs args;
	args.background_colour = toLinearSRGB(Colour3f(239/255.f, 228/255.f, 176/255.f));
	//args.background_alpha = 0.8f;
	args.text_colour = Colour3f(0.f);
	args.padding_px = 8;
	GLUITextViewRef text_view = new GLUITextView(*gl_ui, UTF8Utils::sanitiseUTF8String(message), args);

	gl_ui->addWidget(text_view);

	Notification n;
	n.creation_time = Clock::getTimeSinceInit();
	n.text_view = text_view;
	notifications.push_back(n);

	if(notifications.size() > MAX_NUM_NOTIFICATIONS)
	{
		// Remove the first (oldest) notification
		Notification& notification = notifications.front();
		gl_ui->removeWidget(notification.text_view);
		notifications.pop_front(); // remove from list
	}
}


