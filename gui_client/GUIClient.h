/*=====================================================================
GUIClient.h
------------
Copyright Glare Technologies Limited 2024 -
=====================================================================*/
#pragma once


#include "PhysicsWorld.h"
#include "PlayerPhysics.h"
#include "CameraController.h"
#include "UIInterface.h"
#include "ProximityLoader.h"
#include "UndoBuffer.h"
#include "GestureUI.h"
#include "ObInfoUI.h"
#include "MiscInfoUI.h"
#include "HeadUpDisplayUI.h"
#include "ChatUI.h"
#include "DownloadingResourceQueue.h"
#include "LoadItemQueue.h"
#include "MeshManager.h"
#include "AnimationManager.h"
#include "URLParser.h"
#include "WorldState.h"
#include "URLWhitelist.h"
#include "EmscriptenResourceDownloader.h"
#include "UploadResourceThread.h"
#include "ScriptedObjectProximityChecker.h"
#include "ObjectMoveToController.h"
#include "TerrainEditor.h"
#include "../shared/WorldSettings.h"
#include "../shared/WorldDetails.h"
#include "../audio/AudioEngine.h"
#include "../audio/MicReadThread.h" // For MicReadStatus
#include "../opengl/TextureLoading.h"
#include "../opengl/PBOAsyncTextureUploader.h"
#include "../opengl/AsyncGeometryUploader.h"
#include "../opengl/AsyncFrameGrabber.h"
#include "../video/VideoRecorder.h"
//#include "../opengl/TransformGizmo.h"
#include "../shared/WorldObject.h"
#include "../shared/SubstrataLuaScript.h"
#include "../shared/ScriptTimerQueue.h"
#include "../settings/SettingsStore.h"
#include <ui/UIEvents.h>
#include <graphics/BatchedMesh.h>
#include <utils/ArgumentParser.h>
#include <utils/Timer.h>
#include <utils/StackAllocator.h>
#include <utils/TaskManager.h>
#include <utils/StandardPrintOutput.h>
#include <utils/SocketBufferOutStream.h>
#include <utils/GenerationalArray.h>
#include <utils/UniqueRef.h>
#include <utils/ArenaAllocator.h>
#include <utils/TimerQueue.h>
#include <utils/RateLimitedSender.h>
#include <utils/LinearIterSet.h>
#include <utils/HashSet.h>
#include <maths/PCG32.h>
#include <maths/LineSegment4f.h>
#include <networking/IPAddress.h>
#include <string>
#include <unordered_set>
#include <deque>
class UDPSocket;
namespace Ui { class MainWindow; }
class TextureServer;
class UserDetailsWidget;
class URLWidget;
class VideoReader;
class ModelLoadedThreadMessage;
class TextureLoadedThreadMessage;
struct tls_config;
class SubstrataVideoReaderCallback;
struct CreateVidReaderTask;
class BiomeManager;
class ScriptLoadedThreadMessage;
class ObjectPathController;
class ObjectMoveToController;
namespace glare { class FastPoolAllocator; }
class VehiclePhysics;
class TerrainSystem;
class TerrainDecalManager;
class SnowTrackMap;
class ParticleManager;
struct Particle;
class ClientThread;
class MySocket;
class LogWindow;
class ResourceManager;
struct ID3D11Device;
struct IMFDXGIDeviceManager;
class SettingsStore;
class TextRendererFontFace;
class Resource;
class AsyncTextureLoader;
class SubstrataLuaVM;
class CreateObjectTracker;
struct LoadedBuffer;
struct AsyncUploadedGeometryInfo;
struct PBOAsyncUploadedTextureInfo;
class OpenGLUploadThread;
class AnimatedTextureManager;
class MiniMap;
class LuaScriptUI;
class LuaScriptParticles;
class ParticleEmitter;
class ScriptMessageUI;
class GaussianSplatRenderer;
class GaussianSplatData;
class VBOPool;
class PBOPool;
class VBO;
class PBO;
class GestureSettings;
class PhotoModeUI;
class BuilderAIUI;
class KeyHelpUI;
class GearInventoryUI;
class TransformGizmo;
namespace Scripting { class ObjectScriptsEvaluator; }
class ImGUIDrawing;


struct ResourceUserList
{
	SmallVector<UID, 4> using_object_uids; // UIDs of objects that use the resource.
};


struct DownloadingResourceInfo
{
	DownloadingResourceInfo() : build_physics_ob(true), physics_shape_type(PhysicsObject::ShapeType_tri_mesh), used_by_terrain(false), used_by_other(false) {}

	TextureParams texture_params; // For downloading textures.  We keep track of this so we can load e.g. metallic-roughness textures into the OpenGL engine without sRGB.

	bool build_physics_ob; // For downloading meshes.  Will be set to false for LODChunks.
	PhysicsObject::ShapeType physics_shape_type; // For downloading meshes.  Once the mesh is downloaded we need to know if we want to build the dynamic or static physics shape for it.

	Vec3d pos; // Position of object using the resource
	float size_factor;

	ResourceUserList using_objects;
	//SmallVector<UID, 4> using_avatar_uids; // UIDs of avatars that use the resource.

	bool used_by_terrain;
	bool used_by_other; // avatar or minimap or LOD chunk or Gear thumbnail
};


//extern float proj_len_viewable_threshold; // TEMP for tweaking with ImGui.


/*=====================================================================
GUIClient
---------------
GUI client code that is used by both the Native GUI client that uses Qt,
and the web client that uses SDL.
=====================================================================*/
class GUIClient : public ObLoadingCallbacks, public PrintOutput, public PhysicsWorldEventListener, public LuaScriptOutputHandler, public ReloadShadersCallback
{
public:
	GUIClient(const std::string& base_dir_path, const std::string& appdata_path, const ArgumentParser& args, bool is_probably_touch_device, bool low_memory_mode);
	~GUIClient();


	static const int server_port = 7600;
	static const int server_UDP_port = 7601;


	static void staticInit(const std::string& base_dir_path);
	static void staticShutdown();

	// Initialise everything needed for the initial ClientThread launch.
	void preConnectInitialise(const std::string& cache_dir, const Reference<SettingsStore>& settings_store, UIInterface* ui_interface, glare::TaskManager* high_priority_task_manager_, Reference<glare::Allocator> worker_allocator);

	// Initialises various things not needed for the initial ClientThread launch.
	// Called after the initial connectToServer() has completed.
	void postConnectInitialise();

	void afterGLInitInitialise(double device_pixel_ratio, Reference<OpenGLEngine> opengl_engine, 
		const TextRendererFontFaceSizeSetRef& fonts, const TextRendererFontFaceSizeSetRef& emoji_fonts);

	void initAudioEngine();

	void shutdown();


	// Large load distances (>> 2000) have issues with many newCellInProximity calls being made from ProximityLoader, resulting in many QueryObjects messages
	// being sent to the server.  So cap at 2000
	// NOTE: Should match spinbox values in MainOptionsDialog.ui.
	static float minObjectLoadDistance() { return 100.f; }
	static float maxObjectLoadDistance() { return 2000.f; }
	static float defaultObjectLoadDistance(bool low_mem_mode) { return low_mem_mode ? 200.f : 2000.f; }
	bool onlyLoadMostImportantObjectsDefaultValue();

	// Horizontal camera field of view, set in the options dialog.
	// NOTE: Should match slider values in MainOptionsDialog.ui.
	static int minFOVDegrees() { return 60; }
	static int maxFOVDegrees() { return 120; }
	static int defaultFOVDegrees(bool touch_device) { return touch_device ? 70 : 90; } // Phones and tablets use a narrower view, as the screen covers less of the user's vision.
	double getFOVSettingLensSensorDist(); // The camera lens sensor distance that gives the FOV setting.
	void applyFOVSetting(); // Sets the camera lens sensor distance from the FOV setting.


	void timerEvent(const MouseCursorState& mouse_cursor_state);


	Reference<SettingsStore> getSettingsStore() { return settings; }

	void setGLWidgetContextAsCurrent();
	Vec2i getGlWidgetPosInGlobalSpace();

	void webViewDataLinkHovered(const std::string& text);

	void logMessage(const std::string& msg);
	void logAndConPrintMessage(const std::string& msg);

	//----------------------- PrintOutput interface -----------------------
	virtual void print(const std::string& s) override;
	virtual void printStr(const std::string& s) override;
	//----------------------- End PrintOutput interface -----------------------

	//----------------------- ReloadShadersCallback interface -----------------------
	virtual void reloadShaders() override;
	//----------------------- End ReloadShadersCallback interface -----------------------

	void performGestureClicked(const std::string& gesture_name, const URLString& gesture_anim_URL, uint32 flags);
	void stopGestureClicked(const std::string& gesture_name);
	void performGestureOnOurAvatar(const std::string& gesture_name, const URLString& gesture_anim_URL, uint32 flags, double global_start_time);
	void stopGesture();
	void setSelfieModeEnabled(bool enabled);
	void setPhotoModeEnabled(bool enabled);
	void setMicForVoiceChatEnabled(bool enabled);

	void startDownloadingResourcesForObject(WorldObject* ob, int ob_lod_level);
	void startDownloadingResourcesForAvatar(Avatar* ob, int ob_lod_level);

	void startDownloadingResource(const URLString& url, const Vec4f& centroid_ws, float aabb_ws_longest_len, const DownloadingResourceInfo& resouce_info); // For every resource that the object uses (model, textures etc..), if the resource is not present locally, start downloading it.
	
	std::string getDiagnosticsString(bool do_graphics_diagnostics, bool do_physics_diagnostics, bool do_terrain_diagnostics, bool do_memory_diagnostics, double last_timerEvent_CPU_work_elapsed, double last_updateGL_time);
	std::string getMemoryDiagnosticsString();

	// Builds the contents of the ImGUI info/diagnostics window.  Must be called between ImGui::NewFrame() and ImGui::Render().
	// Used by both the SDL client (see SDLClient.cpp) and the Qt client (see GlWidget::paintGL() and MainWindow::buildImGuiUI()).  Just forwards to imgui_drawing.
	void buildImGuiContent(double last_timerEvent_CPU_work_elapsed, double last_updateGL_time);

	void diagnosticsSettingsChanged();
	void updateVoxelEditMarkers(const MouseCursorState& mouse_cursor_state);

	struct EdgeMarker
	{
		EdgeMarker(const Vec4f& p, const Vec4f& n, float scale_) : pos(p), normal(n), scale(scale_) {}
		EdgeMarker() {}
		Vec4f pos;
		Vec4f normal;
		float scale;
	};
	
	void thirdPersonCameraToggled(bool enabled);
	void applyUndoOrRedoActions(const std::vector<UndoRedoObjectAction>& actions); // Applies an undo or redo step: sets object states, recreating objects if needed, and deletes objects.
	void applyUndoOrRedoObject(const WorldObjectRef& restored_ob);
	void deleteObjectForUndoOrRedo(const UID& ob_uid);
	void summonBike();
	void summonHovercar();
	void summonBoat();
	void summonJetSki();
	void summonSnowboard();
	void summonCar();
	void objectTransformEdited();
	void objectEdited();
	void setObjectScript(UID ob_uid, const std::string& script); // For script editor windows.  Throws glare::Exception if there is no such object or the script is too long.
	void reloadChangedScriptForObject(WorldObject* ob);
	void checkMakePhysicsObjectKinematicIfScripted(WorldObject* ob);
	void updateDrawSnowForObject(WorldObject& ob); // Sets draw_snow on the object's OpenGL object, if it has one.  Moving objects don't get snow.
	void posAndRot3DControlsToggled(bool enabled);
	void mousePressed(MouseEvent& e);
	void mouseReleased(MouseEvent& e);
	void mouseDoubleClicked(MouseEvent& e);
	void doObjectSelectionTraceForMouseEvent(MouseEvent& e);
	void updateInfoUIForMousePosition(const Vec2i& cursor_pos, const Vec2f& gl_coords, MouseEvent* mouse_event, bool cursor_is_mouse_cursor);
	void mouseMoved(MouseEvent& mouse_event);
	void onMouseWheelEvent(MouseWheelEvent& e);
	void gamepadButtonXChanged(bool pressed);
	void gamepadButtonAChanged(bool pressed);
	void viewportResized(int w, int h);
	void touchInputReceived(); // Shows the on-screen movement button.
	// Lay out the UI for touch input: the movement button in the bottom left corner, with other buttons along the bottom to its right.  See MiscInfoUI::TouchBottomRowSlot.
	bool useTouchLayout() const { return is_probably_touch_device || misc_info_ui.movement_button.nonNull(); }
	void updateGroundPlane();
	void sendLightmapNeededFlagsSlot();
	void useActionTriggered(bool use_mouse_cursor); // if use_mouse_cursor is false, use crosshair as cursor instead.
	void useActionTriggeredAtPos(const Vec2i& widget_pos); // Use object at the given viewport pixel position (or get up from seat / exit vehicle).
	void loginButtonClicked();
	void signupButtonClicked();
	void loggedInButtonClicked();
	std::string getCurrentWebClientURLPath() const;
	std::string getCurrentURL() const;
	void goBack();
	void gestureSettingsChanged(const GestureSettings& new_gesture_settings);
	void openGearInventory();
	void convertSelectedObjectToGearItem();
	void equipGearItem(const GearItemRef& item);    // Called when a gear item thumbnail is clicked in the All Gear panel.
	void unequipGearItem(const GearItemRef& item);  // Called when a gear item thumbnail is clicked in the Equipped panel.
	void dropGearItem(const GearItemRef& item);     // Called when the user presses D while hovering a gear thumbnail.  Unequips if equipped, then asks the server to drop the item into the world.
	void tryCloneGearItem(const GearItemRef& item); // Called when the user presses C while hovering a gear thumbnail.  Sends a message to server to try to clone the gear item.
	void worldSettingsChangedFromUI(const WorldSettings& new_world_settings);
	void applyWorldSettingsToOpenGLEngine();

	// Adds, updates or removes the precipitation emitter to match the precipitation settings in connected_world_settings.
	void updatePrecipitationEmitter();
	void removePrecipitationEmitter(); // Does nothing if there is no precipitation emitter.

	// Terrain mask painting
	void setTerrainMaskPaintingEnabled(bool enabled);
	void undoTerrainMaskStroke();
	void publishTerrainMaskEdits();
private:
	TerrainEditor* getOrCreateTerrainEditor(); // Returns NULL if there is no terrain system.
	void discardTerrainEditor();
public:
	// Object selection.  Shift+double-click adds an object to the selection, or removes it.  Moving, rotating, picking up and deleting act on
	// all the selected objects.  The object editor and other single-object features only work when exactly one object is selected.
	void selectObject(const WorldObjectRef& ob, int selected_mat_index); // Makes ob the only selected object.
	void toggleObjectSelected(const WorldObjectRef& ob, int selected_mat_index); // Adds ob to the selection, or removes it if it is already selected.
	void deselectAllObjects();
	Vec4f getSelectionPivotWS() const; // Mean position of the selected objects.  The transform gizmo is drawn here.  Requires a non-empty selection.
	void rotateSelectedObjects(const Vec4f& axis, float angle); // Rotates each selected object about the selection pivot.  Does nothing if any of them can't be modified.
	void deleteSelectedObjects();

	// Sends a CreateObject message for each object, e.g. for pasted or cloned objects, and makes the created objects the selection as they arrive.  Sets the UID of each object to its create token.
	// The caller should check create permissions first.
	void createObjectsAndSelectThem(const std::vector<WorldObjectRef>& obs);
private:
	void addCreatedObjectToSelectionIfPending(const WorldObjectRef& ob); // If ob was created by the last createObjectsAndSelectThem() call, adds it to the selection.
	void checkFinishedSelectingCreatedObjects();
	void addSelectionVisualsForObject(WorldObject& ob); // Outline, voxel grid, decal edit box.  Also called when a selected object's graphics have been (re)loaded.
	void removeSelectionVisualsForObject(WorldObject& ob);
	void rotateObject(WorldObjectRef ob, const Vec4f& axis, float angle); // Rotates ob in place.  Does nothing if ob can't be modified.
	void selectionChanged(bool update_object_editor, int selected_mat_index); // Updates the gizmo, placement beam, object editor etc. for the current selection.
	bool allSelectedObjectsModifiable(const std::string& action); // Shows an error notification if not.
public:
	void deselectParcel();
	// Visit a substrata 'sub://' URL.  Checks hostname and only reconnects if the hostname is different from the current one.
	// Called when a user uses an object with a sub:// target URL, or a user walks through a teleport, or a user presses the back button.
	void visitSubURL(const std::string& URL, bool push_cur_URL_on_nav_stack = true, bool adjust_cur_URL_pos_back = false); // Visit a substrata 'sub://' URL.  Checks hostname and only reconnects if the hostname is different from the current one.
	GLObjectRef makeNameTagGLObject(const std::string& nametag);
	GLObjectRef makeSpeakerGLObject();
public:
	void makeShaders();
	Avatar* getOurAvatar(WorldStateLock& world_state_lock) REQUIRES(world_state->mutex);
	void loadModelForObject(WorldObject* ob, WorldStateLock& world_state_lock) REQUIRES(world_state->mutex);
	void loadPresentObjectGraphicsAndPhysicsModels(WorldObject* ob, const Reference<MeshData>& mesh_data, const Reference<PhysicsShapeData>& physics_shape_data, int ob_lod_level, int ob_model_lod_level, int voxel_subsample_factor, WorldStateLock& world_state_lock);
	void loadPresentAvatarModel(Avatar* avatar, int av_lod_level, const Reference<MeshData>& mesh_data);
	void loadPresentGearModel(const GearItem* item, EquippedGearGraphics* equipped_gear_graphics, Avatar* avatar, int av_lod_level, const Reference<MeshData>& mesh_data);
	void gearItemChangedOnOurAvatar(GearItem* item);
	void loadModelForAvatar(Avatar* avatar);
	void loadScriptForObject(WorldObject* ob, WorldStateLock& world_state_lock);
	void handleScriptLoadedForObUsingScript(ScriptLoadedThreadMessage* loaded_msg, WorldObject* ob);
	void doBiomeScatteringForObject(WorldObject* ob);
	void loadAudioForObject(WorldObject* ob, const Reference<LoadedBuffer>& loaded_buffer);
	void playScriptSound(const WorldObject& ob, const URLString& URL); // Play a sound declared by a script with @resource, at the object position.  Does nothing if the sound hasn't been loaded yet.
	void showErrorNotification(const std::string& message);
	void showInfoNotification(const std::string& message);
	void updateNotifications(double cur_time);
	void setNotificationsVisible(bool visible);
	void hideUI();
	void unhideUIIfHidden();
	void toggleVideoRecording(); // Starts recording, or requests that recording stops.
	bool isVideoRecording() const { return video_recorder.isRecording() && !stop_video_recording_requested; }
	void startVideoRecording();
	void stopVideoRecordingAndSave();
	void updateVideoRecording();
	void updateParcelGraphics();
	void assignLODChunkSubMeshPlaceholderToOb(const LODChunk* chunk, WorldObject* const ob);
	void updateLODChunkGraphics();
	void updateAvatarGraphics(double cur_time, double dt, const Vec3d& cam_angles, bool our_move_impulse_zero);
	void playFootstepSound(const Vec4f& pos); // Plays a random footstep sound, or a random snow footstep sound if snow cover is enabled.
	void setThirdPersonCameraPosition(double dt);
	void handleMessages(double global_time, double cur_time);
	void handleResourceBeingProcessedOnServer(const URLString& URL);

	// Builder AI panel:
	void toggleBuilderAIPanel(); // Show/hide the panel.
	void sendBuilderAIMessage(const std::string& text); // Called when the user submits a message in the panel.
	void cancelBuilderAI(); // Called when the user presses the stop button.
	bool haveParcelObjectCreatePermissions(const Vec3d& new_ob_pos, bool& in_parcel_out);
	bool haveObjectWritePermissions(const WorldObject& ob, const js::AABBox& new_aabb_ws, bool& ob_pos_in_parcel_out);
	void addParcelObjects();
	void removeParcelObjects();
	void recolourParcelsForLoggedInState();
	void updateSelectedObjectPlacementBeamAndGizmos();
	//void updateInstancedCopiesOfObject(WorldObject* ob);
	void removeInstancesOfObject(WorldObject* ob);
	void removeObScriptingInfo(WorldObject* ob);
	void bakeLightmapsForAllObjectsInParcel(uint32 lightmap_flag);
	void removeLightmapsForAllObjectsInParcel();
	std::string serialiseAllObjectsInParcelToXML(size_t& num_obs_serialised_out);
	void deleteAllParcelObjects(size_t& num_obs_deleted_out);
	void setMaterialFlagsForObject(WorldObject* ob);
	bool isResourceCurrentlyNeededForObject(const URLString& url, const WorldObject* ob) const;
	bool isResourceCurrentlyNeededForObjectGivenIsDependency(const URLString& url, const WorldObject* ob) const;
	bool isDownloadingResourceCurrentlyNeeded(const URLString& url) const;
	void handleDownloadedAnimationResource(const std::string& local_path, const Reference<Resource>& resource, Reference<LoadedBuffer> loaded_buffer);
	void handleAnimationFilePickedFromEmscripten(const std::string& local_anim_path);
public:
	bool objectModificationAllowed(const WorldObject& ob);
	bool connectedToUsersWorldOrGodUser();

	// Returns true if all currently-needed objects, models, textures and terrain for the current camera position have finished
	// loading/downloading/building.  Used to decide when the scene is ready to render for a screenshot or MCP render request.
	// NOTE: this is camera-position dependent - objects stream in based on the camera position, so this becomes true only once
	// streaming for the current position has settled.
	bool isSceneFullyLoaded();
	std::string getSceneLoadingStatus(); // The non-zero terms of isSceneFullyLoaded(), for working out what loading is waiting on.
	size_t numBuiltObjectsInProximityWithoutModel();
	bool objectModificationAllowedWithMsg(const WorldObject& ob, const std::string& action); // Also shows error notifications if modification is not allowed.
	// Action will be printed in error message, could be "modify" or "delete"
	bool objectIsInParcelForWhichLoggedInUserHasWritePerms(const WorldObject& ob) const;
	bool selectedObjectIsVoxelOb() const;
	bool isObjectWithPosition(const Vec3d& pos);
	Vec4f getDirForPixelTrace(int pixel_pos_x, int pixel_pos_y) const;
public:
	bool getPixelForPoint(const Vec4f& point_ws, Vec2f& pixel_coords_out) const; // Get screen-space coordinates for a world-space point.  Returns true if point is visible from camera.
	bool getGLUICoordsForPoint(const Vec4f& point_ws, Vec2f& coords_out) const; // Returns true if point is visible from camera.

	void pickUpSelectedObjects();
	void dropSelectedObjects();

	void checkForLODChanges(Timer& timer_event_timer);
	void checkForAudioRangeChanges();

	void sendChatMessage(const std::string& message);

	// If the object was not in a parcel with write permissions at all, returns false.
	// If the object can not be made to fit in the current parcel, returns false.
	// new_ob_pos_out is set to new, clamped position.
	bool clampObjectPositionToParcelForNewTransform(const WorldObject& ob, const Vec3d& old_ob_pos,
		const Matrix4f& tentative_to_world_matrix, js::Vector<EdgeMarker, 16>& edge_markers_out, Vec3d& new_ob_pos_out);
	bool checkAddTextureToProcessingSet(const OpenGLTextureKey& path); // returns true if was not in processed set (and hence this call added it), false if it was.
	bool checkAddModelToProcessingSet(const URLString& url, PhysicsObject::ShapeType physics_shape_type); // returns true if was not in processed set (and hence this call added it), false if it was.
	struct AudioProcessingKey;
	bool checkAddAudioToProcessingSet(const AudioProcessingKey& key); // returns true if was not in processed set (and hence this call added it), false if it was.
	bool checkAddScriptToProcessingSet(const std::string& script_content); // returns true if was not in processed set (and hence this call added it), false if it was.

	void startLoadingTextureIfPresent(const URLString& tex_url, const Vec4f& centroid_ws, float aabb_ws_longest_len, float max_task_dist, float importance_factor, 
		const TextureParams& tex_params);
	void startLoadingTextureForLocalPath(const OpenGLTextureKey& local_abs_tex_path, const Reference<Resource>& resource, const Vec4f& centroid_ws, float aabb_ws_longest_len, float max_task_dist, float importance_factor, 
		const TextureParams& tex_params);
	void startLoadingTextureForObjectOrAvatar(const UID& ob_uid, const UID& avatar_uid, const Vec4f& centroid_ws, float aabb_ws_longest_len, float max_dist_for_ob_lod_level, float max_dist_for_ob_lod_level_clamped_0, float importance_factor, const WorldMaterial& world_mat, 
		int ob_lod_level, const URLString& texture_url, bool tex_has_alpha, bool use_sRGB, bool allow_compression);
	void startLoadingTexturesForObject(const WorldObject& ob, int ob_lod_level, float max_dist_for_ob_lod_level, float max_dist_for_ob_lod_level_clamped_0);
	void startLoadingTexturesForAvatar(const Avatar& ob, int ob_lod_level, float max_dist_for_ob_lod_level);
	void startLoadingMaterialTexturesForObOrAvatar(const WorldMaterial* mat, UID ob_uid, UID av_uid, Vec4f pos, float aabb_ws_longest_len, float max_dist_for_ob_lod_level, float max_dist_for_ob_lod_level_clamped_0, float importance_factor, int ob_lod_level);
	void removeAndDeleteGLObjectsForOb(WorldObject& ob);
	void removeAndDeleteGLAndPhysicsObjectsForOb(WorldObject& ob);

	//----------------------- ObLoadingCallbacks interface -----------------------
	//virtual void loadObject(WorldObjectRef ob);
	virtual void unloadObject(WorldObjectRef ob) override;
	virtual void newCellInProximity(const Vec3<int>& cell_coords) override;
	//----------------------- End ObLoadingCallbacks interface -----------------------

	// Moves the selected objects by translation, constrained to the parcels the user can write to.  A single object slides along a parcel
	// boundary.  Several objects only move if none of them would be constrained, so that they keep their arrangement.
	void tryToMoveSelectedObjects(const Vec4f& translation);
	void doMoveObject(WorldObjectRef ob, const Vec3d& new_ob_pos, const js::AABBox& aabb_os) REQUIRES(world_state->mutex);
	void doMoveAndRotateObject(WorldObjectRef ob, const Vec3d& new_ob_pos, const Vec3f& new_axis, float new_angle, const js::AABBox& aabb_os, bool summoning_object) REQUIRES(world_state->mutex);

	void updateObjectModelForChangedDecompressedVoxels(WorldObjectRef& ob);

	void createObject(const std::string& mesh_path, BatchedMeshRef loaded_mesh, bool loaded_mesh_is_image_cube,
		const glare::AllocatorVector<Voxel, 16>& decompressed_voxels, const Vec3d& ob_pos, const Vec3f& scale, const Vec3f& axis, float angle, const std::vector<WorldMaterialRef>& materials);
	void createObjectLoadedFromXML(WorldObjectRef ob, PrintOutput& use_print_output);
	void createImageObject(const std::string& local_image_path);
	void createModelObject(const std::string& local_model_path);
	void createImageObjectForWidthAndHeight(const std::string& local_image_path, int w, int h, bool has_alpha);

	void keyPressed(KeyEvent& e);
	void keyReleased(KeyEvent& e);
	void handleTextInputEvent(TextInputEvent& text_input_event);
	void focusOut();

	void disconnectFromServerAndClearAllObjects(); // Remove any WorldObjectRefs held by MainWindow.
	void clearAllObjects();
	void clearCachedData(); // Clear cached meshes, physics shapes, textures, animations etc.  All objects must have been removed first, e.g. with disconnectFromServerAndClearAllObjects().

	void connectToServer(const URLParseResults& url_results);
	std::string getAutoLoginUsername(const std::string& hostname); // Returns the username to automatically log in with on connecting to the server with the given hostname, or the empty string if we won't automatically log in.
	void createOurAvatarLocally(const Avatar& avatar_state, WorldStateLock& lock) REQUIRES(world_state->mutex); // Create our avatar in world_state without waiting for the server to send AvatarCreated.
	void forceRefresh(const URLParseResults& url_results); // Reconnect to the server, after throwing away all cached data, so that everything is loaded and built again from scratch.
	void changeToDifferentWorld(const URLParseResults& url_results);

	void checkCreateResourceDownloadThreads(); // Create DownloadResourcesThread etc. if not created already and resource_manager is non-null.
	void checkCreateManagersAndMinimapAndBuilderAIUI();

	void processLoading(Timer& timer_event_timer);
	void sendGeometryDataToGarbageDeleterThread(const Reference<OpenGLMeshRenderData>& gl_meshdata);
	void sendVideoReaderToGarbageDeleterThread(const Reference<VideoReader>& video_reader);
	void sendWinterShaderEvaluatorToGarbageDeleterThread(const Reference<WinterShaderEvaluator>& script_evaluator);
	ObjectPathController* getPathControllerForOb(const WorldObject& ob);
	void createPathControlledPathVisObjects(const WorldObject& ob);
	Reference<VehiclePhysics> createVehicleControllerForScript(WorldObject* ob);
	
	bool isObjectPhysicsOwnedBySelf(WorldObject& ob, double global_time) const;
	bool isObjectPhysicsOwnedByOther(WorldObject& ob, double global_time) const;
	bool isObjectPhysicsOwned(WorldObject& ob, double global_time);
	bool isObjectVehicleBeingDrivenByOther(WorldObject& ob) REQUIRES(world_state->mutex);
	bool doesVehicleHaveAvatarInSeat(WorldObject& ob, uint32 seat_index) const REQUIRES(world_state->mutex);
	bool isAvatarSittingOnSeat(WorldObject& seat_ob) const;
	void destroyVehiclePhysicsControllingObject(WorldObject* ob);
	void takePhysicsOwnershipOfObject(WorldObject& ob, double global_time);
	void checkRenewalOfPhysicsOwnershipOfObject(WorldObject& ob, double global_time);
	
	void updateDiagnosticAABBForObject(WorldObject* ob); // Returns if vis still valid/needed.
	void updateObjectsWithDiagnosticVis();

	void processPlayerPhysicsInput(float dt, bool world_render_has_keyboard_focus, PlayerPhysicsInput& input_out);

	void setFlyModeEnabled(bool enabled);

	void enableMaterialisationEffectOnOb(WorldObject& ob);
	void enableMaterialisationEffectOnAvatar(Avatar& ob);

	void createGLAndPhysicsObsForText(const Matrix4f& ob_to_world_matrix, WorldObject* ob, bool use_materialise_effect, PhysicsObjectRef& physics_ob_out, GLObjectRef& opengl_ob_out);
	void updateSpotlightGraphicsEngineData(const Matrix4f& ob_to_world_matrix, WorldObject* ob);

	// Re-bakes a splat object's cloud at the given transform (or at the object's own transform).  No-op for objects with no
	// registered splat cloud, so it's safe (and cheap) to call alongside the opengl_engine_ob transform updates.
	void updateSplatObjectTransform(WorldObject& ob);
	void updateSplatObjectTransform(WorldObject& ob, const Vec4f& pos_ws, const Quatf& rot_ws);

	// For ObjectType_ParticleEmitter objects.  The emitter is at the object's position, and the particle velocity is in object space.
	void addParticleEmitterForObject(WorldObject& ob); // Adds the object's emitter to the particle renderer.  Does nothing if the object has no particle_params.
	void updateParticleEmitterForObject(WorldObject& ob); // Passes the object's current transform and particle_params to its emitter.  Does nothing if the object has no emitter.
	void updateParticleEmitterForObject(WorldObject& ob, const Vec3d& pos, const Quatf& rot); // As above, with the object at pos with rotation rot, e.g. an interpolated transform.
	void removeParticleEmitterForObject(WorldObject& ob); // Does nothing if the object has no emitter.

	// Returns the texture for a particle texture URL if it is loaded.  Otherwise starts downloading or loading it, and returns null.  Returns null for an empty or invalid URL.
	// If ob_uid is valid, it is the particle emitter object using the texture, whose emitter is given the texture once it has loaded.
	Reference<OpenGLTexture> getOrStartLoadingParticleTexture(const URLString& texture_url, const Vec3d& pos, const UID& ob_uid);
	void recreateTextGraphicsAndPhysicsObs(WorldObject* ob);

	void swapInLoadedLODChunkGraphics(LODChunk* chunk) REQUIRES(world_state->mutex);
	void handleLODChunkMeshLoaded(const URLString& mesh_URL, Reference<MeshData> mesh_data, WorldStateLock& lock) REQUIRES(world_state->mutex);

	void assignLoadedOpenGLTexturesToMats(WorldObject* ob);
	void checkAssignBestOpenGLTexture(OpenGLTextureRef& opengl_texture, const WorldMaterial* world_mat, const URLString& texture_URL, const OpenGLTextureKey& desired_tex_path, GLObject* ob, size_t mat_index,
		glare::ArenaAllocator* allocator, bool tex_has_alpha, bool use_sRGB, bool& mat_changed_out);
	bool doAssignLoadedOpenGLTexturesToMaterial(OpenGLMaterial& opengl_mat, const WorldMaterial* world_mat, GLObject* gl_ob, size_t mat_index, glare::ArenaAllocator* allocator);
	void doAssignLoadedOpenGLTexturesToMats(WorldObject* ob, glare::ArenaAllocator* allocator);
	void assignLoadedOpenGLTexturesToAvatarMats(Avatar* av, glare::ArenaAllocator* allocator);
	void assignLoadedOpenGLTexturesToGearItemMats(const GearItem* item, EquippedGearGraphics* equipped_gear, glare::ArenaAllocator* allocator);

	void handleUploadedMeshData(const URLString& lod_model_url, int loaded_model_lod_level, PhysicsObject::ShapeType physics_shape_type, OpenGLMeshRenderDataRef mesh_data, PhysicsShape& physics_shape, 
		int voxel_subsample_factor);
	void handleUploadedTexture(const OpenGLTextureKey& path, const URLString& URL, const OpenGLTextureRef& opengl_tex, const TextureDataRef& tex_data, const Map2DRef& terrain_map);

	// Splat analogues of handleUploadedMeshData() and loadPresentObjectGraphicsAndPhysicsModels().
	void handleLoadedGaussianSplat(const URLString& lod_model_url, const Reference<GaussianSplatData>& splat_data);
	void loadPresentObjectSplatCloud(WorldObject* ob, const Reference<GaussianSplatData>& splat_data, WorldStateLock& world_state_lock) REQUIRES(world_state->mutex);

	void updateOurAvatarModel(BatchedMeshRef loaded_mesh, const std::string& local_model_path, const Matrix4f& pre_ob_to_world_matrix, const std::vector<WorldMaterialRef>& materials);

	void setObjectLoadDistance(float new_dist);

	void setOnlyLoadMostImportantObs(bool only_load_most_important_obs);

	PhysicsObject::ShapeType getShapeTypeWantedForOb(const WorldObject& ob) const;

	uint64 nextCreateObjectToken(); // Generates a new token, and stores it in last_create_object_token, then returns it.

	// Asks the server for recent output from the object's server-side script, which it sends as ServerScriptOutput messages.  Does nothing if not connected.
	void requestServerScriptOutputForObject(UID ob_uid);

	//----------------------- LuaScriptOutputHandler interface -----------------------
	virtual void printFromLuaScript(LuaScript* script, const char* s, size_t len) override;
	virtual void errorOccurredFromLuaScript(LuaScript* script, const std::string& msg) override;
	virtual void warningOccurredFromLuaScript(LuaScript* script, const std::string& msg) override;
	//----------------------- end LuaScriptOutputHandler interface -----------------------

public:
	//----------------------- PhysicsWorldEventListener interface -----------------------
	virtual void physicsObjectEnteredWater(PhysicsObject& ob) override;

	// NOTE: called off main thread, needs to be threadsafe
	virtual void contactAdded(const JPH::Body &inBody1, const JPH::Body &inBody2/*PhysicsObject* ob_a, PhysicsObject* ob_b*/, const JPH::ContactManifold& contact_manifold) override;

	// NOTE: called off main thread, needs to be threadsafe
	virtual void contactPersisted(const JPH::Body &inBody1, const JPH::Body &inBody2/*PhysicsObject* ob_a, PhysicsObject* ob_b*/, const JPH::ContactManifold& contact_manifold) override;
	//----------------------- end PhysicsWorldEventListener interface -----------------------
	

	Reference<TextureLoadedThreadMessage> allocTextureLoadedThreadMessage();

	size_t getMaxTextureDim() const { return low_memory_mode ? 1024 : 0; } // 0 = unlimited.
	int getObjectLODLevel(const WorldObject& ob, const Vec3d& campos) const { return myMax(min_object_lod_level, ob.getLODLevel(campos)); }
	int getObjectLODLevel(const WorldObject& ob, const Vec4f& campos) const { return myMax(min_object_lod_level, ob.getLODLevel(campos)); }
	int getObjectLODLevel(const WorldObject& ob, float cam_to_ob_d2) const { return myMax(min_object_lod_level, ob.getLODLevel(cam_to_ob_d2)); }

public:
	Reference<OpenGLEngine> opengl_engine;

	Reference<SettingsStore> settings;


	std::string base_dir_path;
	std::string resources_dir_path; // = base_dir_path + "/data/resources"
	std::string appdata_path;
	std::string cache_dir;
	ArgumentParser parsed_args;

	CameraController cam_controller;

	Reference<PhysicsWorld> physics_world;

	PlayerPhysics player_physics;

	std::map<WorldObject*, Reference<VehiclePhysics>> vehicle_controllers; // Map from controlled object to vehicle controller for that object.
	Reference<VehiclePhysics> vehicle_controller_inside; // Vehicle controller that is controlling the vehicle the user is currently inside of.
	uint32 cur_seat_index; // Current vehicle seat index.

	Reference<WorldObject> seat_sitting_on; // Seat object that the avatar is currently sitting on, or NULL if not sitting.

	double last_vehicle_renewal_msg_time;

	Timer time_since_last_timer_ev;
	Timer time_since_update_packet_sent;

	Reference<UDPSocket> udp_socket;

	Reference<ClientThread> client_thread;
	ThreadManager client_thread_manager;
	ThreadManager client_udp_handler_thread_manager;
	ThreadManager mic_read_thread_manager;
	ThreadManager resource_upload_thread_manager;
	ThreadManager resource_download_thread_manager;
	ThreadManager net_resource_download_thread_manager;
	ThreadManager save_resources_db_thread_manager;
#if !EMSCRIPTEN
	ThreadManager garbage_deleter_thread_manager;
#endif

	glare::AtomicInt num_non_net_resources_downloading;
	glare::AtomicInt num_net_resources_downloading;
	glare::AtomicInt num_resources_uploading;

	ThreadSafeQueue<Reference<ResourceToUpload>> upload_queue;

	EmscriptenResourceDownloader emscripten_resource_downloader;

	Reference<WorldState> world_state;
private:
	Reference<TextureServer> texture_server;
public:
	ThreadSafeQueue<Reference<ThreadMessage> > msg_queue; // for messages from ClientThread etc.. to this object.

	WorldObjectRef getSingleSelectedOb() const; // If selected_obs has size 1, return its only element, otherwise return the null ref.
	HashSet<WorldObjectRef, WorldObjectRefHash> selected_obs; // Each selected object also has is_selected set.
	Vec4f selection_vec_cs; // Vector from camera to selection_point_ws, in camera space
	Vec4f selection_point_ws; // Point where the selection ray hit an object.  Moves and rotates with the selected objects.  Used when the selection is picked up.
	bool selected_ob_picked_up; // Are the selected objects 'picked up' e.g. being moved?

	ParcelRef selected_parcel;

	Reference<ResourceManager> resource_manager;

	// Writes a mesh into the local resource dir under a content-hashed URL, and returns that URL.  The server asks for the file
	// once an object referencing it is created.  Threadsafe: Lua build scripts call this from an MCP handler thread.
	URLString writeMeshToResourceDirGetURL(const BatchedMeshRef& mesh, const std::string& name);

	// What the server said about objects created in bulk by other threads, such as build scripts and the Voxels parcel importer.  Lives here
	// because the responses arrive in this object's message queue.  Made in the constructor and never replaced, so other threads can use it
	// without locking.
	Reference<CreateObjectTracker> create_object_tracker;


	// NOTE: these object sets need to be cleared in connectToServer(), also when removing a dead object in ob->state == WorldObject::State_Dead case in timerEvent, the object needs to be removed
	// from any of these sets it is in.

	// NOTE: Use std::set instead of unordered_set, so that iteration over objects is in memory order.
	std::set<WorldObjectRef> active_objects; // Objects that have moved recently and so need interpolation done on them.
	std::set<WorldObjectRef> obs_with_animated_tex; // Objects with animated textures (e.g. gifs or mp4s)
	std::set<WorldObjectRef> web_view_obs;
	std::set<WorldObjectRef> browser_vid_player_obs;
	std::set<WorldObjectRef> audio_obs; // Objects with an audio_source or a non-empty audio_source_url, or objects that may play audio such as web-views or videos.
	glare::LinearIterSet<WorldObjectRef, WorldObjectRefHash> obs_with_scripts; // Objects with non-null script_evaluator
	std::set<WorldObjectRef> obs_with_diagnostic_vis;

	Reference<Scripting::ObjectScriptsEvaluator> object_scripts_evaluator;

	WorldDetails connected_world_details;
	WorldSettings connected_world_settings; // Settings for the world we are connected to, if any.

	bool world_settings_locally_dirty; // World settings have been changed locally.  Send update to server after a brief period to avoid spamming changes to server.
	Timer world_settings_local_change_timer;

	std::map<UID, SocketBufferOutStream> latest_gear_item_update_msg; // Updates for gear items that have been changed locally.  Send updates to server after a brief period to avoid spamming changes to server.
	RateLimitedSender gear_item_update_sender;


	Reference<Indigo::Mesh> ground_quad_mesh;
	Reference<OpenGLMeshRenderData> ground_quad_mesh_opengl_data;
	PhysicsShape ground_quad_shape;


	Reference<OpenGLMeshRenderData> hypercard_quad_opengl_mesh; // Also used for name tags.
	PhysicsShape hypercard_quad_shape;

	PhysicsShape text_quad_shape;

	Reference<OpenGLMeshRenderData> image_cube_opengl_mesh; // For images, web-views etc.
	PhysicsShape image_cube_shape;

	Reference<OpenGLMeshRenderData> spotlight_opengl_mesh;
	PhysicsShape spotlight_shape;

	Reference<OpenGLMeshRenderData> seat_opengl_mesh;
	PhysicsShape seat_shape;
	Reference<OpenGLMeshRenderData> particle_emitter_marker_opengl_mesh;
	PhysicsShape particle_emitter_marker_shape;

	Reference<OpenGLMeshRenderData> portal_opengl_mesh;
	PhysicsShape portal_shape;

	PhysicsShape unit_cube_shape;
	PhysicsShape parcel_cube_shape; // Unit cube as a triangle mesh, for axis-aligned box parcels.  Not a convex box shape, which ray casts treat as solid, so that rays from inside a parcel can hit objects inside it.

	Reference<MeshData> single_voxel_meshdata;
	Reference<PhysicsShapeData> single_voxel_shapedata;

	Reference<GLObject> ob_denied_move_marker; // Prototype object
	std::vector<Reference<GLObject> > ob_denied_move_markers;

	GLObjectRef aabb_os_vis_gl_ob; // Used for visualising the object-space AABB of the selected object.
	GLObjectRef aabb_ws_vis_gl_ob; // Used for visualising the world-space AABB of the selected object.
	std::vector<GLObjectRef> selected_ob_vis_gl_obs; // Used for visualising paths for path-controlled objects.

	Reference<TransformGizmo> transform_gizmo;

	OpenGLTextureRef default_array_tex;

	Reference<OpenGLProgram> parcel_shader_prog;
	Reference<OpenGLProgram> portal_shader_prog;

	StandardPrintOutput print_output;
	//glare::TaskManager* task_manager; // General purpose task manager, for quick/blocking multithreaded builds of stuff. Currently just used for LODGeneration::generateLODTexturesForMaterialsIfNotPresent(). Lazily created.
	
	glare::TaskManager model_and_texture_loader_task_manager;

	// For short, processor-intensive tasks that the main thread depends on, such as computing animation data for the current frame, or executing Jolt physics tasks.
	glare::TaskManager* high_priority_task_manager;

	MeshManager mesh_manager;

	// Decoded .sog splat clouds, keyed on model URL.  Splat data can't go in mesh_manager, which is typed around
	// OpenGLMeshRenderData and PhysicsShape.
	std::unordered_map<URLString, Reference<GaussianSplatData>, URLStringHasher> splat_data_cache;

	AnimationManager animation_manager;

	std::string server_hostname; // Hostname of the server the client is connected to.  e.g. "substrata.info" or "localhost"
	std::string server_worldname; // e.g. "" or "ono-sendai"

	int url_parcel_uid; // Was there a parcel UID in the URL? e.g. was it like sub://localhost/parcel/200?  If so we want to move there when the parcels are loaded and we know where it is. 
	// -1 if no parcel UID in URL.
	bool go_to_world_spawn_pos; // Do we want to move to the world settings spawn position (if set) once the world settings are received from the server?

	Timer fps_display_timer;
	int num_frames_since_fps_timer_reset;
	double last_fps;

	Reference<ImGUIDrawing> imgui_drawing; // Draws the ImGUI info window.  See buildImGuiContent().

	double last_physics_sim_time;

	// ModelLoadedThreadMessages that have been sent to this thread, but are still to be processed.
	std::deque<Reference<ModelLoadedThreadMessage> > model_loaded_messages_to_process;
	std::deque<Reference<TextureLoadedThreadMessage> > texture_loaded_messages_to_process;

	// Loaded .sog splat clouds still to be handed to the splat renderer.  Kept separate from
	// model_loaded_messages_to_process, whose processing assumes the message carries mesh geometry to upload.
	std::deque<Reference<ModelLoadedThreadMessage> > splat_loaded_messages_to_process;

	CircularBuffer<Reference<ModelLoadedThreadMessage> > async_model_loaded_messages_to_process;
	CircularBuffer<Reference<TextureLoadedThreadMessage> > async_texture_loaded_messages_to_process;

	Reference<VBO> dummy_vert_vbo;
	Reference<VBO> dummy_index_vbo;
	
	bool process_model_loaded_next;

	// Textures being loaded or already loaded.
	// We have this set so that we don't process the same texture from multiple LoadTextureTasks running in parallel.
	std::unordered_set<OpenGLTextureKey, OpenGLTextureKeyHasher> textures_processing;

	// We build a different physics mesh for dynamic objects, so we need to keep track of which mesh we are building.
	struct ModelProcessingKey
	{
		ModelProcessingKey(const URLString& URL_, PhysicsObject::ShapeType physics_shape_type_) : URL(URL_), physics_shape_type(physics_shape_type_) {}

		bool operator == (const ModelProcessingKey& other) const { return URL == other.URL && physics_shape_type == other.physics_shape_type; }

		URLString URL;
		PhysicsObject::ShapeType physics_shape_type;
	};
	struct ModelProcessingKeyHasher
	{
		size_t operator() (const ModelProcessingKey& key) const
		{
			std::hash<string_view> h;
			return h(key.URL);
		}
	};


	struct AudioProcessingKey
	{
		AudioProcessingKey(const URLString& URL_, bool mem_map_file_) : URL(URL_), mem_map_file(mem_map_file_) {}

		bool operator == (const AudioProcessingKey& other) const { return URL == other.URL && mem_map_file == other.mem_map_file; }

		URLString URL;
		bool mem_map_file;
	};
	struct AudioProcessingKeyHasher
	{
		size_t operator() (const AudioProcessingKey& key) const
		{
			std::hash<string_view> h;
			return h(key.URL);
		}
	};

	// Models being loaded or already loaded.
	// We have this set so that we don't process the same model from multiple LoadModelTasks running in parallel.
	std::unordered_set<ModelProcessingKey, ModelProcessingKeyHasher> models_processing;

	// Audio files being loaded or already loaded.
	// We have this set so that we don't process the same audio from multiple LoadAudioTasks running in parallel.
	std::unordered_set<AudioProcessingKey, AudioProcessingKeyHasher> audio_processing;

	std::unordered_set<std::string> script_content_processing;

	//std::unordered_set<UID, UIDHasher> scatter_info_processing;

	std::set<WorldObjectRef> objs_with_lightmap_rebuild_needed;

	


	struct tls_config* client_tls_config;

	PCG32 rng;

	glare::AudioEngine audio_engine;
	UndoBuffer undo_buffer;

	glare::AudioSourceRef wind_audio_source;

	Timer last_footstep_timer;
	int last_foostep_side;

	double last_animated_tex_time;
	double last_model_and_tex_loading_time;
	double last_eval_script_time;
	int last_num_gif_textures_processed;
	int last_num_mp4_textures_processed;
	int last_num_scripts_processed;

	Timer time_since_object_edited; // For undo edit merging.
	bool force_new_undo_edit; // // Multiple edits using the object editor, in a short timespan, will be merged together, unless force_new_undo_edit is true (is set when undo or redo is issued).
	std::map<UID, UID> recreated_ob_uid; // Map from old object UID to recreated object UID when an object deletion is undone.

	std::map<uint64, UID> restored_ob_create_tokens; // Map from the CreateObject token sent to recreate an object, when its deletion is undone, to its old UID.  Used to add to recreated_ob_uid.

	GLUIRef gl_ui;
	GestureUI gesture_ui; // Draws gesture buttons, also selfie and enable mic button
	ObInfoUI ob_info_ui; // For object info and hyperlinks etc.
	MiscInfoUI misc_info_ui; // For showing messages from the server, vehicle speed etc.
	HeadUpDisplayUI hud_ui; // Draws stuff like markers for other avatars
	ChatUI chat_ui; // Draws chat user-interface, showing chat from other users plus the line edit for chatting.
	Reference<KeyHelpUI> key_help_ui; // On-screen help listing keys and their actions, for the current mode(s).
	Reference<BuilderAIUI> builder_ai_ui; // The "Builder AI" panel: chat interface for asking the AI to build things.
	Reference<PhotoModeUI> photo_mode_ui;
	Reference<GearInventoryUI> gear_inventory_ui;
	Reference<MiniMap> minimap;
	Reference<LuaScriptUI> lua_script_ui; // UI widgets created by Lua scripts.
	Reference<LuaScriptParticles> lua_script_particles; // Particle emitters created by Lua scripts.
	Reference<ParticleEmitter> precipitation_emitter; // Rain, snow etc. from the world settings.  Follows the camera.  Null if precipitation is off.
	Reference<ScriptMessageUI> script_message_ui; // Messages shown by Lua scripts with showMessageToUser().

	bool running_destructor;

	BiomeManager* biome_manager;

	DownloadingResourceQueue download_queue;
	Timer download_queue_sort_timer;
	Timer load_item_queue_sort_timer;

	LoadItemQueue load_item_queue;

	SocketBufferOutStream scratch_packet;

	js::Vector<Vec4f, 16> temp_av_positions;

	std::unordered_map<URLString, DownloadingResourceInfo, URLStringHasher> URL_to_downloading_info; // Map from URL to info about the resource, for currently downloading resources.

	std::unordered_map<ModelProcessingKey, std::set<UID>, ModelProcessingKeyHasher> loading_model_URL_to_world_ob_UID_map;
	std::unordered_map<URLString, std::set<UID>, URLStringHasher> loading_model_URL_to_avatar_UID_map;

	std::unordered_map<URLString, std::set<UID>, URLStringHasher> loading_texture_URL_to_world_ob_UID_map;
	std::unordered_map<URLString, std::set<UID>, URLStringHasher> loading_texture_URL_to_avatar_UID_map;

	std::unordered_map<OpenGLTextureKey, std::set<UID>, URLStringHasher> loading_texture_key_to_hypercard_UID_map;

	std::unordered_map<AudioProcessingKey, std::set<UID>, AudioProcessingKeyHasher> loading_audio_URL_to_world_ob_UID_map;

	std::unordered_map<std::string, std::set<UID>> loading_script_contents_to_world_ob_UID_map;

	std::unordered_map<URLString, Vec3i, URLStringHasher> loading_mesh_URL_to_chunk_coords_map;
	std::unordered_map<URLString, Vec3i, URLStringHasher> loading_texture_URL_to_chunk_coords_map;

	std::vector<Reference<GLObject> > player_phys_debug_spheres;

	std::vector<Reference<GLObject> > wheel_gl_objects;
	Reference<GLObject> car_body_gl_object;

	Reference<GLObject> mouseover_selected_gl_ob;

	MeshDataLoadingProgress mesh_data_loading_progress;
	Reference<OpenGLMeshRenderData> cur_loading_mesh_data;
	URLString cur_loading_lod_model_url;
	int cur_loading_model_lod_level;
	PhysicsObject::ShapeType cur_loading_physics_shape_type;
	int cur_loading_voxel_subsample_factor;
	PhysicsShape cur_loading_physics_shape;

	// Current loading texture information
	Map2DRef cur_loading_terrain_map; // Non-null iff we are currently loading a map used for the terrain system into OpenGL.
	OpenGLTextureLoadingProgress tex_loading_progress;

	Reference<glare::FastPoolAllocator> world_ob_pool_allocator;

	std::vector<Reference<ObjectPathController>> path_controllers; // Topologically sorted.

	glare::LinearIterSet<Reference<ObjectMoveToController>, ObjectMoveToControllerRefHash> active_move_to_controllers; // Controllers for scripted moveTo()/rotateTo() moves.
	std::vector<Reference<ObjectMoveToController>> temp_move_to_controllers; // temp vector

	UID client_avatar_uid; // When we connect to a server, the server assigns a UID to the client/avatar.
	uint32 server_protocol_version;
	uint32 server_capabilities;

	uint64 frame_num;
	size_t next_lod_changes_begin_i;

	MicReadStatus mic_read_status;

	IPAddress server_ip_addr;

	Reference<TerrainSystem> terrain_system;
	Reference<TerrainDecalManager> terrain_decal_manager;
	Reference<SnowTrackMap> snow_track_map; // Tracks are only drawn if the shaders support them, see SNOW_TRACKS_SUPPORT in OpenGLEngine.cpp.

	TerrainMaskBrush terrain_mask_brush;
	bool terrain_mask_painting_enabled;
	Reference<TerrainEditor> terrain_editor;

	Reference<ParticleManager> particle_manager;

	Reference<AsyncTextureLoader> async_texture_loader;

	glare::StackAllocator stack_allocator;
	Reference<glare::Allocator> worker_allocator;

	mutable glare::ArenaAllocator arena_allocator;


	Mutex particles_creation_buf_mutex;
	js::Vector<Particle, 16> particles_creation_buf GUARDED_BY(particles_creation_buf_mutex);

private:
	ProximityLoader proximity_loader;
	float load_distance, load_distance2;
public:
	enum ServerConnectionState
	{
		ServerConnectionState_NotConnected,
		ServerConnectionState_Connecting,
		ServerConnectionState_Connected
	};
	ServerConnectionState connection_state;

	bool received_world_settings_since_connect_or_world_change; // Have we received a WorldSettingsInitialSendMessage since connecting to the server?

	// If true, the render time (clouds, water, animations etc.), animated texture time and global time (object scripts etc.) are held at a fixed value,
	// so that frames rendered at different times, in different runs, look the same.  Set when doing GPU time measurement.
	bool freeze_time;

	UserID logged_in_user_id;
	std::string logged_in_user_name;
	uint32 logged_in_user_flags;
	AvatarSettings logged_in_avatar_settings; // Last avatar settings received from server in a LoggedInMessage.
	GearItems logged_in_equipped_gear; // Last equipped gear settings received from server in a LoggedInMessage.

	bool server_using_lod_chunks; // Should be equal to !world_state->lod_chunks.empty(), cached in a boolean.

	bool server_has_basis_textures;
	bool server_has_bc13_ktx2_textures; // Does the server generate _bc13.ktx2 (BC1/BC3) textures?  See Protocol::TEXTURE_BC13_KTX2_SUPPORT.

	// If override_sun_angles is set (by the --sun_angles command line option), these sun angles are used instead of the world settings sun angles.
	bool override_sun_angles;
	float override_sun_theta; // Angle from vertical (radians)
	float override_sun_phi;   // Azimuth angle (radians)

	// The texture file formats to use, given what the server provides and what the GPU supports.
	// Cached: updated by updateTextureFormatPreferences() when the server capabilities are received and when opengl_engine is set.
	TextureFormatPreferences tex_format_prefs;
	void updateTextureFormatPreferences();
	bool server_has_basisu_terrain_detail_maps;
	bool server_has_optimised_meshes;
	int server_opt_mesh_version;

	bool shown_object_modification_error_msg;

	Reference<GLObject> ob_placement_beam;
	Reference<GLObject> ob_placement_marker;

	Reference<GLObject> voxel_edit_marker;
	bool voxel_edit_marker_in_engine;
	Reference<GLObject> voxel_edit_face_marker;
	bool voxel_edit_face_marker_in_engine;

	UIInterface* ui_interface;

	Timer total_timer;
	Timer discovery_udp_packet_timer;


	bool SHIFT_down, CTRL_down, A_down, W_down, S_down, D_down, space_down, C_down, left_down, right_down, up_down, down_down, B_down;

	js::Vector<Reference<ThreadMessage>, 16> temp_msgs;

	URLParseResults last_url_parse_results;

	struct Notification
	{
		double creation_time;
		GLUITextViewRef text_view;
	};
	std::list<Notification> notifications;

	Reference<SubstrataLuaVM> lua_vm;

	ScriptTimerQueue script_timer_queue;
	std::vector<ScriptTimerQueueTimer> temp_triggered_timers;

	struct ContactAddedEvent
	{
		WorldObjectRef ob;
	};

	ScriptedObjectProximityChecker scripted_ob_proximity_checker;

	ParcelID cur_in_parcel_id;

	bool last_cursor_movement_was_from_mouse; // as opposed to from gamepad moving crosshair.
	bool last_input_was_touch;
	const bool is_probably_touch_device; // e.g. a phone or tablet.  If false, there may still be touch input, see touchInputReceived().

	bool sent_perform_gesture_without_stop_gesture;

	// Info stored about an upload to the GPU using a PBO while it is taking place
	struct PBOAsyncTextureUploading : public UploadingTextureUserInfo
	{
		OpenGLTextureKey path;
		URLString URL;
		Reference<TextureData> tex_data;
		Reference<OpenGLTexture> opengl_tex;
		Map2DRef terrain_map;
		bool loading_into_existing_opengl_tex;
	};


	struct AsyncGeometryUploading : public UploadingGeometryUserInfo
	{
		URLString lod_model_url;
		int ob_model_lod_level;
		PhysicsObject::ShapeType physics_shape_type;
		PhysicsShape physics_shape;
		int voxel_subsample_factor;
	};
	

	js::Vector<AsyncUploadedGeometryInfo, 16> temp_uploaded_geom_infos;
	js::Vector<PBOAsyncUploadedTextureInfo, 16> temp_loaded_texture_infos;

	Reference<glare::FastPoolAllocator> texture_loaded_msg_allocator; // For TextureLoadedThreadMessage

	bool low_memory_mode; // True on memory-constrained devices (e.g. mobile/iPad web clients), or when forced via ?low_memory=1 / --low_memory. Reduces GPU/CPU memory usage (disables offscreen renderbuffers, lightmaps, etc.).
	int min_object_lod_level; // Minimum object LOD level to request (-1 normally, 0 in low_memory_mode to avoid downloading 4K LOD -1 textures and meshes).
	float lod_chunk_dist_threshold2; // Squared distance threshold.  Objects in LOD chunks closer than this (xy distance from the camera to the closest point in the chunk) are shown individually, further chunks are shown as the combined LOD chunk mesh.
	float lod_chunk_dist_threshold2_chunk_coords; // In coords where chunks are 1 unit wide.
	bool use_lightmaps;
	Timer retry_connection_timer;


	ThreadManager opengl_worker_thread_manager;

	Reference<OpenGLUploadThread> opengl_upload_thread;

	Reference<PBOPool> pbo_pool;
	PBOAsyncTextureUploader pbo_async_tex_loader;
	Reference<VBOPool> vbo_pool;
	Reference<VBOPool> index_vbo_pool;
	AsyncGeometryUploader async_geom_loader;
	AsyncGeometryUploader async_index_geom_loader;

	Reference<AnimatedTextureManager> animated_texture_manager;

	IMFDXGIDeviceManager* device_manager;
	ID3D11Device* d3d_device;

	std::vector<std::string> navigation_stack;

	URLWhitelist url_whitelist;

	bool ui_hidden;

	// Video recording (Shift+V)
	VideoRecorder video_recorder;
	AsyncFrameGrabberRef video_frame_grabber;
	std::vector<AsyncFrameGrabber::GrabbedFrame> temp_grabbed_frames;
	int video_w, video_h;
	bool stop_video_recording_requested; // Set by key handlers, handled in updateVideoRecording() where the GL context is current.
	bool saving_video; // True from the start of a recording until its VideoEncodeTask has finished encoding and saving the video.
	glare::TaskManager* video_encode_task_manager; // Runs VideoEncodeTasks.  Lazily created.
	GLUITextViewRef video_recording_indicator; // Shows 'REC', the elapsed time and the max duration at the top middle of the screen while recording.

	bool only_load_most_important_obs;

	double last_ping_send_time;

	TimerQueue timer_queue;

	bool draw_chunks; // Just for debugging

	// Local paths of textures the server is generating (e.g. the basis or LOD versions of a newly uploaded texture).  Objects show a placeholder for these.
	// Added to on ResourceBeingProcessedMessage, or ResourceDownloadFailedMessage with Reason_BeingProcessed.  Removed from on NewResourceOnServerMessage.
	// Main thread only.
	std::unordered_set<OpenGLTextureKey, OpenGLTextureKeyHasher> tex_paths_being_server_processed;

	OpenGLTextureRef processing_placeholder_texture;

	// We send a random token to the server in the UID field of WorldObject in the CreateObject message. (See nextCreateObjectToken() also).
	// The server then returns it in a CreateObjectResponse message as client_token, with the object_uid of the object it created.
	// In this way we can select the object with object_uid when it is created, so that newly created objects are selected.
	// We only send a token for objects we actually want to be selected - we don't want to select summoned vehicles, objects that are created by scripts etc.
	uint64 last_create_object_token;
	UID last_created_ob_UID;

	// CreateObjectTracker tokens [select_created_begin_token, select_created_end_token) are for objects from the last createObjectsAndSelectThem() call, which are added to the selection
	// when they arrive.  Empty range when there are no such objects still to arrive.
	uint64 select_created_begin_token;
	uint64 select_created_end_token;
	size_t num_created_obs_selected; // Number of objects from the range that have been added to the selection so far.
};
