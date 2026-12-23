/*=====================================================================
MainWindow.h
------------
Copyright Glare Technologies Limited 2024 -
=====================================================================*/
#pragma once


#include "UIInterface.h"
#include "GUIClient.h"
#include "CredentialManager.h"
#include <graphics/ImageMap.h>
#include <utils/ArgumentParser.h>
#include <utils/ThreadManager.h>
#include <deque>
#include <map>
#include <utils/Timer.h>
#include <utils/ComObHandle.h>
#include <utils/SocketBufferOutStream.h>
#include <utils/UniqueRef.h>
#include <utils/ThreadSafeQueue.h>
#include <QtWidgets/QMainWindow>
#include <QtCore/QPointer>
#include <string>
namespace Ui { class MainWindow; }
namespace glare { class TaskManager; }
class QSettings;
class QSettingsStore;
class UserDetailsWidget;
class URLWidget;
class QLabel;
class LogWindow;
class QMimeData;
struct ID3D11Device;
struct IMFDXGIDeviceManager;
struct _SDL_GameController;
class RenderStatsWidget;
class MiniDmpSender;
class MCPRenderRequest;
class GPUTimeMeasurement;
class VoxelsParcelImportDialog;
class ScriptEditorWindow;


class MainWindow final : public QMainWindow, public PrintOutput, public UIInterface
{
	Q_OBJECT
public:
	MainWindow(const std::string& base_dir_path, const std::string& appdata_path, const ArgumentParser& args, QSettings* settings, QWidget* parent = 0); // settings must outlive the MainWindow.
	~MainWindow();

	void initialiseUI();
	void afterGLInitInitialise(); // Called after glWigget and OpenGLEngine has been initialised.

	void logAndConPrintMessage(const std::string& msg); // Print to console, and appends to LogWindow log display.

	void hideAllDockWidgets();

	// PrintOutput interface
	virtual void print(const std::string& s) override; // Print a message and a newline character.
	virtual void printStr(const std::string& s) override; // Print a message without a newline character.

	// Semicolon is for intellisense, see http://www.qtsoftware.com/developer/faqs/faq.2007-08-23.5900165993
signals:;
	void resolutionChanged(int, int);

private slots:;
	void on_actionAvatarSettings_triggered();
	void on_actionAddObject_triggered();
	void on_actionAddHypercard_triggered();
	void on_actionAdd_Text_triggered();
	void on_actionAdd_Voxels_triggered();
	void on_actionAdd_Spotlight_triggered();
	void on_actionAdd_Seat_triggered();
	void on_actionAdd_Particle_Emitter_triggered();
	void on_actionAdd_Portal_triggered();
	void on_actionAdd_Web_View_triggered();
	void on_actionAdd_Video_triggered();
	void on_actionAdd_Audio_Source_triggered();
	void on_actionAdd_Decal_triggered();
	void on_actionCopy_Object_triggered();
	void on_actionPaste_Object_triggered();
	void on_actionCloneObject_triggered();
	void on_actionDeleteObject_triggered();
	void on_actionReset_Layout_triggered();
	void on_actionLogIn_triggered();
	void on_actionSignUp_triggered();
	void on_actionLogOut_triggered();
	void on_actionShow_Parcels_triggered();
	void on_actionFly_Mode_triggered();
	void on_actionThird_Person_Camera_triggered();
	void on_actionGoToMainWorld_triggered();
	void on_actionGoToPersonalWorld_triggered();
	void on_actionGo_to_CryptoVoxels_World_triggered();
	void on_actionGo_to_Parcel_triggered();
	void on_actionGo_to_Position_triggered();
	void on_actionSet_Start_Location_triggered();
	void on_actionGo_To_Start_Location_triggered();
	void on_actionFind_Object_triggered();
	void on_actionList_Objects_Nearby_triggered();
	void on_actionExport_view_to_Indigo_triggered();
	void on_actionTake_Screenshot_triggered();
	void on_actionShow_Screenshot_Folder_triggered();
	void on_actionAbout_Substrata_triggered();
	void on_actionOptions_triggered();
	void on_actionUndo_triggered();
	void on_actionRedo_triggered();
	void on_actionShow_Log_triggered();
	void on_actionBake_Lightmaps_fast_for_all_objects_in_parcel_triggered();
	void on_actionBake_lightmaps_high_quality_for_all_objects_in_parcel_triggered();
	void on_actionRemove_lightmaps_for_all_objects_in_parcel_triggered();
	void on_actionSummon_Bike_triggered();
	void on_actionSummon_Hovercar_triggered();
	void on_actionSummon_Boat_triggered();
	void on_actionSummon_Jet_Ski_triggered();
	void on_actionSummon_Snowboard_triggered();
	void on_actionSummon_Car_triggered();
	void on_actionMute_Audio_toggled(bool checked);
	void on_actionSave_Object_To_Disk_triggered();
	void on_actionSave_Parcel_Objects_To_Disk_triggered();
	void on_actionLoad_Objects_From_Disk_triggered();
	void on_actionImport_Voxels_Parcel_triggered();
	void on_actionDelete_All_Parcel_Objects_triggered();
	void on_actionEnter_Fullscreen_triggered();
	void on_actionGo_Back_triggered();
	void on_actionOpen_Gear_Inventory_triggered();
	void on_actionConvert_Selected_Object_To_Gear_Item_triggered();

	void diagnosticsWidgetChanged();
	void diagnosticsReloadTerrain();
	void diagnosticsScrollChanged();
	void sendChatMessageSlot();
	void sendLightmapNeededFlagsSlot();

	void glWidgetMousePressed(QMouseEvent* e);
	void glWidgetMouseReleased(QMouseEvent* e);
	void glWidgetMouseDoubleClicked(QMouseEvent* e);
	void glWidgetMouseMoved(QMouseEvent* e);
	void glWidgetKeyPressed(QKeyEvent* e);
	void glWidgetkeyReleased(QKeyEvent* e);
	void glWidgetFocusOut();
	void glWidgetMouseWheelEvent(QWheelEvent* e);
	void gamepadButtonXChanged(bool pressed);
	void gamepadButtonAChanged(bool pressed);
	void glWidgetViewportResized(int w, int h);
	void buildImGuiUI(); // Called from GlWidget::paintGL() while building an ImGui frame.  Builds the ImGui info window.
	void onIndigoViewDockWidgetVisibilityChanged(bool v);
	void glWidgetCutShortcutTriggered();
	void glWidgetCopyShortcutTriggered();
	void glWidgetPasteShortcutTriggered();

	void enterFullScreenMode();
	void exitFromFullScreenMode();

	void objectTransformEditedSlot();
	void objectEditedSlot();
	void openScriptEditorSlot();
	void objectEditorScriptTextEditedSlot();
	void parcelEditedSlot();
	void worldSettingsChangedSlot();
	void environmentSettingChangedSlot();
	void bakeObjectLightmapSlot(); // Bake the currently selected object lightmap
	void bakeObjectLightmapHighQualSlot(); // Bake the currently selected object lightmap
	void removeLightmapSignalSlot();
	void posAndRot3DControlsToggledSlot();
	void URLChangedSlot();
	void materialSelectedInBrowser(const std::string& path);
	void updateObjectEditorObTransformSlot();
	void handleURL(const QUrl& url);
	void openServerScriptLogSlot();
public:
	bool connectedToUsersWorldOrGodUser();
	void webViewMouseDoubleClicked(QMouseEvent* e);

	// Render the current world scene (from the current camera) to an offscreen buffer at the given resolution, and return the
	// image (3-channel RGB).  The caller is responsible for having positioned the camera and waited for the scene to finish
	// loading for that position (see GUIClient::isSceneFullyLoaded), since objects stream in based on camera position.
	// horizontal_fov is the horizontal field of view in radians, or 0 to use the camera's current lens.
	// NOTE: MUST be called on the GUI (GL) thread, as it makes the GL context current and issues draw calls.
	ImageMapUInt8Ref renderCurrentViewToImageMap(int viewport_w, int viewport_h, float horizontal_fov, bool show_ui); // If show_ui is true, draws the UI overlays and renders at the window's size, ignoring viewport_w and viewport_h.

	// Enqueue a render request from another thread (e.g. an MCP handler thread).  Thread-safe.  The request is processed on
	// the GUI thread by processMCPRenderRequests(); the caller waits on req->condition for req->done.
	void enqueueMCPRenderRequest(const Reference<MCPRenderRequest>& req);
private:
#if (QT_VERSION >= QT_VERSION_CHECK(6, 0, 0))
	bool nativeEvent(const QByteArray& event_type, void* message, qintptr* result);
#else
	bool nativeEvent(const QByteArray& event_type, void* message, long* result) override;
#endif
	virtual void closeEvent(QCloseEvent* event) override;
	virtual void timerEvent(QTimerEvent* event) override;
	virtual void changeEvent(QEvent *event) override;
	void startMainTimer();
	void visitSubURL(const std::string& URL); // Visit a substrata 'sub://' URL.  Checks hostname and only reconnects if the hostname is different from the current one.
	void doObjectSelectionTraceForMouseEvent(QMouseEvent* e);
private:
	void updateStatusBar();
	void updateDiagnostics();
	void runScreenshotCode();
	void processMCPRenderRequests(); // Called each frame from timerEvent (GUI thread) to service queued MCP render requests.
	void startMCPClientServerIfEnabled(); // Starts the local MCP HTTP endpoint if enabled in settings.
	void stopMCPClientServer(); // Fails any outstanding MCP render requests and stops the local MCP endpoint listener, if running.
	void cancelMCPRenderRequests(); // Fail any queued or in-progress MCP render requests, waking up MCP worker threads blocked waiting on them.

	Mutex mcp_render_queue_mutex;
	std::deque<Reference<MCPRenderRequest>> mcp_render_queue; // Requests waiting to be processed.  Guarded by mcp_render_queue_mutex.
	Reference<MCPRenderRequest> mcp_active_render_request; // The request currently being processed (GUI-thread only).  Null if none.
	ThreadManager mcp_web_thread_manager; // Runs the WebListenerThread for the local MCP endpoint, if enabled.

	ThreadManager voxels_parcel_import_thread_manager; // Runs a VoxelsParcelImportThread while an Edit > Import Voxels Parcel import is in progress.
	ThreadSafeQueue<std::string> voxels_parcel_import_log_queue; // Log lines from the VoxelsParcelImportThread to the VoxelsParcelImportDialog.
	QPointer<VoxelsParcelImportDialog> voxels_parcel_import_dialog; // Null once the user has closed it, as it deletes itself.

	virtual void dragEnterEvent(QDragEnterEvent* event) override;
	virtual void dropEvent(QDropEvent* event) override;

	void handlePasteOrDropMimeData(const QMimeData* mime_data);

	void scriptChangedInEditor(UID ob_uid, ScriptEditorWindow* editor);
	UserID getObjectCreatorID(UID ob_uid); // Returns an invalid UserID if the object is not loaded.
	void updateScriptEditorBlockedNotice(UID ob_uid, ScriptEditorWindow* editor); // Shows on the editor whether on-screen items from the object's script are blocked.
	void unblockScriptUIForObject(UID ob_uid); // Unblocks on-screen items from the object, and from its creator if they are blocked too.

	std::map<UID, ScriptEditorWindow*> script_editors; // Open script editor windows, keyed by object UID.  The windows delete themselves when closed.

public:
	void showErrorNotification(const std::string& msg);
	void showInfoNotification(const std::string& msg);

	//------------------------------------------------- UIInterface -----------------------------------------------------------
	virtual void appendChatMessage(const std::string& msg) override;
	virtual void clearChatMessages() override;
	virtual bool isShowParcelsEnabled() const override;
	virtual void updateOnlineUsersList() override; // Works off world state avatars.
	virtual void showHTMLMessageBox(const std::string& title, const std::string& msg) override;
	virtual void showPlainTextMessageBox(const std::string& title, const std::string& msg) override;

	virtual void logMessage(const std::string& msg) override; // Appends to LogWindow log display.

	virtual void clientConnectedToServer() override; // (Re)starts the local MCP endpoint, so it forwards to the server we just connected to.
	virtual void clientDisconnectingFromServer() override; // Stops the local MCP endpoint and any Voxels parcel import.

	// Lua scripting:
	// A lua script created by the logged in user printed something
	virtual void printFromLuaScript(const std::string& msg, UID object_uid) override;
	virtual void luaErrorOccurred(const std::string& msg, UID object_uid, bool underline_error_line) override;
	virtual void luaWarningOccurred(const std::string& msg, UID object_uid) override;

	virtual void objectDeleted(UID object_uid) override; // Marks the object's script editor window, if open.

	virtual void scriptUIBlockedListsChanged() override; // Updates the blocked notice on open script editor windows.

	// UserDetailsWidget:
	virtual void setTextAsNotLoggedIn() override;
	virtual void setTextAsLoggedIn(const std::string& username) override;

	// Login/signup buttons
	virtual void loginButtonClicked() override;
	virtual void signUpButtonClicked() override;
	virtual void loggedInButtonClicked() override;

	// worldSettingsWidget:
	virtual void updateWorldSettingsControlsEditable() override;

	virtual void updateWorldSettingsUIFromWorldSettings() override;

	virtual bool diagnosticsVisible() override;
	virtual bool showObAABBsEnabled() override;
	virtual bool showPhysicsObOwnershipEnabled() override;
	virtual bool showVehiclePhysicsVisEnabled() override;
	virtual bool showPlayerPhysicsVisEnabled() override;
	virtual bool showLodChunksVisEnabled() override;

	virtual void writeTransformMembersToObject(WorldObject& ob) override;
	virtual void objectLastModifiedUpdated(const WorldObject& ob) override;
	virtual void objectModelURLUpdated(const WorldObject& ob) override;
	virtual void objectLightmapURLUpdated(const WorldObject& ob) override; // Update lightmap URL in UI if we have selected the object.

	virtual void showEditorDockWidget() override;

	// Parcel editor
	virtual void showParcelEditor() override;
	virtual void setParcelEditorForParcel(const Parcel& parcel) override;
	virtual void setParcelEditorEnabled(bool enabled) override;

	// Object editor
	virtual void showObjectEditor() override;
	virtual void setObjectEditorEnabled(bool enabled) override;
	virtual void setObjectEditorControlsEditable(bool editable) override;
	virtual void setObjectEditorFromOb(const WorldObject& ob, int selected_mat_index, bool ob_in_editing_users_world) override; // 
	virtual int getSelectedMatIndex() override; //
	virtual void objectEditorToObject(WorldObject& ob) override;
	virtual void objectEditorObjectPickedUp() override;
	virtual void objectEditorObjectDropped() override;
	virtual bool snapToGridCheckBoxChecked() override;
	virtual double gridSpacing() override;
	virtual bool posAndRot3DControlsEnabled() override;
	virtual void setUIForSelectedObject() override; // Enable/disable delete object action etc..
	virtual void startObEditorTimerIfNotActive() override;
	virtual void startLightmapFlagTimer() override;

	virtual void showAvatarSettings() override;

	virtual void setCamRotationOnMouseDragEnabled(bool enabled) override;
	virtual bool isCursorHidden() override;
	virtual void hideCursor() override;

	virtual void setKeyboardCameraMoveEnabled(bool enabled) override; // 
	virtual bool isKeyboardCameraMoveEnabled() override;

	virtual bool hasFocus() override;

	virtual void setHelpInfoLabelToDefaultText() override;
	virtual void setHelpInfoLabel(const std::string& text) override;

	
	virtual void enableThirdPersonCamera() override;
	virtual void toggleFlyMode() override;
	virtual void toggleThirdPersonCameraMode() override;
	virtual void enableThirdPersonCameraIfNotAlreadyEnabled() override;
	virtual void enableFirstPersonCamera() override;

	virtual void openURL(const std::string& URL) override;

	virtual Vec2i getMouseCursorWidgetPos() override;

	// Credential manager
	virtual std::string getUsernameForDomain(const std::string& domain) override; // Returns empty string if no stored username for domain
	virtual std::string getDecryptedPasswordForDomain(const std::string& domain) override; // Returns empty string if no stored password for domain
	virtual CredentialManager* getCredentialManager() override;

	virtual bool inScreenshotTakingMode() override;
	virtual void takeScreenshot() override;
	virtual void showScreenshots() override;

	virtual void setGLWidgetContextAsCurrent() override;

	virtual Vec2i getGlWidgetPosInGlobalSpace() override; // Get top left of the GLWidget in global screen coordinates.

	virtual void webViewDataLinkHovered(const std::string& text) override;

	// Gamepad
	virtual bool gamepadAttached() override;
	virtual float gamepadButtonL2() override;
	virtual float gamepadButtonR2() override;
	virtual float gamepadAxisLeftX() override;
	virtual float gamepadAxisLeftY() override;
	virtual float gamepadAxisRightX() override;
	virtual float gamepadAxisRightY() override;


	// OpenGL
	virtual bool supportsSharedGLContexts() const override;
	virtual void* makeNewSharedGLContext()  override;
	virtual void makeGLContextCurrent(void* context) override;

	virtual void* getID3D11Device() const override;

	// File selection
	virtual std::string showOpenFileDialog(const std::string& caption, const std::vector<FileTypeFilter>& file_type_filters, const std::string& settings_key, int file_picker_id) override; // Returns path to file selected or empty string if cancelled.
	//------------------------------------------------- End UIInterface -----------------------------------------------------------

public:

	std::string base_dir_path;
	std::string appdata_path;
private:
	ArgumentParser parsed_args;

	Timer total_timer;

public:
	Ui::MainWindow* ui;

	SocketBufferOutStream scratch_packet;
	
	std::string screenshot_output_path;
	bool run_as_screenshot_slave;
	Reference<MySocket> screenshot_command_socket;
	bool taking_map_screenshot;
	bool taking_gear_screenshot;
	GearItemRef screenshot_gear_item; // Gear item to render when taking_gear_screenshot is true
	WorldObjectRef screenshot_gear_world_ob; // Temp WorldObject used to drive gear model loading for gear screenshots
	bool screenshot_gear_model_load_started; // Set when we have called loadModelForObject for the gear model
	bool test_screenshot_taking;
	UniqueRef<GPUTimeMeasurement> gpu_time_measurement; // Non-null if running with --measure_gpu_times.  The client exits when it is done.
	bool window_size_from_command_line; // True if --window_size set the window size, in which case we don't save the window geometry on exit.
	int screenshot_highlight_parcel_id;
	int screenshot_width_px;
	float screenshot_ortho_sensor_width_m;
	Vec3d screenshot_campos;
	Vec3d screenshot_camangles;
	
	Timer time_since_last_screenshot;
	Timer time_since_last_waiting_msg;
	Timer screenshot_loading_timer;

	
	QSettings* settings; // Not owned
	Reference<QSettingsStore> settings_store;

	UserDetailsWidget* user_details;
	URLWidget* url_widget;

	double last_timerEvent_CPU_work_elapsed;
	double last_updateGL_time;
private:
	// Where the user has scrolled the diagnostics text to.  Tracked here rather than read back off the widget before
	// each refresh: QPlainTextEdit lays out lazily, so the scrollbar range isn't final immediately after setPlainText(),
	// and restoring a position then lands slightly off.  Reading that back the next frame would compound the error, so
	// diagnosticsScrollChanged() ignores the scrollbar movement our own refresh causes.
	int diagnostics_scroll_pos_v, diagnostics_scroll_pos_h;
	bool updating_diagnostics_text;

	bool need_help_info_dock_widget_position; // We may need to position the Help info dock widget to the bottom right of the GL view.
	// But we need to wait until the gl view has been resized before we do this, so set this flag to do in a timer event.
	
	QTimer* update_ob_editor_transform_timer;
	QTimer* lightmap_flag_timer;
	int main_timer_id; // ID of Main QT timer.

public:
#if defined(_WIN32)
	ComObHandle<ID3D11Device> d3d_device;
	ComObHandle<IMFDXGIDeviceManager> device_manager;
#endif

	LogWindow* log_window;

	bool in_CEF_message_loop;
	bool should_close;
	bool closing; // Timer events keep firing after closeEvent(), annoyingly, so keep track of if we are closing the Window, in which case we can early-out of timerEvent().
	bool running_destructor;

	Reference<OpenGLEngine> opengl_engine;
	
	GUIClient gui_client;

	CredentialManager credential_manager;

	glare::TaskManager* main_task_manager;
	glare::TaskManager* high_priority_task_manager;

	Reference<glare::Allocator> main_mem_allocator;

	//struct _SDL_GameController* game_controller;
	QByteArray pre_fullscreen_window_state;

	Reference<RenderStatsWidget> CPU_render_stats_widget;
	Reference<RenderStatsWidget> GPU_render_stats_widget;

	MiniDmpSender* minidump_sender;
};
