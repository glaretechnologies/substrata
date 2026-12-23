/*=====================================================================
MainWindow.cpp
--------------
Copyright Glare Technologies Limited 2024 -
=====================================================================*/


#ifdef _MSC_VER // Qt headers suppress some warnings on Windows, make sure the warning suppression doesn't propagate to our code. See https://bugreports.qt.io/browse/QTBUG-26877
#pragma warning(push, 0) // Disable warnings
#endif
#include "MainWindow.h"
#include "ui_MainWindow.h"
#include "AboutDialog.h"
#include "ScriptEditorWindow.h"
#include "LuaScriptUI.h"
#include "CreateObjectsDialog.h"
#include "ClientThread.h"
#include "GoToPositionDialog.h"
#include "LogWindow.h"
#include "UserDetailsWidget.h"
#include "AvatarSettingsDialog.h"
#include "AddObjectDialog.h"
#include "AddVideoDialog.h"
#include "MainOptionsDialog.h"
#include "FindObjectDialog.h"
#include "ListObjectsNearbyDialog.h"
#include "ModelLoading.h"
#include "TestSuite.h"
#include "TerrainSystem.h"
#include "GuiClientApplication.h"
#include "LoginDialog.h"
#include "SignUpDialog.h"
#include "GoToParcelDialog.h"
#include <settings/QSettingsStore.h>
#include "URLWidget.h"
#include "URLWhitelist.h"
#include "URLParser.h"
#include "ImGUIDrawing.h"
#include "CEF.h"
#include "ThreadMessages.h"
#include "MeshBuilding.h"
#include "MiniMap.h"
#include "PlayerPhysics.h"
#include "MCPRenderRequest.h"
#include "GPUTimeMeasurement.h"
#include "../shared/Protocol.h"
#include "../shared/Version.h"
#include "../shared/LODGeneration.h"
#include "../shared/ImageDecoding.h"
#include "../shared/MessageUtils.h"
#include "../shared/ParticleParams.h"
#include <QtCore/QMimeData>
#include <QtCore/QSettings>
#include <QtCore/QLoggingCategory>
#include <QtGui/QPalette>
#include <QtGui/QColor>
#include <QtGui/QMouseEvent>
#include <QtGui/QClipboard>
#include <QtGui/QScreen>
#include <QtGui/QDesktopServices>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QErrorMessage>
#include <QtWidgets/QStyle>
#include <QtWidgets/QScrollBar>
#include <QtGamepad/QGamepadManager>
#include <QtGamepad/QGamepad>
#include "../qt/QtUtils.h"
#ifdef _MSC_VER
#pragma warning(pop) // Re-enable warnings
#endif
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
#include "../utils/FileUtils.h"
#include "../utils/FileChecksum.h"
#include "../utils/FileOutStream.h"
#include "../utils/BufferOutStream.h"
#include "../utils/IndigoXMLDoc.h"
#include "MCPClientHandler.h"
#include "LuaBuildScript.h"
#include "VoxelsParcelImporter.h"
#include "VoxelsParcelImportDialog.h"
#include <webserver/WebListenerThread.h>
#include "../utils/LimitedAllocator.h"
#include "../networking/MySocket.h"
#include "../networking/TLSSocket.h"
#include "../graphics/ImageMap.h"
#include "../graphics/FormatDecoderGLTF.h"
#include "../dll/IndigoStringUtils.h"
#include "../dll/include/IndigoException.h"
#include "../indigo/TextureServer.h"
#include "../graphics/PNGDecoder.h"
#include "../graphics/jpegdecoder.h"
#include "../opengl/RenderStatsWidget.h"
#if defined(_WIN32)
#include "../video/WMFVideoReader.h"
#endif
#include "../direct3d/Direct3DUtils.h"
#include "superluminal/PerformanceAPI.h"
#if BUGSPLAT_SUPPORT
#include <BugSplat.h>
#endif


#ifdef _WIN32
#include <d3d11.h>
#include <d3d11_4.h>
#include <windows.h>
#endif

#if defined(_WIN32) || defined(_WIN64)
#else
#include <signal.h>
#endif
#include <OpenGLEngineTests.h>

#include <tracy/Tracy.hpp>


// If we are building on Windows, and we are not in Release mode (e.g. BUILD_TESTS is enabled), then make sure the console window is shown.
#if defined(_WIN32) && defined(BUILD_TESTS)
#pragma comment(linker, "/SUBSYSTEM:CONSOLE")
#endif


static const Colour4f PARCEL_OUTLINE_COLOUR    = Colour4f::fromHTMLHexString("f09a13"); // orange

static std::vector<std::string> qt_debug_msgs;

static FileOutStream* log_file = nullptr;

static QPalette s_system_palette;
static QString s_default_style_name;
static bool s_dark_mode_enabled = false;


static bool systemPaletteLooksDark(const QPalette& palette)
{
	return palette.color(QPalette::Window).lightness() < 128;
}


static bool systemPrefersDarkTheme()
{
#if defined(_WIN32)
	QSettings personalize_settings("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", QSettings::NativeFormat);
	if(personalize_settings.contains("AppsUseLightTheme"))
		return personalize_settings.value("AppsUseLightTheme").toInt() == 0;
#endif

	return systemPaletteLooksDark(s_system_palette);
}


static QPalette makeDarkPalette()
{
	QPalette palette;
	palette.setColor(QPalette::Window, QColor(53, 53, 53));
	palette.setColor(QPalette::WindowText, Qt::white);
	palette.setColor(QPalette::Base, QColor(35, 35, 35));
	palette.setColor(QPalette::AlternateBase, QColor(53, 53, 53));
	palette.setColor(QPalette::ToolTipBase, Qt::white);
	palette.setColor(QPalette::ToolTipText, Qt::white);
	palette.setColor(QPalette::Text, Qt::white);
	palette.setColor(QPalette::Button, QColor(53, 53, 53));
	palette.setColor(QPalette::ButtonText, Qt::white);
	palette.setColor(QPalette::BrightText, Qt::red);
	palette.setColor(QPalette::Link, QColor(42, 130, 218));
	palette.setColor(QPalette::Highlight, QColor(42, 130, 218));
	palette.setColor(QPalette::HighlightedText, Qt::white);
	palette.setColor(QPalette::Disabled, QPalette::Text, QColor(127, 127, 127));
	palette.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(127, 127, 127));
	return palette;
}


static QString darkAppStyleSheet()
{
	return
		"QWidget, QDialog, QLabel, QGroupBox, QCheckBox, QRadioButton { color: #f0f0f0; }"
		"QWidget:disabled, QLabel:disabled, QGroupBox:disabled, QCheckBox:disabled, QRadioButton:disabled { color: #7f7f7f; }"
		"QGroupBox { border: 1px solid #5a5a5a; margin-top: 1ex; }"
		"QGroupBox:disabled { border: 1px solid #4a4a4a; }"
		"QGroupBox::title { subcontrol-origin: margin; left: 8px; padding: 0 3px; }"
		"QDockWidget::title { padding-left: 6px; }"
		"QDockWidget::close-button, QDockWidget::float-button {"
		"  background-color: #5a5a5a; border: 1px solid #7a7a7a; border-radius: 2px;"
		"}"
		"QDockWidget::close-button:hover, QDockWidget::float-button:hover { background-color: #6a6a6a; }"
		"QDockWidget::close-button:pressed, QDockWidget::float-button:pressed { background-color: #4a4a4a; }"
		"QTabWidget::pane { border: 1px solid #4a4a4a; top: -1px; }"
		"QTabBar::tab { background: #3a3a3a; color: #f0f0f0; border: 1px solid #5a5a5a; padding: 4px 12px; }"
		"QTabBar::tab:selected { background: #2f2f2f; color: #ffffff; border-bottom-color: #2f2f2f; }"
		"QTabBar::tab:!selected { margin-top: 2px; }"
		"QTabBar::tab:hover { background: #454545; }"
		"QTabBar::tab:disabled { background: #2a2a2a; color: #7f7f7f; border-color: #464646; }"
		"QToolButton { color: #f0f0f0; background: transparent; border: 1px solid transparent; padding: 2px 6px; }"
		"QToolButton:hover { color: #ffffff; background: #3d3d3d; border: 1px solid #5f5f5f; border-radius: 3px; }"
		"QToolButton:pressed { color: #ffffff; background: #2f2f2f; border: 1px solid #5f5f5f; border-radius: 3px; }"
		"QToolButton:disabled { color: #7f7f7f; }"
		"QMenuBar { background-color: #2f2f2f; color: #f0f0f0; }"
		"QMenuBar::item { background: transparent; padding: 4px 8px; }"
		"QMenuBar::item:selected { background: #3c3c3c; }"
		"QMenu { background-color: #2f2f2f; color: #f0f0f0; border: 1px solid #4a4a4a; }"
		"QMenu::item:selected { background-color: #3f6fb5; color: #ffffff; }"
		"QMenu::separator { height: 1px; background: #4a4a4a; margin: 4px 8px; }"
		"QPushButton { background-color: #3a3a3a; color: #f0f0f0; border: 1px solid #626262; border-radius: 4px; padding: 2px 10px; min-height: 20px; }"
		"QPushButton:hover { background-color: #464646; }"
		"QPushButton:pressed { background-color: #2f2f2f; }"
		"QPushButton:disabled { background-color: #2a2a2a; color: #8a8a8a; border: 1px solid #4c4c4c; border-radius: 4px; }"
		"QLineEdit, QTextEdit, QPlainTextEdit, QAbstractSpinBox, QComboBox {"
		"  background-color: #2c2c2c; color: #f0f0f0; border: 1px solid #565656; selection-background-color: #3f6fb5; selection-color: #ffffff;"
		"}"
		"QLineEdit:disabled, QTextEdit:disabled, QPlainTextEdit:disabled, QAbstractSpinBox:disabled, QComboBox:disabled {"
		"  background-color: #252525; color: #7f7f7f; border: 1px solid #464646;"
		"}"
		"QComboBox QAbstractItemView { background-color: #2c2c2c; color: #f0f0f0; selection-background-color: #3f6fb5; selection-color: #ffffff; }"
		"QListView, QTreeView, QTableView { background-color: #2c2c2c; color: #f0f0f0; }"
		"QSlider::groove:horizontal { height: 4px; background: #4a4a4a; border-radius: 2px; }"
		"QSlider::sub-page:horizontal { background: #7a7a7a; border-radius: 2px; }"
		"QSlider::add-page:horizontal { background: #4a4a4a; border-radius: 2px; }"
		"QSlider::handle:horizontal { width: 10px; margin: -6px 0; background: #2f87de; border: 1px solid #58a8f0; border-radius: 1px; }"
		"QSlider::groove:vertical { width: 4px; background: #4a4a4a; border-radius: 2px; }"
		"QSlider::sub-page:vertical { background: #7a7a7a; border-radius: 2px; }"
		"QSlider::add-page:vertical { background: #4a4a4a; border-radius: 2px; }"
		"QSlider::handle:vertical { height: 10px; margin: 0 -6px; background: #2f87de; border: 1px solid #58a8f0; border-radius: 1px; }"
		"QScrollBar:vertical { background: #2f2f2f; width: 14px; margin: 0; border: 1px solid #4a4a4a; }"
		"QScrollBar::handle:vertical { background: #6c6c6c; min-height: 24px; border: 1px solid #838383; border-radius: 2px; }"
		"QScrollBar::handle:vertical:hover { background: #7a7a7a; }"
		"QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }"
		"QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: #2f2f2f; }"
		"QScrollBar:horizontal { background: #2f2f2f; height: 14px; margin: 0; border: 1px solid #4a4a4a; }"
		"QScrollBar::handle:horizontal { background: #6c6c6c; min-width: 24px; border: 1px solid #838383; border-radius: 2px; }"
		"QScrollBar::handle:horizontal:hover { background: #7a7a7a; }"
		"QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0px; }"
		"QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal { background: #2f2f2f; }";
}


#if defined(_WIN32)
static void setNativeWindowsDarkTitleBar(QWidget* widget, bool enable_dark)
{
	if(widget == NULL)
		return;

	const HWND hwnd = (HWND)widget->winId();
	if(hwnd == NULL)
		return;

	typedef HRESULT (WINAPI* DwmSetWindowAttributeFn)(HWND, DWORD, LPCVOID, DWORD);
	const HMODULE dwm = LoadLibraryA("dwmapi.dll");
	if(dwm == NULL)
		return;

	DwmSetWindowAttributeFn fn = (DwmSetWindowAttributeFn)GetProcAddress(dwm, "DwmSetWindowAttribute");
	if(fn)
	{
		BOOL use_dark = enable_dark ? TRUE : FALSE;
		const DWORD DWMWA_USE_IMMERSIVE_DARK_MODE_NEW = 20;
		const DWORD DWMWA_USE_IMMERSIVE_DARK_MODE_OLD = 19;

		fn(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE_NEW, &use_dark, sizeof(use_dark));
		fn(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE_OLD, &use_dark, sizeof(use_dark));
	}

	FreeLibrary(dwm);
}


static void applyNativeWindowsTitleBarTheme(bool use_dark_mode)
{
	const QWidgetList top_level_widgets = QApplication::topLevelWidgets();
	for(int i=0; i<top_level_widgets.size(); ++i)
		setNativeWindowsDarkTitleBar(top_level_widgets[i], use_dark_mode);
}
#endif


static void applyThemeFromSettings(const QSettings& settings)
{
	const bool use_dark_mode = settings.value(MainOptionsDialog::darkModeKey(), /*default val=*/systemPrefersDarkTheme()).toBool();
	s_dark_mode_enabled = use_dark_mode;

	if(use_dark_mode)
	{
		if(!s_default_style_name.isEmpty())
			QApplication::setStyle(s_default_style_name);
		QApplication::setPalette(makeDarkPalette());
		if(QApplication* app = qobject_cast<QApplication*>(QCoreApplication::instance()))
			app->setStyleSheet(darkAppStyleSheet());
	}
	else
	{
		if(!s_default_style_name.isEmpty())
			QApplication::setStyle(s_default_style_name);
		QApplication::setPalette(s_system_palette);
		if(QApplication* app = qobject_cast<QApplication*>(QCoreApplication::instance()))
			app->setStyleSheet("");
	}

#if defined(_WIN32)
	applyNativeWindowsTitleBarTheme(use_dark_mode);
#endif
}


MainWindow::MainWindow(const std::string& base_dir_path_, const std::string& appdata_path_, const ArgumentParser& args, QWidget* parent)
:	base_dir_path(base_dir_path_),
	appdata_path(appdata_path_),
	parsed_args(args),
	QMainWindow(parent),
	need_help_info_dock_widget_position(false),
	diagnostics_scroll_pos_v(0),
	diagnostics_scroll_pos_h(0),
	updating_diagnostics_text(false),
	log_window(NULL),
	in_CEF_message_loop(false),
	should_close(false),
	closing(false),
	main_timer_id(0),
	gui_client(base_dir_path_, appdata_path_, args, /*is probably touch device=*/false, /*low_memory_mode=*/false),
	run_as_screenshot_slave(false),
	taking_map_screenshot(false),
	taking_gear_screenshot(false),
	screenshot_gear_model_load_started(false),
	test_screenshot_taking(false),
	window_size_from_command_line(false),
	running_destructor(false),
	scratch_packet(SocketBufferOutStream::DontUseNetworkByteOrder),
	settings(NULL),
	user_details(NULL),
	ui(NULL),
	minidump_sender(NULL)
	//game_controller(NULL)
{
	ZoneScoped; // Tracy profiler

	settings = new QSettings("Glare Technologies", "Cyberspace");

	credential_manager.loadFromSettings(*settings);

	// Create main task manager.
	// This is for doing work like texture compression and EXR loading, that will be created by LoadTextureTasks etc.
	// Alloc these on the heap as Emscripten may have issues with stack-allocated objects before the emscripten_set_main_loop() call.
	const size_t main_task_manager_num_threads = myClamp<size_t>(PlatformUtils::getNumLogicalProcessors(), 1, 512);
	main_task_manager = new glare::TaskManager("main task manager", main_task_manager_num_threads);
	main_task_manager->setThreadPriorities(MyThread::Priority_Lowest);


	// Create high-priority task manager.
	// For short, processor intensive tasks that the main thread depends on, such as computing animation data for the current frame, or executing Jolt physics tasks.
	const size_t high_priority_task_manager_num_threads = myClamp<size_t>(PlatformUtils::getNumLogicalProcessors(), 1, 512);
	high_priority_task_manager = new glare::TaskManager("high_priority_task_manager", high_priority_task_manager_num_threads);


	main_mem_allocator = new glare::MallocAllocator(); // TEMP TODO: use something better
	//main_mem_allocator = new glare::LimitedAllocator(10'000'000'000ull); // TEMP TODO: use something better



	std::string cache_dir = appdata_path;
	if(settings->value(MainOptionsDialog::useCustomCacheDirKey(), /*default value=*/false).toBool())
	{
		const std::string custom_cache_dir = QtUtils::toStdString(settings->value(MainOptionsDialog::customCacheDirKey()).toString());
		if(!custom_cache_dir.empty()) // Don't use custom cache dir if it's the empty string (e.g. not set to something valid)
			cache_dir = custom_cache_dir;
	}

	settings_store = new QSettingsStore(settings);

	Reference<glare::Allocator> worker_allocator = new glare::LimitedAllocator(/*max_size_B=*/2048 * 1024 * 1024ull);

	gui_client.preConnectInitialise(cache_dir, settings_store, this, high_priority_task_manager, /*worker allocator=*/worker_allocator);
}


static std::string computeWindowTitle()
{
	return "Substrata v" + ::cyberspace_version;
}


static const char* default_help_info_message = "Use the W/A/S/D keys and arrow keys to move and look around.\n"
	"Click and drag the mouse on the 3D view to look around.\n"
	"Space key: jump\n"
	"Double-click an object to select it.";


void MainWindow::startMainTimer()
{
	// Stop previous timer, if it exists.
	if(main_timer_id != 0)
		killTimer(main_timer_id);

	int use_interval = 1; // in milliseconds
	const bool limit_FPS = settings->value(MainOptionsDialog::limitFPSKey(), /*default val=*/false).toBool();
	if(limit_FPS)
	{
		const int max_FPS = myClamp(settings->value(MainOptionsDialog::FPSLimitKey(), /*default val=*/60).toInt(), 15, 1000);
		use_interval = (int)(1000.0 / max_FPS);
	}

#ifdef OSX
	// Set to at least 17ms due to this issue on Mac OS: https://bugreports.qt.io/browse/QTBUG-60346
	use_interval = myMax(use_interval, 17); 
#endif

	main_timer_id = startTimer(use_interval);
}


void MainWindow::initialiseUI()
{
	ZoneScoped; // Tracy profiler

	QGamepadManager::instance(); // Creating the instance here before any windows are created is required for querying gamepads to work.

	{
		ZoneScopedN("setupUi"); // Tracy profiler
		ui = new Ui::MainWindow();
		ui->setupUi(this);
	}

	setAcceptDrops(true);

	update_ob_editor_transform_timer = new QTimer(this);
	update_ob_editor_transform_timer->setSingleShot(true);
	connect(update_ob_editor_transform_timer, SIGNAL(timeout()), this, SLOT(updateObjectEditorObTransformSlot()));

	// Add dock widgets to Window menu
	ui->menuWindow->addSeparator();
	ui->menuWindow->addAction(ui->editorDockWidget->toggleViewAction());
	ui->menuWindow->addAction(ui->materialBrowserDockWidget->toggleViewAction());
	ui->menuWindow->addAction(ui->environmentDockWidget->toggleViewAction());
	ui->menuWindow->addAction(ui->worldSettingsDockWidget->toggleViewAction());
	ui->menuWindow->addAction(ui->chatDockWidget->toggleViewAction());
	ui->menuWindow->addAction(ui->helpInfoDockWidget->toggleViewAction());
#if INDIGO_SUPPORT
	ui->menuWindow->addAction(ui->indigoViewDockWidget->toggleViewAction());
#endif
	ui->menuWindow->addAction(ui->diagnosticsDockWidget->toggleViewAction());


	// Always disable MDI for now, seems to be slower in general in Substrata
	// 
	// 	-u sub://substrata.info/?x=-1.3&y=-5.1&z=1.67&heading=85.3
	// -------------------------------------------------------------
	// 1.67 ms CPU, 6.06 ms GPU
	// 
	// -u sub://substrata.info/?x=-1.3&y=-5.1&z=1.67&heading=85.3  --no_MDI
	// -------------------------------------------------------------
	// 2.18 ms CPU, 4.53 ms GPU
	//
	// It also currently draws garbage vertex data on AMD due to a driver bug, see comment in OpenGLEngine.cpp at ob_and_mat_indices_ssbo->invalidateBufferData().
	ui->glWidget->allow_multi_draw_indirect = false;

	//if(args.isArgPresent("--no_MDI"))
	//	ui->glWidget->allow_multi_draw_indirect = false;
	if(parsed_args.isArgPresent("--no_bindless"))
		ui->glWidget->allow_bindless_textures = false;
	if(parsed_args.isArgPresent("--no_ssao"))
		ui->glWidget->allow_SSAO = false;
	if(parsed_args.isArgPresent("--sun_angles"))
	{
		gui_client.override_sun_angles = true;
		gui_client.override_sun_theta = myClamp(::degreeToRad((float)parsed_args.getArgDoubleValue("--sun_angles", 0)), 0.01f, Maths::pi<float>() - 0.01f);
		gui_client.override_sun_phi   = ::degreeToRad((float)parsed_args.getArgDoubleValue("--sun_angles", 1));
	}

	ui->glWidget->setBaseDir(base_dir_path, /*print output=*/this, settings);
	ui->objectEditor->settings = settings;

	// Add a spacer to right-align the UserDetailsWidget (see http://www.setnode.com/blog/right-aligning-a-button-in-a-qtoolbar/)
	QWidget* spacer = new QWidget();
	spacer->setMinimumWidth(60);
	spacer->setMaximumWidth(60);
	//spacer->setGeometry(QRect()
	//spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
	ui->toolBar->addWidget(spacer);

	url_widget = new URLWidget(this);
	url_widget->backPushButton->setIcon(QIcon(QtUtils::toQString(base_dir_path + "/data/resources/back.png")));
	const int button_W = 24;
	url_widget->backPushButton->setIconSize(QSize(button_W, button_W));
	url_widget->backPushButton->setFixedSize(button_W, button_W);
	url_widget->backPushButton->setText("");

	ui->toolBar->addWidget(url_widget);

	user_details = new UserDetailsWidget(this);
	ui->toolBar->addWidget(user_details);

	connect(url_widget->backPushButton, SIGNAL(clicked(bool)), this, SLOT(on_actionGo_Back_triggered()));



	// Create the LogWindow early so we can log stuff to it.
	log_window = new LogWindow(this, settings);
	connect(log_window, SIGNAL(openServerScriptLogSignal()), this, SLOT(openServerScriptLogSlot()));

	logMessage("Qt version: " + std::string(qVersion()));
	logMessage("CEF version: " + CEF::CEFVersionString());

	// Since we use a perspective projection matrix with infinite far distance, use a large max drawing distance.
	ui->glWidget->max_draw_dist = 100000;

	ui->glWidget->main_task_manager = main_task_manager;
	ui->glWidget->high_priority_task_manager = high_priority_task_manager;
	ui->glWidget->main_mem_allocator = main_mem_allocator;


	// Restore main window geometry and state
	this->restoreGeometry(settings->value("mainwindow/geometry").toByteArray());

	if(!this->restoreState(settings->value("mainwindow/windowState").toByteArray()))
	{
		// State was not restored.  This will be the case for new Substrata installs.
		// Hide some dock widgets to provide a slightly simpler user experience.
		// Hide everything but chat and help-info dock widgets.

		// NOTE: to test this code-path, can delete the windowState Registry key in "Computer\HKEY_CURRENT_USER\SOFTWARE\Glare Technologies\Cyberspace\mainwindow" with regedit.
		this->ui->chatDockWidget->hide();
		this->ui->editorDockWidget->hide();
		this->ui->materialBrowserDockWidget->hide();
		this->ui->environmentDockWidget->hide();
		this->ui->worldSettingsWidget->hide();
		this->ui->diagnosticsDockWidget->hide();
		this->ui->worldSettingsDockWidget->hide();
	}

	// Make it so the toolbar can't be hidden, as it's confusing for users when it disappears.
	ui->toolBar->toggleViewAction()->setEnabled(false);
	ui->toolBar->setVisible(true); // Toolbar should always be visible.  Somehow it can be made invisible with the 'right' mainwindow/windowState setting.


	ui->worldSettingsWidget->init(this);

	ui->objectEditor->init();

	ui->diagnosticsWidget->init(settings);
	gui_client.imgui_drawing->show_frame_time_graphs = ui->diagnosticsWidget->showFrameTimeGraphsCheckBox->isChecked(); // init() restores the checkbox state from the settings, so initialise the ImGUI window checkbox from it.
	connect(ui->diagnosticsWidget, SIGNAL(settingsChangedSignal()), this, SLOT(diagnosticsWidgetChanged()));
	connect(ui->diagnosticsWidget, SIGNAL(reloadTerrainSignal()), this, SLOT(diagnosticsReloadTerrain()));
	connect(ui->diagnosticsWidget->diagnosticsTextEdit->verticalScrollBar(),   SIGNAL(valueChanged(int)), this, SLOT(diagnosticsScrollChanged()));
	connect(ui->diagnosticsWidget->diagnosticsTextEdit->horizontalScrollBar(), SIGNAL(valueChanged(int)), this, SLOT(diagnosticsScrollChanged()));

	ui->environmentOptionsWidget->init(settings);
	connect(ui->environmentOptionsWidget, SIGNAL(settingChanged()), this, SLOT(environmentSettingChangedSlot()));

	connect(ui->chatPushButton, SIGNAL(clicked()), this, SLOT(sendChatMessageSlot()));
	connect(ui->chatMessageLineEdit, SIGNAL(returnPressed()), this, SLOT(sendChatMessageSlot()));
	connect(ui->glWidget, SIGNAL(mousePressed(QMouseEvent*)), this, SLOT(glWidgetMousePressed(QMouseEvent*)));
	connect(ui->glWidget, SIGNAL(mouseReleased(QMouseEvent*)), this, SLOT(glWidgetMouseReleased(QMouseEvent*)));
	connect(ui->glWidget, SIGNAL(mouseDoubleClickedSignal(QMouseEvent*)), this, SLOT(glWidgetMouseDoubleClicked(QMouseEvent*)));
	connect(ui->glWidget, SIGNAL(mouseMoved(QMouseEvent*)), this, SLOT(glWidgetMouseMoved(QMouseEvent*)));
	connect(ui->glWidget, SIGNAL(keyPressed(QKeyEvent*)), this, SLOT(glWidgetKeyPressed(QKeyEvent*)));
	connect(ui->glWidget, SIGNAL(keyReleased(QKeyEvent*)), this, SLOT(glWidgetkeyReleased(QKeyEvent*)));
	connect(ui->glWidget, SIGNAL(focusOutSignal()), this, SLOT(glWidgetFocusOut()));
	connect(ui->glWidget, SIGNAL(mouseWheelSignal(QWheelEvent*)), this, SLOT(glWidgetMouseWheelEvent(QWheelEvent*)));
	connect(ui->glWidget, SIGNAL(gamepadButtonXChangedSignal(bool)), this, SLOT(gamepadButtonXChanged(bool)));
	connect(ui->glWidget, SIGNAL(gamepadButtonAChangedSignal(bool)), this, SLOT(gamepadButtonAChanged(bool)));
	connect(ui->glWidget, SIGNAL(viewportResizedSignal(int, int)), this, SLOT(glWidgetViewportResized(int, int)));
	connect(ui->glWidget, SIGNAL(buildImGuiUISignal()), this, SLOT(buildImGuiUI()));
	connect(ui->glWidget, SIGNAL(cutShortcutActivated()), this, SLOT(glWidgetCutShortcutTriggered()));
	connect(ui->glWidget, SIGNAL(copyShortcutActivated()), this, SLOT(glWidgetCopyShortcutTriggered()));
	connect(ui->glWidget, SIGNAL(pasteShortcutActivated()), this, SLOT(glWidgetPasteShortcutTriggered()));
	connect(ui->objectEditor, SIGNAL(objectTransformChanged()), this, SLOT(objectTransformEditedSlot()));
	connect(ui->objectEditor, SIGNAL(objectChanged()), this, SLOT(objectEditedSlot()));
	connect(ui->objectEditor, SIGNAL(openScriptEditorSignal()), this, SLOT(openScriptEditorSlot()));
	connect(ui->objectEditor, SIGNAL(scriptTextEditedSignal()), this, SLOT(objectEditorScriptTextEditedSlot()));
	connect(ui->objectEditor, SIGNAL(bakeObjectLightmap()), this, SLOT(bakeObjectLightmapSlot()));
	connect(ui->objectEditor, SIGNAL(bakeObjectLightmapHighQual()), this, SLOT(bakeObjectLightmapHighQualSlot()));
	connect(ui->objectEditor, SIGNAL(removeLightmapSignal()), this, SLOT(removeLightmapSignalSlot()));
	connect(ui->objectEditor, SIGNAL(posAndRot3DControlsToggled()), this, SLOT(posAndRot3DControlsToggledSlot()));
	connect(ui->parcelEditor, SIGNAL(parcelChanged()), this, SLOT(parcelEditedSlot()));
	connect(ui->worldSettingsWidget, SIGNAL(settingsChangedSignal()), this, SLOT(worldSettingsChangedSlot()));
	connect(user_details, SIGNAL(logInClicked()), this, SLOT(on_actionLogIn_triggered()));
	connect(user_details, SIGNAL(logOutClicked()), this, SLOT(on_actionLogOut_triggered()));
	connect(user_details, SIGNAL(signUpClicked()), this, SLOT(on_actionSignUp_triggered()));
	connect(url_widget, SIGNAL(URLChanged()), this, SLOT(URLChangedSlot()));


#if !defined(_WIN32)
	// On Windows, Windows will execute substrata.exe with the -linku argument, so we don't need this technique.
	QDesktopServices::setUrlHandler("sub", /*receiver=*/this, /*method=*/"handleURL");
#endif


	setWindowTitle(QtUtils::toQString(computeWindowTitle()));

	ui->materialBrowserDockWidgetContents->init(this, this->base_dir_path, this->appdata_path, /*print output=*/this);
	connect(ui->materialBrowserDockWidgetContents, SIGNAL(materialSelected(const std::string&)), this, SLOT(materialSelectedInBrowser(const std::string&)));

	ui->objectEditor->setControlsEnabled(false);
	ui->parcelEditor->hide();

	startMainTimer();
	
	ui->infoDockWidget->setTitleBarWidget(new QWidget());
	ui->infoDockWidget->hide();

	setUIForSelectedObject();

	// Update help text
	this->ui->helpInfoLabel->setText(default_help_info_message);

	if(!settings->contains("mainwindow/geometry"))
		need_help_info_dock_widget_position = true;

	connect(this->ui->indigoViewDockWidget, SIGNAL(visibilityChanged(bool)), this, SLOT(onIndigoViewDockWidgetVisibilityChanged(bool)));

#if INDIGO_SUPPORT
#else
	this->ui->indigoViewDockWidget->hide();
#endif

	lightmap_flag_timer = new QTimer(this);
	lightmap_flag_timer->setSingleShot(true);
	connect(lightmap_flag_timer, SIGNAL(timeout()), this, SLOT(sendLightmapNeededFlagsSlot()));



#ifdef _WIN32
	// Create a GPU device.  Needed to get hardware accelerated video decoding and for hardware texture sharing for CEF.
	Direct3DUtils::createGPUDeviceAndMFDeviceManager(d3d_device, device_manager);
	gui_client.device_manager = device_manager.ptr;
	gui_client.d3d_device = d3d_device.ptr;

	// Log the adapter (GPU) that was chosen:
	{
		ComObHandle<IDXGIDevice1> device1 = d3d_device.getInterface<IDXGIDevice1>("IDXGIDevice1");
		ComObHandle<IDXGIAdapter> adapter;
		HRESULT hr = device1->GetAdapter(&adapter.ptr);
		if(hr != S_OK)
			throw glare::Exception("GetAdapter failed: " + PlatformUtils::COMErrorString(hr));
		DXGI_ADAPTER_DESC desc;
		adapter->GetDesc(&desc);
		logMessage("Direct3D device adapter: " + StringUtils::PlatformToUTF8UnicodeEncoding(desc.Description) + ", LUID: {" + toString((uint32)desc.AdapterLuid.LowPart) + ", " + toString((int32)desc.AdapterLuid.HighPart) + "}");
	}
#endif //_WIN32


	if(run_as_screenshot_slave)
	{
		conPrint("Waiting for screenshot command connection...");
		MySocketRef listener = new MySocket();
		listener->bindAndListen(34534);

		screenshot_command_socket = listener->acceptConnection(); // Blocks
		screenshot_command_socket->setUseNetworkByteOrder(false);
		conPrint("Got screenshot command connection.");
	}



	//================================= SDL gamepad support =================================
#if 0
	logMessage("Initialising SDL...");
	if(SDL_Init(SDL_INIT_GAMECONTROLLER) < 0)
		logMessage("Failed to init SDL: " + std::string(SDL_GetError()));
	else
		logMessage("SDL successfully initialised.");

	// Check for joysticks
	logMessage("SDL_NumJoysticks: " + toString(SDL_NumJoysticks()));
	if(SDL_NumJoysticks() < 1)
	{
		logMessage("No joysticks / gamepads connected according to SDL!\n");
	}
	else
	{
		logMessage("Opening controller '" + (SDL_GameControllerNameForIndex(0) ? std::string(SDL_GameControllerNameForIndex(0)) : std::string("[unknown]")) + "'...");
		// Load joystick
		game_controller = SDL_GameControllerOpen(/*device index=*/0);
		if(!game_controller)
			logMessage("Warning: Unable to open game controller! SDL Error: " + std::string(SDL_GetError()));
		else
			logMessage("Successfully opened game controller with SDL.");
	}
#endif
}


class MainWindowGLUICallbacks : public GLUICallbacks
{
public:
	MainWindowGLUICallbacks() {}

	virtual void startTextInput()
	{}

	virtual void stopTextInput()
	{}

	virtual void setMouseCursor(MouseCursor cursor)
	{
		if(cursor == MouseCursor_Arrow)
		{
			main_window->ui->glWidget->setCursor(Qt::ArrowCursor);
		}
		else if(cursor == MouseCursor_IBeam)
		{
			main_window->ui->glWidget->setCursor(Qt::IBeamCursor);
		}
		else
			assert(0);
	}

	MainWindow* main_window;
};


 // Called after glWigget and OpenGLEngine has been initialised.
void MainWindow::afterGLInitInitialise()
{
	ZoneScoped; // Tracy profiler

	
	if(settings->value("mainwindow/flyMode", QVariant(false)).toBool())
	{
		ui->actionFly_Mode->setChecked(true);
		gui_client.player_physics.setFlyModeEnabled(true);
	}

	gui_client.cam_controller.setThirdPersonEnabled(settings->value("mainwindow/thirdPersonCamera", /*default val=*/false).toBool());
	ui->actionThird_Person_Camera->setChecked(settings->value("mainwindow/thirdPersonCamera", /*default val=*/false).toBool());

	// OpenGLEngineTests::doTextureLoadingTests(*ui->glWidget->opengl_engine);

	// NOTE: this code is also in SDLClient.cpp
#if defined(_WIN32)
		const std::string font_path       = PlatformUtils::getFontsDirPath() + "/Segoeui.ttf"; // SegoeUI is shipped with Windows 7 onwards: https://learn.microsoft.com/en-us/typography/fonts/windows_7_font_list
		const std::string emoji_font_path = PlatformUtils::getFontsDirPath() + "/Seguiemj.ttf";
#elif defined(__APPLE__)
		const std::string font_path       = "/System/Library/Fonts/SFNS.ttf";
		const std::string emoji_font_path = "/System/Library/Fonts/SFNS.ttf";
#else
		// Linux:
		const std::string font_path       = base_dir_path + "/data/resources/TruenoLight-E2pg.otf";
		const std::string emoji_font_path = base_dir_path + "/data/resources/TruenoLight-E2pg.otf"; 
#endif

	TextRendererRef text_renderer = new TextRenderer();

	TextRendererFontFaceSizeSetRef fonts       = new TextRendererFontFaceSizeSet(text_renderer, font_path);
	TextRendererFontFaceSizeSetRef emoji_fonts = new TextRendererFontFaceSizeSet(text_renderer, emoji_font_path);


	const auto device_pixel_ratio = ui->glWidget->devicePixelRatio(); // For retina screens this is 2, meaning the gl viewport width is in physical pixels, which have twice the density of qt pixel coordinates.

	gui_client.afterGLInitInitialise((double)device_pixel_ratio, ui->glWidget->opengl_engine, fonts, emoji_fonts);


	if(settings->value("mainwindow/showParcels", QVariant(false)).toBool())
	{
		ui->actionShow_Parcels->setChecked(true);
		gui_client.addParcelObjects();
	}


	MainWindowGLUICallbacks* glui_callbacks = new MainWindowGLUICallbacks();
	glui_callbacks->main_window = this;
	gui_client.gl_ui->callbacks = glui_callbacks;


	// Do auto-setting of graphics options, if they have not been set.  Otherwise apply MSAA setting.
	if(!settings->contains(MainOptionsDialog::MSAAKey())) // If the MSAA key has not been set:
	{
		const bool is_retina = device_pixel_ratio > 1;

		// We won't use MSAA by default in two cases:
		// 1) Intel drivers - which implies an integrated Intel GPU which is probably not very powerful.
		// 2) A retina monitor - the majority of which correspond to Mac laptops, which will look hopefully look alright without MSAA, and run slowly with MSAA.
		const bool is_Intel = ui->glWidget->opengl_engine->openglDriverVendorIsIntel();
		const bool no_MSAA = is_Intel || is_retina;
		const bool MSAA = !no_MSAA;
		//ui->glWidget->opengl_engine->setMSAAEnabled(MSAA);

		settings->setValue(MainOptionsDialog::MSAAKey(), MSAA); // Save MSAA setting

		settings->setValue(MainOptionsDialog::BloomKey(), MSAA); // Use the same decision for bloom

		logMessage("Auto-setting MSAA: is_retina: " + boolToString(is_retina) + ", is_Intel: " + boolToString(is_Intel) + ", MSAA: " + boolToString(MSAA));
	}
	else
	{
		// Else MSAA setting is present.
		const bool MSAA = settings->value(MainOptionsDialog::MSAAKey(), /*default=*/true).toBool();
		logMessage("Setting MSAA to " + boolToString(MSAA));
		//ui->glWidget->opengl_engine->setMSAAEnabled(MSAA);
	}


	if(ui->diagnosticsWidget->showFrameTimeGraphsCheckBox->isChecked())
	{
		opengl_engine->setProfilingEnabled(true);

		CPU_render_stats_widget = new RenderStatsWidget(opengl_engine, gui_client.gl_ui, /*widget index=*/0);
		GPU_render_stats_widget = new RenderStatsWidget(opengl_engine, gui_client.gl_ui, /*widget index=*/1);
	}
}


MainWindow::~MainWindow()
{
	running_destructor = true; // Set this to not append log messages during destruction, causes assert failure in Qt.

	// Delete script editor windows now, while script_editors is still valid, as their destroyed() handlers remove them from it.
	// (Otherwise they would be deleted as child widgets after script_editors has been destroyed.)
	const std::map<UID, ScriptEditorWindow*> editors = script_editors;
	for(auto it = editors.begin(); it != editors.end(); ++it)
		delete it->second;

	delete main_task_manager;
	delete high_priority_task_manager;

#if !defined(_WIN32)
	QDesktopServices::unsetUrlHandler("sub"); // Remove 'this' as an URL handler.
#endif

	//ui->glWidget->makeCurrent(); // This crashes on Mac

	// Free direct3d device and device manager
#ifdef _WIN32
	device_manager.release();
	d3d_device.release();
#endif

	delete ui;
	ui = nullptr;
	
	settings_store = nullptr;
	// NOTE: can't delete settings here as some widget destructors access it after here.
}


void MainWindow::closeEvent(QCloseEvent* event)
{
	// Don't try and close everything down while we're in the message loop in the chromium embedded framework (CEF) code,
	// because that will try and close CEF down, which leads to problems.
	// Instead set a flag (should_close), and close the mainwindow when we're back in the main message loop and not the CEF loop.
	if(in_CEF_message_loop)
	{
		should_close = true;
		event->ignore();
		return;
	}

	ui->glWidget->makeCurrent();

	CPU_render_stats_widget = nullptr;
	GPU_render_stats_widget = nullptr;

	// If we are in fullscreen mode, exit it before we save the window state.  This is because we want to start next time not in fullscreen mode.
	if(this->isFullScreen())
		exitFromFullScreenMode();

	// Save main window geometry and state.  See http://doc.qt.io/archives/qt-4.8/qmainwindow.html#saveState
	// Not if --window_size set the size for this run, so that the user's usual window size is kept.
	if(!window_size_from_command_line)
	{
		settings->setValue("mainwindow/geometry", saveGeometry());
		settings->setValue("mainwindow/windowState", saveState());
	}


	stopMCPClientServer();

	voxels_parcel_import_thread_manager.killThreadsBlocking(); // Uses gui_client's connection, so stop it before gui_client shuts down.
	delete voxels_parcel_import_dialog; // Saves its geometry to settings.

	gui_client.shutdown();

	this->opengl_engine = NULL;
	ui->glWidget->shutdown(); // Shuts down OpenGL Engine.

	if(log_window) log_window->close();

	in_CEF_message_loop = true;
	CEF::shutdownCEF();
	in_CEF_message_loop = false;

	this->closing = true;
	QMainWindow::closeEvent(event);
}


void MainWindow::onIndigoViewDockWidgetVisibilityChanged(bool visible)
{
	conPrint("--------------------------------------- MainWindow::onIndigoViewDockWidgetVisibilityChanged (visible: " + boolToString(visible) + ") --------------");
	if(visible)
	{
		this->ui->indigoView->initialise(this->base_dir_path);

		if(gui_client.world_state)
		{
			Lock lock(gui_client.world_state->mutex);
			this->ui->indigoView->addExistingObjects(*gui_client.world_state, *gui_client.resource_manager);
		}
	}
	else
	{
		this->ui->indigoView->shutdown();
	}
}


// Some resources, such as MP4 videos, shouldn't be downloaded fully before displaying, but instead can be streamed and displayed when only part of the stream is downloaded.
/*static bool shouldStreamResourceViaHTTP(const std::string& url)
{
	// On Windows, use WMF's http reading to stream videos (until we get the custom byte stream working)
#ifdef _WIN32
	return ::hasExtension(url, "mp4");
#else
	return false; // On Mac/linux, we'll use the ResourceIODeviceWrapper for QMediaPlayer, so we don't need to use http.
#endif
}*/


//bool MainWindow::isAudioProcessed(const std::string& url) const
//{
//	Lock lock(audio_processed_mutex);
//	return audio_processed.count(url) > 0;
//}


void MainWindow::logMessage(const std::string& msg) // Append to LogWindow log display
{
	const std::string timestamped_msg = doubleToStringNDecimalPlaces(Clock::getTimeSinceInit(), 3) + " s:   " + msg;

	if(this->log_window && !running_destructor)
		this->log_window->appendLine(timestamped_msg);

	if(log_file)
	{
		log_file->getFileStream() << timestamped_msg;
		log_file->getFileStream() << "\n";
	}
}


void MainWindow::printFromLuaScript(const std::string& msg, UID object_uid)
{
	auto res = script_editors.find(object_uid);
	if(res != script_editors.end())
		res->second->printFromLuaScript(msg);
}


void MainWindow::luaErrorOccurred(const std::string& msg, UID object_uid, bool underline_error_line)
{
	auto res = script_editors.find(object_uid);
	if(res != script_editors.end())
		res->second->luaErrorOccurred(msg, underline_error_line);
}


void MainWindow::luaWarningOccurred(const std::string& msg, UID object_uid)
{
	auto res = script_editors.find(object_uid);
	if(res != script_editors.end())
		res->second->luaWarningOccurred(msg);
}


void MainWindow::objectDeleted(UID object_uid)
{
	auto res = script_editors.find(object_uid);
	if(res != script_editors.end())
		res->second->setWindowTitle(res->second->windowTitle() + " (object deleted)");
}


void MainWindow::scriptUIBlockedListsChanged()
{
	for(auto it = script_editors.begin(); it != script_editors.end(); ++it)
		updateScriptEditorBlockedNotice(it->first, it->second);
}


UserID MainWindow::getObjectCreatorID(UID ob_uid)
{
	UserID creator_id = UserID::invalidUserID();
	if(gui_client.world_state)
	{
		WorldStateLock lock(gui_client.world_state->mutex);
		auto res = gui_client.world_state->objects.find(ob_uid);
		if(res != gui_client.world_state->objects.end())
			creator_id = res.getValue()->creator_id;
	}
	return creator_id;
}


void MainWindow::updateScriptEditorBlockedNotice(UID ob_uid, ScriptEditorWindow* editor)
{
	bool object_blocked = false;
	bool creator_blocked = false;
	std::string creator_name;
	if(gui_client.lua_script_ui)
	{
		object_blocked = gui_client.lua_script_ui->getHiddenObjects().count(ob_uid) > 0;

		const auto& hidden_creators = gui_client.lua_script_ui->getHiddenCreators();
		auto res = hidden_creators.find(getObjectCreatorID(ob_uid));
		if(res != hidden_creators.end())
		{
			creator_blocked = true;
			creator_name = res->second.creator_name;
		}
	}

	editor->setScriptUIBlockedNotice(object_blocked, creator_blocked, creator_name);
}


void MainWindow::unblockScriptUIForObject(UID ob_uid)
{
	if(gui_client.lua_script_ui)
	{
		if(gui_client.lua_script_ui->getHiddenObjects().count(ob_uid) > 0)
			gui_client.lua_script_ui->unhideUIForObject(ob_uid);

		const UserID creator_id = getObjectCreatorID(ob_uid);
		if(gui_client.lua_script_ui->getHiddenCreators().count(creator_id) > 0)
			gui_client.lua_script_ui->unhideUIForCreator(creator_id);
	}
}


void MainWindow::logAndConPrintMessage(const std::string& msg) // Print to stdout and append to LogWindow log display
{
	conPrint(msg);

	logMessage(msg);
}


void MainWindow::print(const std::string& s) // Print a message and a newline character.
{
	logMessage(s);
}


void MainWindow::printStr(const std::string& s) // Print a message without a newline character.
{
	logMessage(s);
}


void MainWindow::showErrorNotification(const std::string& message)
{
	gui_client.showErrorNotification(message);
}


void MainWindow::showInfoNotification(const std::string& message)
{
	gui_client.showInfoNotification(message);
}


void MainWindow::setTextAsNotLoggedIn()
{
	if(user_details)
		user_details->setTextAsNotLoggedIn();
}


void MainWindow::setTextAsLoggedIn(const std::string& username)
{
	if(user_details)
		user_details->setTextAsLoggedIn(username);

#if BUGSPLAT_SUPPORT
	if(minidump_sender)
		minidump_sender->setDefaultUserName(StringUtils::UTF8ToPlatformUnicodeEncoding(username).c_str());
#endif
}


void MainWindow::loginButtonClicked()
{
	on_actionLogIn_triggered();
}


void MainWindow::signUpButtonClicked()
{
	on_actionSignUp_triggered();
}


void MainWindow::loggedInButtonClicked()
{
	//on_actionSignUp_triggered();
}


void MainWindow::updateWorldSettingsControlsEditable()
{
	if(ui)
		ui->worldSettingsWidget->updateControlsEditable();
}


void MainWindow::updateWorldSettingsUIFromWorldSettings()
{
	if(ui)
		this->ui->worldSettingsWidget->setFromWorldSettings(gui_client.connected_world_settings); // Update UI
}


bool MainWindow::diagnosticsVisible()
{
	return ui->diagnosticsDockWidget->isVisible();
}


bool MainWindow::showObAABBsEnabled()
{
	 return ui->diagnosticsWidget->showObAABBsCheckBox->isChecked();
}


bool MainWindow::showPhysicsObOwnershipEnabled()
{
	return ui->diagnosticsWidget->showPhysicsObOwnershipCheckBox->isChecked();
}


bool MainWindow::showVehiclePhysicsVisEnabled()
{
	return ui->diagnosticsWidget->showVehiclePhysicsVisCheckBox->isChecked();
}


bool MainWindow::showPlayerPhysicsVisEnabled()
{
	return ui->diagnosticsWidget->showPlayerPhysicsVisCheckBox->isChecked();
}

bool MainWindow::showLodChunksVisEnabled()
{
	return ui->diagnosticsWidget->showLodChunkVisCheckBox->isChecked();
}


void MainWindow::writeTransformMembersToObject(WorldObject& ob)
{
	ui->objectEditor->writeTransformMembersToObject(ob);
}


void MainWindow::objectLastModifiedUpdated(const WorldObject& ob)
{
	 ui->objectEditor->objectLastModifiedUpdated(ob);
}


void MainWindow::objectModelURLUpdated(const WorldObject& ob)
{
	ui->objectEditor->objectModelURLUpdated(ob);
}


void MainWindow::objectLightmapURLUpdated(const WorldObject& ob)
{
	ui->objectEditor->objectLightmapURLUpdated(ob);
}


void MainWindow::showEditorDockWidget()
{
	ui->editorDockWidget->show(); // Show the object editor dock widget if it is hidden.
}


void MainWindow::setObjectEditorControlsEditable(bool editable)
{
	ui->objectEditor->setControlsEditable(editable);
}


void MainWindow::setObjectEditorFromOb(const WorldObject& ob, int selected_mat_index, bool ob_in_editing_users_world)
{
	ui->objectEditor->setFromObject(ob, selected_mat_index, ob_in_editing_users_world);
}


int MainWindow::getSelectedMatIndex()
{
	return ui->objectEditor->getSelectedMatIndex();
}


void MainWindow::objectEditorToObject(WorldObject& ob)
{
	ui->objectEditor->toObject(ob); // Sets changed_flags on object as well.
}


void MainWindow::objectEditorObjectPickedUp()
{
	ui->objectEditor->objectPickedUp();
}


void MainWindow::objectEditorObjectDropped()
{
	 ui->objectEditor->objectDropped();
}


bool MainWindow::snapToGridCheckBoxChecked()
{
	return ui->objectEditor->snapToGridCheckBox->isChecked();
}


double MainWindow::gridSpacing()
{
	return  ui->objectEditor->gridSpacingDoubleSpinBox->value();
}


bool MainWindow::posAndRot3DControlsEnabled()
{
	return ui->objectEditor->posAndRot3DControlsEnabled();
}


void MainWindow::showObjectEditor()
{
	ui->parcelEditor->hide();
	ui->objectEditor->show();
}


void MainWindow::setObjectEditorEnabled(bool enabled)
{
	ui->objectEditor->setEnabled(enabled);
}


struct AvatarNameInfo
{
	std::string name;
	Colour3f colour;

	inline bool operator < (const AvatarNameInfo& other) const { return name < other.name; }
};


void MainWindow::appendChatMessage(const std::string& msg)
{
	ui->chatMessagesTextEdit->append(QtUtils::toQString(msg));
}


void MainWindow::clearChatMessages()
{
	if(ui)
		ui->chatMessagesTextEdit->clear();
}


bool MainWindow::isShowParcelsEnabled() const
{
	return ui->actionShow_Parcels->isChecked();
}


void MainWindow::updateOnlineUsersList() // Works off world state avatars.
{
	if(!ui)
		return;

	if(gui_client.world_state.isNull())
		return;

	std::vector<AvatarNameInfo> names;
	{
		Lock lock(gui_client.world_state->mutex);
		for(auto entry : gui_client.world_state->avatars)
		{
			AvatarNameInfo info;
			info.name   = entry.second->getUseName();
			info.colour = entry.second->name_colour;
			names.push_back(info);
		}
	}

	std::sort(names.begin(), names.end());

	// Combine names into a single string, while escaping any HTML chars.
	QString s;
	for(size_t i=0; i<names.size(); ++i)
	{
		s += QtUtils::toQString("<span style=\"color:rgb(" + toString(names[i].colour.r * 255) + ", " + toString(names[i].colour.g * 255) + ", " + toString(names[i].colour.b * 255) + ")\">");
		s += QtUtils::toQString(names[i].name).toHtmlEscaped() + "</span>" + ((i + 1 < names.size()) ? "<br/>" : "");
	}

	ui->onlineUsersTextEdit->setHtml(s);
}


void MainWindow::showHTMLMessageBox(const std::string& title, const std::string& msg)
{
	QMessageBox msgBox;
	msgBox.setTextFormat(Qt::RichText);
	msgBox.setWindowTitle(QtUtils::toQString(title));
	msgBox.setText(QtUtils::toQString(msg));
	msgBox.exec();
}


void MainWindow::showPlainTextMessageBox(const std::string& title, const std::string& msg)
{
	QMessageBox msgBox;
	msgBox.setWindowTitle(QtUtils::toQString(title));
	msgBox.setText(QtUtils::toQString(msg));
	msgBox.exec();
}


static Vec2f GLCoordsForGLWidgetPos(MainWindow* main_window, const Vec2f widget_pos)
{
	const int vp_width  = main_window->ui->glWidget->opengl_engine->getViewPortWidth();
	const int vp_height = main_window->ui->glWidget->opengl_engine->getViewPortHeight();

#if (QT_VERSION >= QT_VERSION_CHECK(6, 0, 0))
	const double device_pixel_ratio = main_window->ui->glWidget->devicePixelRatio(); // For retina screens this is 2, meaning the gl viewport width is in physical pixels, of which have twice the density of qt pixel coordinates.
	const int use_vp_width  = (int)(vp_width  / device_pixel_ratio);
	const int use_vp_height = (int)(vp_height / device_pixel_ratio);
#else
	const int device_pixel_ratio = main_window->ui->glWidget->devicePixelRatio(); // For retina screens this is 2, meaning the gl viewport width is in physical pixels, of which have twice the density of qt pixel coordinates.
	const int use_vp_width  = vp_width  / device_pixel_ratio;
	const int use_vp_height = vp_height / device_pixel_ratio;
#endif

	return Vec2f(
		 (widget_pos.x - use_vp_width /2) / (use_vp_width /2),
		-(widget_pos.y - use_vp_height/2) / (use_vp_height/2)
	);
}


void MainWindow::timerEvent(QTimerEvent* event)
{
	PERFORMANCEAPI_INSTRUMENT("timerEvent");
	ZoneScoped; // Tracy profiler

	if(closing || in_CEF_message_loop)
		return;

	// We don't want to do the closeEvent stuff in the CEF message loop.  
	// If we got a close event in there, handle it now when we're in the main message loop, and not the CEF message loop.
	assert(!in_CEF_message_loop);
	if(should_close)
	{
		should_close = false;
		this->close();
		return;
	}

	Timer timerEvent_timer;

	in_CEF_message_loop = true;
	CEF::doMessageLoopWork();
	in_CEF_message_loop = false;


	// SDL_GameControllerUpdate(); // SDL gamepad support

	// Append any accumulated Qt debug messages to the log window.
	if(!qt_debug_msgs.empty())
	{
		for(size_t i=0; i<qt_debug_msgs.size(); ++i)
			logMessage(qt_debug_msgs[i]);
		qt_debug_msgs.clear();
	}

	ui->glWidget->makeCurrent(); // Need to make this gl widget context current, before we execute OpenGL calls in processLoading.


	const QPoint mouse_point = ui->glWidget->mapFromGlobal(QCursor::pos());

	MouseCursorState mouse_cursor_state;
	mouse_cursor_state.cursor_pos = Vec2i(mouse_point.x(), mouse_point.y()) * ui->glWidget->devicePixelRatio(); // Use devicePixelRatio to convert from logical to physical pixel coords.
	mouse_cursor_state.gl_coords =  GLCoordsForGLWidgetPos(this, Vec2f((float)mouse_point.x(), (float)mouse_point.y()));

	// NOTE: Stupid qt: QApplication::keyboardModifiers() doesn't update properly when just CTRL is pressed/released, without any other events.
	// So use GetAsyncKeyState on Windows, since it actually works.
#if defined(_WIN32)
	const bool ctrl_key_down = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
	const bool alt_key_down = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0; // alt = VK_MENU
#else
	const Qt::KeyboardModifiers modifiers = QApplication::keyboardModifiers();
	const bool ctrl_key_down = (modifiers & Qt::ControlModifier) != 0;
	const bool alt_key_down  = (modifiers & Qt::AltModifier)     != 0;
#endif
	mouse_cursor_state.alt_key_down = alt_key_down;
	mouse_cursor_state.ctrl_key_down = ctrl_key_down;
	gui_client.timerEvent(mouse_cursor_state);

#if INDIGO_SUPPORT
	if(this->ui->indigoView)
		this->ui->indigoView->timerThink();
#endif

	updateDiagnostics();

	// The ImGUI info window has a 'show frame time graphs' checkbox as well.  If it has been changed, update the diagnostics widget checkbox, which is what
	// actually creates and destroys the render stats widgets (in diagnosticsWidgetChanged()).
	if(gui_client.imgui_drawing->show_frame_time_graphs != ui->diagnosticsWidget->showFrameTimeGraphsCheckBox->isChecked())
		ui->diagnosticsWidget->showFrameTimeGraphsCheckBox->setChecked(gui_client.imgui_drawing->show_frame_time_graphs);

	updateStatusBar();

	runScreenshotCode();

	processMCPRenderRequests();

	if(gpu_time_measurement.ptr())
	{
		// Measure from first person, so the camera is at the requested position and our avatar isn't in the way.
		if(gui_client.cam_controller.thirdPersonEnabled())
			enableFirstPersonCamera();

		if(gpu_time_measurement->think(gui_client, *opengl_engine))
		{
			gpu_time_measurement.set(nullptr);
			close();
		}
	}

	// Update URL Bar
	if(this->url_widget->shouldBeUpdated())
	{
		this->url_widget->setURL(gui_client.getCurrentURL());
	}

	const QPoint gl_pos = ui->glWidget->mapToGlobal(QPoint(200, 10));
	if(ui->infoDockWidget->geometry().topLeft() != gl_pos)
	{
		// conPrint("Positioning ui->infoDockWidget at " + toString(gl_pos.x()) + ", " + toString(gl_pos.y()));
		ui->infoDockWidget->setGeometry(gl_pos.x(), gl_pos.y(), 300, 1);
	}
	

	if(need_help_info_dock_widget_position)
	{
		// Position near bottom right corner of glWidget.
		ui->helpInfoDockWidget->setGeometry(QRect(ui->glWidget->mapToGlobal(ui->glWidget->geometry().bottomRight() + QPoint(-320, -120)), QSize(300, 100)));
		need_help_info_dock_widget_position = false;
	}

	last_timerEvent_CPU_work_elapsed = timerEvent_timer.elapsed();

	/*if(last_timerEvent_CPU_work_elapsed > 0.010)
	{
		logMessage("=============Long frame==================");
		logMessage("Frame CPU time: " + doubleToStringNSigFigs(last_timerEvent_CPU_work_elapsed * 1.0e3, 4) + " ms");
		logMessage("loading time: " + doubleToStringNSigFigs(frame_loading_time * 1.0e3, 4) + " ms");
		for(size_t i=0; i<loading_times.size(); ++i)
			logMessage("\t" + loading_times[i]);
		//conPrint("\tprocessing animated textures took " + doubleToStringNSigFigs(animated_tex_time * 1.0e3, 4) + " ms");
	}*/

	ui->glWidget->makeCurrent();

	//Timer timer;
	{
		Timer timer2;
		ZoneScopedNC("updateGL", 0x33FF33); // Tracy profiler
#if (QT_VERSION >= QT_VERSION_CHECK(6, 0, 0))
		ui->glWidget->update();
#else
		ui->glWidget->updateGL();
#endif
		//if(timer.elapsed() > 0.020)
		//	conPrint(doubleToStringNDecimalPlaces(Clock::getTimeSinceInit(), 3) + ": updateGL() took " + timer.elapsedStringNSigFigs(4));
		this->last_updateGL_time = timer2.elapsed();
	}

	// Plot the total time spent on CPU work this frame.
	// Note that we can't just measure the time of this timerEvent method with glWidget->updateGL(), because updateGL() will block for vsync, so it will include a lot of waiting time.
	// Instead use the sum of work time in this method plus the work time in OpenGLEngine::draw().
	if(CPU_render_stats_widget)
		CPU_render_stats_widget->addFrameTime((float)(last_timerEvent_CPU_work_elapsed + opengl_engine->last_draw_CPU_time));

	if(GPU_render_stats_widget)
		GPU_render_stats_widget->addFrameTime((float)opengl_engine->last_total_draw_GPU_time);
}


void MainWindow::changeEvent(QEvent* event)
{
	// When the window is minimised, reduce the timer frequency from the default 1000hz.  Otherwise too much CPU will be used as no GL rendering takes place.
	// Restore it when maximised.
	if(event->type() == QEvent::WindowStateChange)
	{
		if(windowState() == Qt::WindowMinimized)
		{
			killTimer(main_timer_id);
			main_timer_id = startTimer(/*period (ms)=*/16);
		}
		else
		{
			startMainTimer();
		}
	}
}


void MainWindow::updateDiagnostics()
{
	if(ui->diagnosticsDockWidget->isVisible() && (gui_client.num_frames_since_fps_timer_reset == 1))
	{
		ZoneScopedN("diagnostics"); // Tracy profiler

		//const double fps = num_frames / (double)fps_display_timer.elapsed();
		
		const bool do_graphics_diagnostics = ui->diagnosticsWidget->graphicsDiagnosticsCheckBox->isChecked();
		const bool do_physics_diagnostics = ui->diagnosticsWidget->physicsDiagnosticsCheckBox->isChecked();
		const bool do_terrain_diagnostics = ui->diagnosticsWidget->terrainDiagnosticsCheckBox->isChecked();
		const bool do_memory_diagnostics = ui->diagnosticsWidget->memoryDiagnosticsCheckBox->isChecked();

		const std::string msg = gui_client.getDiagnosticsString(do_graphics_diagnostics, do_physics_diagnostics, do_terrain_diagnostics, do_memory_diagnostics, last_timerEvent_CPU_work_elapsed, last_updateGL_time);

		// Don't update diagnostics string when part of it is selected, so user can actually copy it.
		QPlainTextEdit* const diagnostics_text_edit = ui->diagnosticsWidget->diagnosticsTextEdit;
		if(!diagnostics_text_edit->textCursor().hasSelection())
		{
			// setPlainText() replaces the whole document, which resets the scroll position to the top.  Since this runs
			// on a timer, anything below the first screenful would otherwise be impossible to read.  Restore the
			// position the user last scrolled to, rather than whatever the widget currently reports - see
			// diagnostics_scroll_pos_v in MainWindow.h for why the difference matters.
			updating_diagnostics_text = true;

			diagnostics_text_edit->setPlainText(QtUtils::toQString(msg));

			diagnostics_text_edit->verticalScrollBar()  ->setValue(diagnostics_scroll_pos_v);
			diagnostics_text_edit->horizontalScrollBar()->setValue(diagnostics_scroll_pos_h);

			updating_diagnostics_text = false;
		}
	}
}


void MainWindow::runScreenshotCode()
{
	if(run_as_screenshot_slave || test_screenshot_taking)
	{
		if(screenshot_output_path.empty()) // If we don't have a screenshot command we are currently executing:
		{
			try
			{
				if(test_screenshot_taking || screenshot_command_socket->readable(/*timeout (s)=*/0.01))
				{
					taking_map_screenshot  = false;
					taking_gear_screenshot = false;
					screenshot_highlight_parcel_id = -1;
					screenshot_gear_item = nullptr;

					logAndConPrintMessage("Reading command from screenshot_command_socket etc...");
					const std::string command = test_screenshot_taking ? "takegearsscreenshot" : screenshot_command_socket->readStringLengthFirst(1000);
					logAndConPrintMessage("Read screenshot command: " + command);
					if(command == "takescreenshot")
					{
						if(test_screenshot_taking)
						{
							//screenshot_campos = Vec3d(0, -1, 100);
							//screenshot_camangles = Vec3d(0, 2.5f, 0); // (heading, pitch, roll).
							//screenshot_width_px = 1024;
							//screenshot_highlight_parcel_id = 10;
							//screenshot_output_path = "test_screenshot.jpg";

							//screenshot_ortho_sensor_width_m = 100;
							//taking_map_screenshot = true;
						}
						else
						{
							screenshot_campos.x = screenshot_command_socket->readDouble();
							screenshot_campos.y = screenshot_command_socket->readDouble();
							screenshot_campos.z = screenshot_command_socket->readDouble();
							screenshot_camangles.x = screenshot_command_socket->readDouble();
							screenshot_camangles.y = screenshot_command_socket->readDouble();
							screenshot_camangles.z = screenshot_command_socket->readDouble();
							screenshot_width_px = screenshot_command_socket->readInt32();
							screenshot_highlight_parcel_id = screenshot_command_socket->readInt32();
							screenshot_output_path = screenshot_command_socket->readStringLengthFirst(1000);
						}
					}
					else if(command == "takemapscreenshot")
					{
						int tile_x, tile_y, tile_z;
						if(test_screenshot_taking)
						{
							tile_x = 0;
							tile_y = 0;
							tile_z = 7;
							screenshot_output_path = "test_screenshot.jpg";
						}
						else
						{
							tile_x = screenshot_command_socket->readInt32();
							tile_y = screenshot_command_socket->readInt32();
							tile_z = screenshot_command_socket->readInt32();
							screenshot_output_path = screenshot_command_socket->readStringLengthFirst(1000);
						}

						const int TILE_WIDTH_PX = 256; // Works the easiest with leaflet.js
						const float TILE_WIDTH_M = 5120.f / (1 << tile_z);
						screenshot_campos = Vec3d(
							(tile_x + 0.5) * TILE_WIDTH_M,
							(tile_y + 0.5) * TILE_WIDTH_M,
							200.0
						);
						screenshot_camangles = Vec3d(
							0, // Heading
							3.14, // pitch
							0 // roll
						);
						screenshot_ortho_sensor_width_m = TILE_WIDTH_M;
						screenshot_width_px = TILE_WIDTH_PX;
						taking_map_screenshot = true;
					}
					else if(command == "takegearsscreenshot")
					{
						if(test_screenshot_taking)
						{
							screenshot_gear_item = new GearItem();

							IndigoXMLDoc doc("D:\\files\\substrata objects\\anduril.xml");
							WorldObjectRef ob = WorldObject::loadFromXMLElem(/*object_file_path=*/".", /*convert_rel_paths_to_abs_disk_paths=*/false, doc.getRootElement());

							screenshot_gear_item->id = UID(1000000);
							screenshot_gear_item->model_url = ob->model_url;
							screenshot_gear_item->materials = ob->materials;
							screenshot_gear_item->bone_name = "Spine2";
							screenshot_gear_item->translation = Vec3f((float)ob->pos.x, (float)ob->pos.y, (float)ob->pos.z);
							screenshot_gear_item->axis = ob->axis;
							screenshot_gear_item->angle = ob->angle;
							screenshot_gear_item->scale = ob->scale;
							screenshot_gear_item->name = "Anduril, flame of the west";

							screenshot_width_px = 512;
							screenshot_output_path = "test_gear_screenshot.jpg";
						}
						else
						{
							// Read GearItem from socket using its self-describing buffer_size
							const uint32 version     = screenshot_command_socket->readUInt32();
							const uint32 buffer_size = screenshot_command_socket->readUInt32();
							if(buffer_size < 8 || buffer_size > 1000000)
								throw glare::Exception("Invalid GearItem buffer_size: " + toString(buffer_size));
							std::vector<uint8> gear_buf(buffer_size);
							std::memcpy(gear_buf.data(),     &version,     sizeof(uint32));
							std::memcpy(gear_buf.data() + 4, &buffer_size, sizeof(uint32));
							screenshot_command_socket->readData(gear_buf.data() + 8, buffer_size - 8);
							BufferInStream gear_stream(gear_buf);
							screenshot_gear_item = new GearItem();
							readGearItemFromStream(gear_stream, *screenshot_gear_item);
							screenshot_width_px = screenshot_command_socket->readInt32();
							screenshot_output_path = screenshot_command_socket->readStringLengthFirst(1000);

							logAndConPrintMessage("Screenshot gear item: model_url: " + toStdString(screenshot_gear_item->model_url));
						}

						taking_gear_screenshot = true;
					}
					else if(command == "quit")
					{
						logAndConPrintMessage("Received quit command, exiting...");
						close();
					}
					else
						throw glare::Exception("received invalid screenshot command.");

					screenshot_loading_timer.reset();
					time_since_last_waiting_msg.reset();
				}
			}
			catch(glare::Exception& e)
			{
				logAndConPrintMessage("Excep while reading screenshot command from screenshot_command_socket: " + e.what() + ", exiting!");
				close();
			}
		}
	}
	if(!screenshot_output_path.empty() && gui_client.world_state)
	{
		if(taking_gear_screenshot)
		{
			// Start loading the model and all materials for the gear item
		//	Avatar::GetLODModelURLOptions model_options(gui_client.server_has_optimised_meshes, gui_client.server_opt_mesh_version);
		//	DependencyURLVector URL_vec;
		//	URL_vec.push_back(DependencyURL( Avatar::getLODModelURLForLevel(screenshot_gear_item->model_url, /*level=*/0, model_options)));
		//
		//	// Process gear materials
		//	const WorldMaterial::GetURLOptions mat_options(gui_client.server_has_basis_textures, /*area allocator=*/nullptr);
		//	for(size_t z=0; z<screenshot_gear_item->materials.size(); ++z)
		//		screenshot_gear_item->materials[z]->appendDependencyURLsBaseLevel(mat_options, URL_vec);
		//	
		//	const DependencyURLSet URLs(URL_vec.begin(), URL_vec.end());

			
			// --- Gear screenshot path ---
			// On the first call, create a temp WorldObject for the gear model and trigger loading.
			if(!screenshot_gear_model_load_started && screenshot_gear_item)
			{
				screenshot_gear_model_load_started = true;

				screenshot_gear_world_ob = new WorldObject();
				screenshot_gear_world_ob->uid = UID(100000000);
				screenshot_gear_world_ob->object_type = WorldObject::ObjectType_Generic;
				screenshot_gear_world_ob->model_url = screenshot_gear_item->model_url;
				screenshot_gear_world_ob->materials = screenshot_gear_item->materials;
				screenshot_gear_world_ob->pos = gui_client.cam_controller.getPosition(); // To make in-proximity
				screenshot_gear_world_ob->scale = screenshot_gear_item->scale;
				screenshot_gear_world_ob->angle = 0;
				screenshot_gear_world_ob->axis = Vec3f(0, 0, 1);
				screenshot_gear_world_ob->in_proximity = true; // Needed to load model
				screenshot_gear_world_ob->current_lod_level = 0;
				screenshot_gear_world_ob->max_model_lod_level = 0;
				screenshot_gear_world_ob->setAABBOS(js::AABBox(screenshot_gear_item->aabb_os_min.toVec4fPoint(), screenshot_gear_item->aabb_os_max.toVec4fPoint()));
				screenshot_gear_world_ob->transformChanged();

				WorldStateLock lock(gui_client.world_state->mutex);
				gui_client.world_state->objects.insert(screenshot_gear_world_ob->uid, screenshot_gear_world_ob);
				gui_client.loadModelForObject(screenshot_gear_world_ob.ptr(), lock);
			}

			const size_t num_model_and_tex_tasks = gui_client.load_item_queue.size() + gui_client.model_and_texture_loader_task_manager.getNumUnfinishedTasks() + gui_client.model_loaded_messages_to_process.size();

			if(time_since_last_waiting_msg.elapsed() > 1.0)
			{
				logAndConPrintMessage("Waiting for gear model to load for screenshot (loading time: " + screenshot_loading_timer.elapsedStringNSigFigs(3) + ")...");
				printVar(num_model_and_tex_tasks);
				printVar(gui_client.num_non_net_resources_downloading);
				printVar(gui_client.num_net_resources_downloading);
				time_since_last_waiting_msg.reset();
			}

			if(screenshot_loading_timer.elapsed() > 20.0)
			{
				logAndConPrintMessage("=================== Error: Took too long while trying to take gear screenshot, returning failure on command socket ===================");
				screenshot_output_path.clear();
				time_since_last_screenshot.reset();

				if(screenshot_command_socket)
				{
					screenshot_command_socket->writeInt32(1);
					screenshot_command_socket->writeStringLengthFirst("Took too long while trying to take gear screenshot");
				}

				// Remove temp WorldObject's GL and physics objects from the main scene, if created.
				if(screenshot_gear_world_ob)
				{
					gui_client.removeAndDeleteGLAndPhysicsObjectsForOb(*screenshot_gear_world_ob);

					{
						Lock lock(gui_client.world_state->mutex);
						gui_client.world_state->objects.erase(screenshot_gear_world_ob->uid);
					}
				}

				screenshot_gear_world_ob = nullptr;
				screenshot_gear_item = nullptr;
				taking_gear_screenshot = false;
				screenshot_gear_model_load_started = false;
			}

			const bool gear_loaded =
				screenshot_gear_world_ob.nonNull() &&
				screenshot_gear_world_ob->opengl_engine_ob.nonNull() &&
				(num_model_and_tex_tasks == 0) &&
				(gui_client.num_non_net_resources_downloading == 0) &&
				(gui_client.num_net_resources_downloading == 0) &&
				(time_since_last_screenshot.elapsed() > 1.0);

			if(gear_loaded)
			{
				// Create a dedicated scene for rendering the isolated gear item.
				OpenGLSceneRef gear_scene = new OpenGLScene(*opengl_engine);
				gear_scene->draw_water = false;
				gear_scene->background_colour = Colour3f(0.2f);
				gear_scene->bloom_strength = 0.3f;
				opengl_engine->addScene(gear_scene);

				OpenGLSceneRef old_scene = opengl_engine->getCurrentScene();
				opengl_engine->setCurrentScene(gear_scene);

				OpenGLMaterial env_mat;
				opengl_engine->setEnvMat(env_mat);
				opengl_engine->setSunDir(normalise(Vec4f(1,-1,1,0)));

				// Create a GLObject in the gear scene sharing mesh data with the loaded temp ob.
				GLObjectRef gear_gl_ob = opengl_engine->allocateObject();
				gear_gl_ob->mesh_data = screenshot_gear_world_ob->opengl_engine_ob->mesh_data;
				gear_gl_ob->materials = screenshot_gear_world_ob->opengl_engine_ob->materials;
				gear_gl_ob->ob_to_world_matrix = Matrix4f::scaleMatrix(screenshot_gear_item->scale.x, screenshot_gear_item->scale.y, screenshot_gear_item->scale.z); //  screenshot_gear_world_ob->opengl_engine_ob->ob_to_world_matrix;
				opengl_engine->addObject(gear_gl_ob);

				// Compute camera position to frame the bounding box.
				const js::AABBox aabb_ws = gear_gl_ob->aabb_ws;
				const Vec4f centre = aabb_ws.centroid();
				const float half_diag = (aabb_ws.max_ - aabb_ws.min_).length() * 0.5f;
				const float cam_dist = myMax(0.1f, half_diag * 3.0f);

				const Matrix4f world_to_cam =
					Matrix4f::translationMatrix(0.f, cam_dist, 0.f) *
					Matrix4f::rotationAroundXAxis(-(1.3f - Maths::pi_2<float>())) *
					Matrix4f::rotationAroundZAxis(2.0f) *
					Matrix4f::translationMatrix(-centre);

				opengl_engine->setViewportDims(screenshot_width_px, screenshot_width_px);
				opengl_engine->setNearDrawDistance(myMax(0.001f, cam_dist * 0.01f));
				opengl_engine->setMaxDrawDistance(cam_dist * 100.f);
				opengl_engine->setPerspectiveCameraTransform(world_to_cam, /*sensor_width=*/0.035f, /*lens_sensor_dist=*/0.05f, /*render_aspect_ratio=*/1.0f, /*lens_shift_up=*/0.f, /*lens_shift_right=*/0.f);

				try
				{
					opengl_engine->waitForAllBuildingProgramsToBuild();
					ImageMapUInt8Ref map = opengl_engine->drawToBufferAndReturnImageMap();
					if(map->hasAlphaChannel())
						map = map->extract3ChannelImage();
					JPEGDecoder::save(map, screenshot_output_path, JPEGDecoder::SaveOptions(/*quality=*/95));

					screenshot_output_path.clear();
					time_since_last_screenshot.reset();

					if(screenshot_command_socket.nonNull())
					{
						screenshot_command_socket->writeInt32(0);
						screenshot_command_socket->writeStringLengthFirst("Success!");
					}
				}
				catch(glare::Exception& e)
				{
					conPrint("Exception while saving gear screenshot: " + e.what());
					screenshot_output_path.clear();
					time_since_last_screenshot.reset();

					if(screenshot_command_socket.nonNull())
					{
						screenshot_command_socket->writeInt32(1);
						screenshot_command_socket->writeStringLengthFirst("Exception: " + e.what());
					}
				}

				// Remove gear GL object from gear scene.
				opengl_engine->removeObject(gear_gl_ob);

				// Restore main scene.
				opengl_engine->setCurrentScene(old_scene);
				opengl_engine->removeScene(gear_scene);

				// Remove temp WorldObject's GL and physics objects from the main scene.
				gui_client.removeAndDeleteGLAndPhysicsObjectsForOb(*screenshot_gear_world_ob);

				{
					Lock lock(gui_client.world_state->mutex);
					gui_client.world_state->objects.erase(screenshot_gear_world_ob->uid);
				}

				screenshot_gear_world_ob = nullptr;
				screenshot_gear_item = nullptr;
				taking_gear_screenshot = false;
				screenshot_gear_model_load_started = false;
			}
		}
		else // Normal world/map screenshot path
		{
			gui_client.cam_controller.setAngles(screenshot_camangles);
			gui_client.cam_controller.setFirstAndThirdPersonPositions(screenshot_campos);
			gui_client.player_physics.setEyePosition(screenshot_campos);

			// Enable fly mode so we don't just fall to the ground
			ui->actionFly_Mode->setChecked(true);
			gui_client.player_physics.setFlyModeEnabled(true);
			gui_client.thirdPersonCameraToggled(false); // Make sure in first-person view and remove our avatar model if it exists.
			ui->actionThird_Person_Camera->setChecked(false);

			size_t num_obs;
			{
				Lock lock(gui_client.world_state->mutex);
				num_obs = gui_client.world_state->objects.size();
			}

			ui->glWidget->take_map_screenshot = taking_map_screenshot;
			ui->glWidget->screenshot_ortho_sensor_width_m = screenshot_ortho_sensor_width_m;

			const size_t num_model_and_tex_tasks = gui_client.load_item_queue.size() + gui_client.model_and_texture_loader_task_manager.getNumUnfinishedTasks() + gui_client.model_loaded_messages_to_process.size();

			if(time_since_last_waiting_msg.elapsed() > 1.0)
			{
				conPrint("---------------Waiting for loading to be done for screenshot ---------------");
				printVar(num_obs);
				printVar(num_model_and_tex_tasks);
				printVar(gui_client.num_non_net_resources_downloading);
				printVar(gui_client.num_net_resources_downloading);

				time_since_last_waiting_msg.reset();
			}

			const bool loaded_all =
				(time_since_last_screenshot.elapsed() > 3.0) && // Bit of a hack to allow time for the shadow mapping to render properly
				(num_obs > 0 || total_timer.elapsed() >= 15.0) && // Wait until we have downloaded some objects from the server, or (if the world is empty) X seconds have elapsed.
				(total_timer.elapsed() >= 4.0) && // Bit of a hack to allow time for the shadow mapping to render properly, also for the initial object query responses to arrive
				(num_model_and_tex_tasks == 0) &&
				(gui_client.num_non_net_resources_downloading == 0) &&
				(gui_client.num_net_resources_downloading == 0) &&
				(gui_client.terrain_system && gui_client.terrain_system->isTerrainFullyBuilt());

			if(loaded_all)
			{
				conPrint("Setting up for screenshot...");

				ui->editorDockWidget->hide();
				ui->chatDockWidget->hide();
				ui->diagnosticsDockWidget->hide();

				const int target_viewport_w = taking_map_screenshot ? (screenshot_width_px * 2) : (650 * 2); // Existing screenshots are 650 px x 437 px.
				const int target_viewport_h = taking_map_screenshot ? (screenshot_width_px * 2) : (437 * 2);

				conPrint("Setting geometry size...");

				// Make the gl widget a certain size so that the screenshot size / aspect ratio is consistent.
				ui->glWidget->setGeometry(0, 0, target_viewport_w, target_viewport_h);

				if(taking_map_screenshot)
					gui_client.removeParcelObjects();

				// Highlight requested parcel_id
				if(screenshot_highlight_parcel_id != -1)
				{
					Lock lock(gui_client.world_state->mutex);

					gui_client.addParcelObjects();

					auto res = gui_client.world_state->parcels.find(ParcelID(screenshot_highlight_parcel_id));
					if(res != gui_client.world_state->parcels.end())
					{
						// Deselect any existing gl objects
						ui->glWidget->opengl_engine->deselectAllObjects();

						gui_client.selected_parcel = res->second;
						ui->glWidget->opengl_engine->selectObject(gui_client.selected_parcel->opengl_engine_ob);
						ui->glWidget->opengl_engine->setSelectionOutlineColour(PARCEL_OUTLINE_COLOUR);
						ui->glWidget->opengl_engine->setSelectionOutlineWidth(6.0f);
					}
				}

				ui->glWidget->take_map_screenshot = taking_map_screenshot;

				opengl_engine->getCurrentScene()->draw_overlay_objects = false; // Hide UI

				opengl_engine->getCurrentScene()->cloud_shadows = false;

				try
				{
					conPrint("Taking screenshot...");

					ui->glWidget->updateGL(); // Make sure QGLWidget::paintGL gets called to set camera transform, sensor width etc.

					opengl_engine->setViewportDims(target_viewport_w, target_viewport_h);
					ImageMapUInt8Ref map = opengl_engine->drawToBufferAndReturnImageMap();
					if(map->hasAlphaChannel())
						map = map->extract3ChannelImage();

					JPEGDecoder::save(map, screenshot_output_path, JPEGDecoder::SaveOptions(/*quality=*/95));

					// Reset screenshot state
					screenshot_output_path.clear();

					time_since_last_screenshot.reset();

					if(screenshot_command_socket.nonNull())
					{
						screenshot_command_socket->writeInt32(0); // Write success msg
						screenshot_command_socket->writeStringLengthFirst("Success!");
					}
				}
				catch(glare::Exception& e)
				{
					conPrint("Excep while saving screenshot: " + e.what());

					// Reset screenshot state
					screenshot_output_path.clear();

					time_since_last_screenshot.reset();

					if(screenshot_command_socket.nonNull())
					{
						screenshot_command_socket->writeInt32(1); // Write failure msg
						screenshot_command_socket->writeStringLengthFirst("Exception encountered: " + e.what());
					}
				}
			}
		} // end else (normal world/map screenshot path)
	}
}


static std::string printableServerURL(const std::string& hostname, const std::string& userpath)
{
	if(userpath.empty())
		return hostname;
	else
		return hostname + "/" + userpath;
}


void MainWindow::updateStatusBar()
{
	ZoneScoped; // Tracy profiler

	std::string status;
	switch(gui_client.connection_state)
	{
	case GUIClient::ServerConnectionState_NotConnected:
		status += "Not connected to server.";
		break;
	case GUIClient::ServerConnectionState_Connecting:
		status += "Connecting to " + printableServerURL(gui_client.server_hostname, gui_client.server_worldname) + "...";
		break;
	case GUIClient::ServerConnectionState_Connected:
		status += "Connected to " + printableServerURL(gui_client.server_hostname, gui_client.server_worldname);
		break;
	}

	const int total_num_non_net_resources_downloading = (int)gui_client.num_non_net_resources_downloading + (int)gui_client.download_queue.size();
	if(total_num_non_net_resources_downloading > 0)
		status += " | Downloading " + toString(total_num_non_net_resources_downloading) + ((total_num_non_net_resources_downloading == 1) ? " resource..." : " resources...");

	if(gui_client.num_net_resources_downloading > 0)
		status += " | Downloading " + toString(gui_client.num_net_resources_downloading) + ((gui_client.num_net_resources_downloading == 1) ? " web resource..." : " web resources...");

	if(gui_client.num_resources_uploading > 0)
		status += " | Uploading " + toString(gui_client.num_resources_uploading) + ((gui_client.num_resources_uploading == 1) ? " resource..." : " resources...");

	const size_t num_model_and_tex_tasks = gui_client.load_item_queue.size() + gui_client.model_and_texture_loader_task_manager.getNumUnfinishedTasks() + (gui_client.model_loaded_messages_to_process.size() + gui_client.texture_loaded_messages_to_process.size());
	if(num_model_and_tex_tasks > 0)
		status += " | Loading " + toString(num_model_and_tex_tasks) + ((num_model_and_tex_tasks == 1) ? " model or texture..." : " models and textures...");

	this->statusBar()->showMessage(QtUtils::toQString(status));
}


static void enqueueMessageToSend(ClientThread& client_thread, SocketBufferOutStream& packet)
{
	MessageUtils::updatePacketLengthField(packet);

	client_thread.enqueueDataToSend(packet.buf);
}


void MainWindow::on_actionAvatarSettings_triggered()
{
	AvatarSettingsDialog dialog(this->base_dir_path, this->settings, gui_client.resource_manager, &gui_client.animation_manager);
	const int res = dialog.exec();
	ui->glWidget->makeCurrent();// Change back from the dialog GL context to the mainwindow GL context.

	if((res == QDialog::Accepted) && dialog.loaded_mesh.nonNull()) //  loaded_object.nonNull()) // If the dialog was accepted, and we loaded something:
	{
		try
		{
			gui_client.updateOurAvatarModel(dialog.loaded_mesh, dialog.result_path, dialog.pre_ob_to_world_matrix, dialog.loaded_materials);
		}
		catch(glare::Exception& e)
		{
			// Show error
			print(e.what());
			QErrorMessage m;
			m.showMessage(QtUtils::toQString(e.what()));
			m.exec();
		}
	}
}


void MainWindow::on_actionAddObject_triggered()
{
	const Vec3d ob_pos = gui_client.cam_controller.getFirstPersonPosition() + gui_client.cam_controller.getForwardsVec() * 2.0f;

	// Check permissions
	bool ob_pos_in_parcel;
	const bool have_creation_perms = gui_client.haveParcelObjectCreatePermissions(ob_pos, ob_pos_in_parcel);
	if(!have_creation_perms)
	{
		if(ob_pos_in_parcel)
			showErrorNotification("You do not have write permissions, and are not an admin for this parcel.");
		else
			showErrorNotification("You can only create objects in a parcel that you have write permissions for.");
		return;
	}

	AddObjectDialog dialog(this->base_dir_path, this->settings, gui_client.resource_manager, 
#ifdef _WIN32
		this->device_manager.ptr,
#else
		NULL,
#endif
		main_task_manager, high_priority_task_manager
	);
	const int res = dialog.exec();
	ui->glWidget->makeCurrent(); // Change back from the dialog GL context to the mainwindow GL context.

	if((res == QDialog::Accepted)/* && !dialog.loaded_materials.empty()*/) // If dialog was accepted, and we loaded an object successfully in it:
	{
		try
		{
			const Vec3d adjusted_ob_pos = ob_pos + gui_client.cam_controller.getRightVec() * dialog.ob_cam_right_translation + gui_client.cam_controller.getUpVec() * dialog.ob_cam_up_translation; // Centre object in front of camera

			// Some mesh types have a rotation to bring them to our z-up convention.  Don't change the rotation on those.
			Vec3f axis(0, 0, 1);
			float angle = 0;
			if(dialog.axis == Vec3f(0, 0, 1))
			{
				// If we don't have a rotation to z-up, make object face camera.
				angle = Maths::roundToMultipleFloating((float)gui_client.cam_controller.getAngles().x - Maths::pi_2<float>(), Maths::pi_4<float>()); // Round to nearest 45 degree angle, facing camera.
			}
			else
			{
				axis = dialog.axis;
				angle = dialog.angle;
			}

			gui_client.createObject(
				dialog.result_path,
				dialog.loaded_mesh,
				dialog.loaded_mesh_is_image_cube,
				dialog.loaded_voxels,
				adjusted_ob_pos,
				dialog.scale,
				axis,
				angle,
				dialog.loaded_materials
			);
		}
		catch(glare::Exception& e)
		{
			// Show error
			print(e.what());
			QErrorMessage m;
			m.showMessage(QtUtils::toQString(e.what()));
			m.exec();
		}
	}
}


void MainWindow::on_actionAddHypercard_triggered()
{
	const float quad_w = 0.4f;
	const Vec3d ob_pos = gui_client.cam_controller.getFirstPersonPosition() + gui_client.cam_controller.getForwardsVec() * 2.0f -
		gui_client.cam_controller.getUpVec() * quad_w * 0.5f -
		gui_client.cam_controller.getRightVec() * quad_w * 0.5f;

	// Check permissions
	bool ob_pos_in_parcel;
	const bool have_creation_perms = gui_client.haveParcelObjectCreatePermissions(ob_pos, ob_pos_in_parcel);
	if(!have_creation_perms)
	{
		if(ob_pos_in_parcel)
			showErrorNotification("You do not have write permissions, and are not an admin for this parcel.");
		else
			showErrorNotification("You can only create hypercards in a parcel that you have write permissions for.");
		return;
	}

	WorldObjectRef new_world_object = new WorldObject();
	new_world_object->uid = UID(gui_client.nextCreateObjectToken()); // UID will be set by the server. Send a random token which we will receive back in a CreateObjectResponse msg, allowing us to select the object.
	new_world_object->object_type = WorldObject::ObjectType_Hypercard;
	new_world_object->pos = ob_pos;
	new_world_object->axis = Vec3f(0, 0, 1);
	new_world_object->angle = Maths::roundToMultipleFloating((float)gui_client.cam_controller.getAngles().x - Maths::pi_2<float>(), Maths::pi_4<float>()); // Round to nearest 45 degree angle.
	new_world_object->scale = Vec3f(0.4f);
	new_world_object->content = "Select the object \nto edit this text";
	new_world_object->setAABBOS(WorldObject::getHypercardAABBos());

	// Send CreateObject message to server
	{
		MessageUtils::initPacket(scratch_packet, Protocol::CreateObject);
		new_world_object->writeToNetworkStream(scratch_packet);

		enqueueMessageToSend(*gui_client.client_thread, scratch_packet);
	}

	showInfoNotification("Added hypercard.");
}


void MainWindow::on_actionAdd_Text_triggered()
{
	const float quad_w = 0.4f;
	const Vec3d ob_pos = gui_client.cam_controller.getFirstPersonPosition() + gui_client.cam_controller.getForwardsVec() * 2.0f -
		gui_client.cam_controller.getUpVec() * quad_w * 0.5f -
		gui_client.cam_controller.getRightVec() * quad_w * 0.5f;

	// Check permissions
	bool ob_pos_in_parcel;
	const bool have_creation_perms = gui_client.haveParcelObjectCreatePermissions(ob_pos, ob_pos_in_parcel);
	if(!have_creation_perms)
	{
		if(ob_pos_in_parcel)
			showErrorNotification("You do not have write permissions, and are not an admin for this parcel.");
		else
			showErrorNotification("You can only create text in a parcel that you have write permissions for.");
		return;
	}

	Quatf rot_upright = Quatf::fromAxisAndAngle(Vec3f(1,0,0), Maths::pi_2<float>());
	Quatf face_cam_rot = Quatf::fromAxisAndAngle(Vec3f(0,0,1), Maths::roundToMultipleFloating((float)gui_client.cam_controller.getAngles().x - Maths::pi_2<float>(), Maths::pi_4<float>())); // Round to nearest 45 degree angle.
	Quatf total_rot = face_cam_rot * rot_upright;
	Vec4f total_rot_axis;
	float total_rot_angle;
	total_rot.toAxisAndAngle(total_rot_axis, total_rot_angle);

	WorldObjectRef new_world_object = new WorldObject();
	new_world_object->uid = UID(gui_client.nextCreateObjectToken()); // UID will be set by the server. Send a random token which we will receive back in a CreateObjectResponse msg, allowing us to select the object.
	new_world_object->object_type = WorldObject::ObjectType_Text;
	new_world_object->pos = ob_pos;
	new_world_object->axis = toVec3f(total_rot_axis);
	new_world_object->angle = total_rot_angle;
	new_world_object->scale = Vec3f(0.4f);
	new_world_object->content = "Some Text";
	new_world_object->setAABBOS(js::AABBox(Vec4f(0,0,0,1), Vec4f(10,1,0,1))); // TEMP HACK NOTE: actually depends on text content.

	new_world_object->materials.resize(1);
	new_world_object->materials[0] = new WorldMaterial();
	new_world_object->materials[0]->flags = WorldMaterial::COLOUR_TEX_HAS_ALPHA_FLAG | WorldMaterial::DOUBLE_SIDED_FLAG;

	// Send CreateObject message to server
	{
		MessageUtils::initPacket(scratch_packet, Protocol::CreateObject);
		new_world_object->writeToNetworkStream(scratch_packet);

		enqueueMessageToSend(*gui_client.client_thread, scratch_packet);
	}

	showInfoNotification("Added Text.");
}


void MainWindow::on_actionAdd_Spotlight_triggered()
{
	const float quad_w = 0.4f;
	const Vec3d ob_pos = gui_client.cam_controller.getFirstPersonPosition() + gui_client.cam_controller.getForwardsVec() * 2.0f -
		gui_client.cam_controller.getUpVec() * quad_w * 0.5f -
		gui_client.cam_controller.getRightVec() * quad_w * 0.5f;

	// Check permissions
	bool ob_pos_in_parcel;
	const bool have_creation_perms = gui_client.haveParcelObjectCreatePermissions(ob_pos, ob_pos_in_parcel);
	if(!have_creation_perms)
	{
		if(ob_pos_in_parcel)
			showErrorNotification("You do not have write permissions, and are not an admin for this parcel.");
		else
			showErrorNotification("You can only create spotlights in a parcel that you have write permissions for.");
		return;
	}

	WorldObjectRef new_world_object = new WorldObject();
	new_world_object->uid = UID(gui_client.nextCreateObjectToken()); // UID will be set by the server. Send a random token which we will receive back in a CreateObjectResponse msg, allowing us to select the object.
	new_world_object->object_type = WorldObject::ObjectType_Spotlight;
	new_world_object->pos = ob_pos;
	new_world_object->axis = Vec3f(0, 0, 1);
	new_world_object->angle = 0;
	new_world_object->scale = Vec3f(1.f);

	new_world_object->type_data.spotlight_data.cone_start_angle = 0.317560429291521f; // = std::acos(0.95f); (old fixed value)
	new_world_object->type_data.spotlight_data.cone_end_angle   = 0.451026811796262f; // = std::acos(0.9f);  (old fixed value)

	// Emitting material
	new_world_object->materials.push_back(new WorldMaterial());
	new_world_object->materials.back()->emission_lum_flux_or_lum = 100000.f;

	// Spotlight housing material
	new_world_object->materials.push_back(new WorldMaterial());

	new_world_object->setAABBOS(WorldObject::getSpotlightAABBos());


	// Send CreateObject message to server
	{
		MessageUtils::initPacket(scratch_packet, Protocol::CreateObject);
		new_world_object->writeToNetworkStream(scratch_packet);

		enqueueMessageToSend(*gui_client.client_thread, scratch_packet);
	}

	showInfoNotification("Added spotlight.");
}


void MainWindow::on_actionAdd_Seat_triggered()
{
	const float seat_w = 0.5f;
	const Vec3d ob_pos = gui_client.cam_controller.getFirstPersonPosition() + gui_client.cam_controller.getForwardsVec() * 2.0f -
		Vec3d(0,0,PlayerPhysics::getEyeHeight() * 0.3f);

	// Check permissions
	bool ob_pos_in_parcel;
	const bool have_creation_perms = gui_client.haveParcelObjectCreatePermissions(ob_pos, ob_pos_in_parcel);
	if(!have_creation_perms)
	{
		if(ob_pos_in_parcel)
			showErrorNotification("You do not have write permissions, and are not an admin for this parcel.");
		else
			showErrorNotification("You can only create seats in a parcel that you have write permissions for.");
		return;
	}

	WorldObjectRef new_world_object = new WorldObject();
	new_world_object->uid = UID(gui_client.nextCreateObjectToken()); // UID will be set by the server. Send a random token which we will receive back in a CreateObjectResponse msg, allowing us to select the object.
	new_world_object->object_type = WorldObject::ObjectType_Seat;
	new_world_object->pos = ob_pos;
	new_world_object->axis = Vec3f(0, 0, 1);
	new_world_object->angle = Maths::roundToMultipleFloating((float)gui_client.cam_controller.getAngles().x - Maths::pi_2<float>(), Maths::pi_4<float>()); // Face player
	new_world_object->scale = Vec3f(seat_w, seat_w, 1.f);

	// Set default seat data
	new_world_object->type_data.seat_data.upper_leg_angle = 1.57f; // ~90 degrees, legs bent forward at hips
	new_world_object->type_data.seat_data.lower_leg_angle = 1.57f; // ~90 degrees, bent at knees (negated in code)
	new_world_object->type_data.seat_data.upper_arm_angle = 2.65f; // ~152 degrees from overhead, arms down and slightly out
	new_world_object->type_data.seat_data.lower_arm_angle = 0.1f; // ~6 degrees, very slight elbow bend

	// Default material
	new_world_object->materials.push_back(new WorldMaterial());
	new_world_object->materials.back()->colour_rgb = Colour3f(0.4f, 0.5f, 0.6f);
	new_world_object->materials.back()->opacity = ScalarVal(0.5f);

	new_world_object->setAABBOS(gui_client.seat_opengl_mesh->aabb_os);

	// Send CreateObject message to server
	{
		MessageUtils::initPacket(scratch_packet, Protocol::CreateObject);
		new_world_object->writeToNetworkStream(scratch_packet);

		enqueueMessageToSend(*gui_client.client_thread, scratch_packet);
	}

	showInfoNotification("Added seat.");
}


void MainWindow::on_actionAdd_Particle_Emitter_triggered()
{
	const Vec3d ob_pos = gui_client.cam_controller.getFirstPersonPosition() + gui_client.cam_controller.getForwardsVec() * 2.0f;

	// Check permissions
	bool ob_pos_in_parcel;
	const bool have_creation_perms = gui_client.haveParcelObjectCreatePermissions(ob_pos, ob_pos_in_parcel);
	if(!have_creation_perms)
	{
		if(ob_pos_in_parcel)
			showErrorNotification("You do not have write permissions, and are not an admin for this parcel.");
		else
			showErrorNotification("You can only create particle emitters in a parcel that you have write permissions for.");
		return;
	}

	WorldObjectRef new_world_object = new WorldObject();
	new_world_object->uid = UID(gui_client.nextCreateObjectToken()); // UID will be set by the server. Send a random token which we will receive back in a CreateObjectResponse msg, allowing us to select the object.
	new_world_object->object_type = WorldObject::ObjectType_ParticleEmitter;
	new_world_object->pos = ob_pos;
	new_world_object->axis = Vec3f(0, 0, 1);
	new_world_object->angle = 0;
	new_world_object->scale = Vec3f(1.f);

	new_world_object->particle_params = new SharedParticleParams(); // Default params

	// The bounds of the marker cylinder, see MeshBuilding::makeParticleEmitterMarkerMesh().
	const float half_w = 0.1f;
	new_world_object->setAABBOS(js::AABBox(Vec4f(-half_w, -half_w, -half_w, 1), Vec4f(half_w, half_w, half_w, 1)));

	// Send CreateObject message to server
	{
		MessageUtils::initPacket(scratch_packet, Protocol::CreateObject);
		new_world_object->writeToNetworkStream(scratch_packet);

		enqueueMessageToSend(*gui_client.client_thread, scratch_packet);
	}

	showInfoNotification("Added particle emitter.");
}


void MainWindow::on_actionAdd_Portal_triggered()
{
	const Vec3d ob_pos = gui_client.cam_controller.getFirstPersonPosition() + 
		removeComponentInDir(gui_client.cam_controller.getForwardsVec(), Vec3d(0,0,1)) * 3.0f - // Forwards from the camera position, parallel to ground plane
		Vec3d(0,0,PlayerPhysics::getEyeHeight()); // Then drop down to ground level that the player is standing on.

	// Check permissions
	bool ob_pos_in_parcel;
	const bool have_creation_perms = gui_client.haveParcelObjectCreatePermissions(ob_pos, ob_pos_in_parcel);
	if(!have_creation_perms)
	{
		if(ob_pos_in_parcel)
			showErrorNotification("You do not have write permissions, and are not an admin for this parcel.");
		else
			showErrorNotification("You can only create portals in a parcel that you have write permissions for.");
		return;
	}

	WorldObjectRef new_world_object = new WorldObject();
	new_world_object->uid = UID(gui_client.nextCreateObjectToken()); // UID will be set by the server. Send a random token which we will receive back in a CreateObjectResponse msg, allowing us to select the object.
	new_world_object->object_type = WorldObject::ObjectType_Portal;
	new_world_object->pos = ob_pos;
	new_world_object->axis = Vec3f(0, 0, 1);
	new_world_object->angle = Maths::roundToMultipleFloating((float)gui_client.cam_controller.getAngles().x - Maths::pi_2<float>(), Maths::pi_4<float>()); // Round to nearest 45 degree angle, facing player.
	new_world_object->scale = Vec3f(1.f);

	new_world_object->setAABBOS(WorldObject::getPortalAABBos());


	// Send CreateObject message to server
	{
		MessageUtils::initPacket(scratch_packet, Protocol::CreateObject);
		new_world_object->writeToNetworkStream(scratch_packet);

		enqueueMessageToSend(*gui_client.client_thread, scratch_packet);
	}

	showInfoNotification("Added portal.");
}


void MainWindow::on_actionAdd_Web_View_triggered()
{
	const float quad_w = 0.4f;
	const Vec3d ob_pos = gui_client.cam_controller.getFirstPersonPosition() + gui_client.cam_controller.getForwardsVec() * 2.0f -
		gui_client.cam_controller.getUpVec() * quad_w * 0.5f -
		gui_client.cam_controller.getRightVec() * quad_w * 0.5f;

	// Check permissions
	bool ob_pos_in_parcel;
	const bool have_creation_perms = gui_client.haveParcelObjectCreatePermissions(ob_pos, ob_pos_in_parcel);
	if(!have_creation_perms)
	{
		if(ob_pos_in_parcel)
			showErrorNotification("You do not have write permissions, and are not an admin for this parcel.");
		else
			showErrorNotification("You can only create web views in a parcel that you have write permissions for.");
		return;
	}

	WorldObjectRef new_world_object = new WorldObject();
	new_world_object->uid = UID(gui_client.nextCreateObjectToken()); // UID will be set by the server. Send a random token which we will receive back in a CreateObjectResponse msg, allowing us to select the object.
	new_world_object->object_type = WorldObject::ObjectType_WebView;
	new_world_object->pos = ob_pos;
	new_world_object->axis = Vec3f(0, 0, 1);
	new_world_object->angle = Maths::roundToMultipleFloating((float)gui_client.cam_controller.getAngles().x - Maths::pi_2<float>(), Maths::pi_4<float>()); // Round to nearest 45 degree angle.
	new_world_object->scale = Vec3f(/*width=*/1.f, /*depth=*/0.02f, /*height=*/1080.f / 1920.f);
	new_world_object->max_model_lod_level = 0;

	new_world_object->target_url = "https://substrata.info/"; // Use a default URL - indicates to users how to set the URL.

	new_world_object->materials.resize(2);
	new_world_object->materials[0] = new WorldMaterial();
	new_world_object->materials[0]->colour_rgb = Colour3f(1.f);
	new_world_object->materials[1] = new WorldMaterial();

	new_world_object->setAABBOS(WorldObject::getWebViewAABBos());


	// Send CreateObject message to server
	{
		MessageUtils::initPacket(scratch_packet, Protocol::CreateObject);
		new_world_object->writeToNetworkStream(scratch_packet);

		enqueueMessageToSend(*gui_client.client_thread, scratch_packet);
	}

	showInfoNotification("Added web view.");
}


void MainWindow::on_actionAdd_Video_triggered()
{
	try
	{
		const float quad_w = 0.4f;
		const Vec3d ob_pos = gui_client.cam_controller.getFirstPersonPosition() + gui_client.cam_controller.getForwardsVec() * 2.0f -
			gui_client.cam_controller.getUpVec() * quad_w * 0.5f -
			gui_client.cam_controller.getRightVec() * quad_w * 0.5f;

		// Check permissions
		bool ob_pos_in_parcel;
		const bool have_creation_perms = gui_client.haveParcelObjectCreatePermissions(ob_pos, ob_pos_in_parcel);
		if(!have_creation_perms)
		{
			if(ob_pos_in_parcel)
				showErrorNotification("You do not have write permissions, and are not an admin for this parcel.");
			else
				showErrorNotification("You can only create videos in a parcel that you have write permissions for.");
			return;
		}

		AddVideoDialog dialog(this->settings, gui_client.resource_manager, 
#ifdef _WIN32
			this->device_manager.ptr
#else
			NULL
#endif
		);
		const int res = dialog.exec();

		if(res == QDialog::Accepted)
		{
			std::string use_URL;
			if(dialog.wasResultLocalPath())
			{
				if(dialog.getVideoLocalPath() == "")
					return;

				// Copy model to local resources dir if not already there.  UploadResourceThread will read from here.
				use_URL = gui_client.resource_manager->copyLocalFileToResourceDirAndReturnURL(dialog.getVideoLocalPath());
			}
			else
			{
				if(dialog.getVideoURL() == "")
					return;

				use_URL = dialog.getVideoURL();
			}

			WorldObjectRef new_world_object = new WorldObject();
			new_world_object->uid = UID(gui_client.nextCreateObjectToken()); // UID will be set by the server. Send a random token which we will receive back in a CreateObjectResponse msg, allowing us to select the object.
			new_world_object->object_type = WorldObject::ObjectType_Video;
			new_world_object->pos = ob_pos;
			new_world_object->axis = Vec3f(0, 0, 1);
			new_world_object->angle = Maths::roundToMultipleFloating((float)gui_client.cam_controller.getAngles().x - Maths::pi_2<float>(), Maths::pi_4<float>()); // Round to nearest 45 degree angle.
			new_world_object->scale = Vec3f(/*width=*/1.f, /*depth=*/0.02f, /*height=*/(float)dialog.video_height / dialog.video_width);
			new_world_object->max_model_lod_level = 0;

			BitUtils::setBit(new_world_object->flags, WorldObject::VIDEO_AUTOPLAY | WorldObject::VIDEO_LOOP);

			new_world_object->materials.resize(2);
			new_world_object->materials[0] = new WorldMaterial();
			new_world_object->materials[0]->colour_rgb = Colour3f(0.f);
			new_world_object->materials[0]->emission_lum_flux_or_lum = 20000; // NOTE: this material data is generally not used in loadModelForObject() for ObjectType_Video.
			new_world_object->materials[0]->emission_rgb = Colour3f(1.f);
			new_world_object->materials[0]->emission_texture_url = use_URL; // Video URL is stored in emission_texture_url. (need to put here so it is a resource dependency)
			new_world_object->materials[1] = new WorldMaterial();

			new_world_object->setAABBOS(WorldObject::getVideoAABBos());


			// Send CreateObject message to server
			{
				MessageUtils::initPacket(scratch_packet, Protocol::CreateObject);
				new_world_object->writeToNetworkStream(scratch_packet);

				enqueueMessageToSend(*gui_client.client_thread, scratch_packet);
			}

			showInfoNotification("Added video.");
		}
	}
	catch(glare::Exception& e)
	{
		// Show error
		print(e.what());
		QErrorMessage m;
		m.showMessage(QtUtils::toQString(e.what()));
		m.exec();
	}
}


void MainWindow::on_actionAdd_Audio_Source_triggered()
{
	try
	{
		const float quad_w = 0.0f;
		const Vec3d ob_pos = gui_client.cam_controller.getFirstPersonPosition() + gui_client.cam_controller.getForwardsVec() * 2.0f -
			gui_client.cam_controller.getUpVec() * quad_w * 0.5f -
			gui_client.cam_controller.getRightVec() * quad_w * 0.5f;

		// Check permissions
		bool ob_pos_in_parcel;
		const bool have_creation_perms = gui_client.haveParcelObjectCreatePermissions(ob_pos, ob_pos_in_parcel);
		if(!have_creation_perms)
		{
			if(ob_pos_in_parcel)
				showErrorNotification("You do not have write permissions, and are not an admin for this parcel.");
			else
				showErrorNotification("You can only create audio sources in a parcel that you have write permissions for.");
			return;
		}

		const QString last_audio_dir = settings->value("mainwindow/lastAudioFileDir").toString();

		QFileDialog::Options options;
		QString selected_filter;
		const QString selected_filename = QFileDialog::getOpenFileName(this,
			tr("Select audio file..."),
			last_audio_dir,
			tr("Audio file (*.mp3 *.wav)"), // tr("Audio file (*.mp3 *.m4a *.aac *.wav)"),
			&selected_filter,
			options
		);

		if(selected_filename != "")
		{
			settings->setValue("mainwindow/lastAudioFileDir", QtUtils::toQString(FileUtils::getDirectory(QtUtils::toIndString(selected_filename))));

			const std::string path = QtUtils::toStdString(selected_filename);

			// Compute hash over audio file
			const uint64 audio_file_hash = FileChecksum::fileChecksum(path);

			const URLString audio_file_URL = ResourceManager::URLForPathAndHash(path, audio_file_hash);

			// Copy audio file to local resources dir.  UploadResourceThread will read from here.
			gui_client.resource_manager->copyLocalFileToResourceDir(path, audio_file_URL);

			const URLString model_URL = "Capsule_obj_7611321750126528672.bmesh"; // This file is in the client distribution.
		
			WorldObjectRef new_world_object = new WorldObject();
			new_world_object->uid = UID(gui_client.nextCreateObjectToken()); // UID will be set by the server. Send a random token which we will receive back in a CreateObjectResponse msg, allowing us to select the object.
			new_world_object->object_type = WorldObject::ObjectType_Generic;
			new_world_object->pos = ob_pos;
			new_world_object->axis = Vec3f(0, 0, 1);
			new_world_object->angle = 0;
			new_world_object->scale = Vec3f(0.2f);
			new_world_object->model_url = model_URL;
			new_world_object->audio_source_url = audio_file_URL;
			new_world_object->materials.resize(1);
			new_world_object->materials[0] = new WorldMaterial();
			new_world_object->materials[0]->colour_rgb = Colour3f(1,0,0);

			// Set aabb_ws
			
			/*WorldObject loaded_object;
			BatchedMeshRef batched_mesh;
			ModelLoading::makeGLObjectForModelFile(task_manager, model_obj_path, batched_mesh, loaded_object);
			if(batched_mesh.nonNull())
			{
				const js::AABBox aabb_os = batched_mesh->aabb_os;
				new_world_object->aabb_ws = aabb_os.transformedAABB(obToWorldMatrix(*new_world_object));
			}*/

			const js::AABBox aabb_os(Vec4f(-0.25f, -0.25f, -0.5f, 1.0f), Vec4f(0.25f, 0.25f, 0.5f, 1.0f)); // AABB os of capsule.obj
			new_world_object->setAABBOS(aabb_os);


			// Send CreateObject message to server
			{
				MessageUtils::initPacket(scratch_packet, Protocol::CreateObject);
				new_world_object->writeToNetworkStream(scratch_packet);

				enqueueMessageToSend(*gui_client.client_thread, scratch_packet);
			}

			showInfoNotification("Added audio source.");
		}
	}
	catch(glare::Exception& e)
	{
		QMessageBox msgBox;
		msgBox.setWindowTitle("Error");
		msgBox.setText(QtUtils::toQString(e.what()));
		msgBox.exec();
	}
}


void MainWindow::on_actionAdd_Decal_triggered()
{
	// Offset down by 0.25 to allow for centering with voxel width of 0.5.
	const Vec3d ob_pos = gui_client.cam_controller.getFirstPersonPosition() + gui_client.cam_controller.getForwardsVec() * 2.0f - Vec3d(0.25, 0.25, 0.25);

	// Check permissions
	bool ob_pos_in_parcel;
	const bool have_creation_perms = gui_client.haveParcelObjectCreatePermissions(ob_pos, ob_pos_in_parcel);
	if(!have_creation_perms)
	{
		if(ob_pos_in_parcel)
			showErrorNotification("You do not have write permissions, and are not an admin for this parcel.");
		else
			showErrorNotification("You can only create objects in a parcel that you have write permissions for.");
		return;
	}


	const Quatf facing_rot = Quatf::fromAxisAndAngle(Vec3f(0, 0, 1), Maths::roundToMultipleFloating((float)gui_client.cam_controller.getAngles().x - Maths::pi_2<float>(), Maths::pi_4<float>())); // Round to nearest 45 degree angle.
	const Quatf x_y_plane_to_vert_rot = Quatf::fromAxisAndAngle(Vec3f(1, 0, 0), Maths::pi_2<float>());

	Vec4f axis;
	float angle;
	(facing_rot * x_y_plane_to_vert_rot).toAxisAndAngle(axis, angle);

	WorldObjectRef new_world_object = new WorldObject();
	new_world_object->uid = UID(gui_client.nextCreateObjectToken()); // UID will be set by the server. Send a random token which we will receive back in a CreateObjectResponse msg, allowing us to select the object.
	new_world_object->object_type = WorldObject::ObjectType_Generic;
	new_world_object->pos = ob_pos;
	new_world_object->axis = Vec3f(axis);
	new_world_object->angle = angle;
	new_world_object->scale = Vec3f(1.f, 1.f, 1.f);
	new_world_object->max_model_lod_level = 0;
	BitUtils::zeroBit(new_world_object->flags, WorldObject::COLLIDABLE_FLAG); // make non-collidable.


	URLString unit_cube_mesh_URL = "unit_cube_bmesh_7263660735544605926.bmesh";
	if(!gui_client.resource_manager->isFileForURLPresent(unit_cube_mesh_URL))
	{
		Reference<Indigo::Mesh> indigo_mesh = MeshBuilding::makeUnitCubeIndigoMesh();
		BatchedMeshRef mesh = BatchedMesh::buildFromIndigoMesh(*indigo_mesh);
		const std::string bmesh_disk_path = PlatformUtils::getTempDirPath() + "/unit_cube.bmesh";
		mesh->writeToFile(bmesh_disk_path);
		unit_cube_mesh_URL = gui_client.resource_manager->copyLocalFileToResourceDirAndReturnURL(bmesh_disk_path);
		assert(unit_cube_mesh_URL == "unit_cube_bmesh_7263660735544605926.bmesh");
	}

	new_world_object->model_url = unit_cube_mesh_URL;

	new_world_object->materials.resize(1);
	new_world_object->materials[0] = new WorldMaterial();
	new_world_object->materials[0]->flags = WorldMaterial::DECAL_FLAG;

	const js::AABBox aabb_os = gui_client.image_cube_shape.getAABBOS();
	new_world_object->setAABBOS(aabb_os);


	// Send CreateObject message to server
	{
		MessageUtils::initPacket(scratch_packet, Protocol::CreateObject);
		new_world_object->writeToNetworkStream(scratch_packet);

		enqueueMessageToSend(*gui_client.client_thread, scratch_packet);
	}



	showInfoNotification("Decal Object created.");

	// Deselect any currently selected objects
	gui_client.deselectAllObjects();
}


void MainWindow::on_actionAdd_Voxels_triggered()
{
	// Offset down by 0.25 to allow for centering with voxel width of 0.5.
	const Vec3d ob_pos = gui_client.cam_controller.getFirstPersonPosition() + gui_client.cam_controller.getForwardsVec() * 2.0f - Vec3d(0.25, 0.25, 0.25);

	// Check permissions
	bool ob_pos_in_parcel;
	const bool have_creation_perms = gui_client.haveParcelObjectCreatePermissions(ob_pos, ob_pos_in_parcel);
	if(!have_creation_perms)
	{
		if(ob_pos_in_parcel)
			showErrorNotification("You do not have write permissions, and are not an admin for this parcel.");
		else
			showErrorNotification("You can only create objects in a parcel that you have write permissions for.");
		return;
	}

	
	WorldObjectRef new_world_object = new WorldObject();
	new_world_object->uid = UID(gui_client.nextCreateObjectToken()); // UID will be set by the server. Send a random token which we will receive back in a CreateObjectResponse msg, allowing us to select the object.
	new_world_object->object_type = WorldObject::ObjectType_VoxelGroup;
	new_world_object->materials.resize(1);
	new_world_object->materials[0] = new WorldMaterial();
	new_world_object->pos = ob_pos;
	new_world_object->axis = Vec3f(0, 0, 1);
	new_world_object->angle = 0;
	new_world_object->scale = Vec3f(0.5f); // This will be the initial width of the voxels
	new_world_object->getDecompressedVoxels().push_back(Voxel(Vec3<int>(0, 0, 0), 0)); // Start with a single voxel.
	new_world_object->compressVoxels();
	new_world_object->setAABBOS(new_world_object->getDecompressedVoxelGroup().getAABB());

	// Send CreateObject message to server
	{
		MessageUtils::initPacket(scratch_packet, Protocol::CreateObject);
		new_world_object->writeToNetworkStream(scratch_packet);

		enqueueMessageToSend(*gui_client.client_thread, scratch_packet);
	}

	showInfoNotification("Voxel Object created.");

	// Deselect any currently selected objects
	gui_client.deselectAllObjects();
}


void MainWindow::on_actionCopy_Object_triggered()
{
	if(gui_client.selected_obs.nonEmpty())
	{
		QClipboard* clipboard = QGuiApplication::clipboard();
		QMimeData* mime_data = new QMimeData();

		// x-substrata-objects-binary format: uint32 version, uint32 num objects, then each object written with WorldObject::writeToStream().
		BufferOutStream temp_buf;
		temp_buf.writeUInt32(1); // version
		temp_buf.writeUInt32((uint32)gui_client.selected_obs.size());
		for(auto it = gui_client.selected_obs.begin(); it != gui_client.selected_obs.end(); ++it)
			(*it)->writeToStream(temp_buf);

		mime_data->setData(/*mime-type:*/"x-substrata-objects-binary", QByteArray((const char*)temp_buf.buf.data(), (int)temp_buf.buf.size()));

		clipboard->setMimeData(mime_data);
	}
}


void MainWindow::dragEnterEvent(QDragEnterEvent* event)
{
	if(event->mimeData()->hasImage() || event->mimeData()->hasUrls())
		event->acceptProposedAction();
}


void MainWindow::dropEvent(QDropEvent* event)
{
	handlePasteOrDropMimeData(event->mimeData());
}


void MainWindow::handlePasteOrDropMimeData(const QMimeData* mime_data)
{
	try
	{
		// const QStringList formats = mime_data->formats();
		// for(auto it = formats.begin(); it != formats.end(); ++it)
		// 	conPrint("Format: " + it->toStdString());

		if(mime_data)
		{
			if(mime_data->hasUrls())
			{
				const QList<QUrl> urls = mime_data->urls();

				std::string image_path_to_load;
				std::string model_path_to_load;
				for(auto it = urls.begin(); it != urls.end(); ++it)
				{
					const std::string url = it->toString().toStdString();
					if(hasPrefix(url, "file:///"))
					{
						const std::string path = eatPrefix(url, "file:///");

						if(FileUtils::fileExists(path))
						{
							if(ImageDecoding::hasSupportedImageExtension(path))
								image_path_to_load = path;

							if(ModelLoading::hasSupportedModelExtension(path))
								model_path_to_load = path;
						}
					}
				}

				if(!image_path_to_load.empty())
					gui_client.createImageObject(image_path_to_load);

				if(!model_path_to_load.empty())
					gui_client.createModelObject(model_path_to_load);

				if(image_path_to_load.empty() && model_path_to_load.empty())
					throw glare::Exception("Pasted files / URLs did not contain a supported image or model format.");
			}
			else if(mime_data->hasFormat("x-substrata-objects-binary")) // Binary encoded substrata objects, from a user copying substrata objects.
			{
				const QByteArray ob_data = mime_data->data("x-substrata-objects-binary");

				// Copy QByteArray to BufferInStream
				BufferInStream in_stream_buf;
				in_stream_buf.buf.resize(ob_data.size());
				if(ob_data.size() > 0)
					std::memcpy(in_stream_buf.buf.data(), ob_data.data(), ob_data.size());

				try
				{
					// Deserialise objects
					const uint32 version = in_stream_buf.readUInt32();
					if(version != 1)
						throw glare::Exception("Unsupported pasted objects version " + toString(version) + ".");

					const uint32 num_obs = in_stream_buf.readUInt32();
					const uint32 MAX_NUM_PASTED_OBS = 10000;
					if(num_obs > MAX_NUM_PASTED_OBS)
						throw glare::Exception("Too many objects to paste (" + toString(num_obs) + ", max " + toString(MAX_NUM_PASTED_OBS) + ").");

					std::vector<WorldObjectRef> pasted_obs;
					for(uint32 i=0; i<num_obs; ++i)
					{
						WorldObjectRef pasted_ob = new WorldObject();
						readWorldObjectFromStream(in_stream_buf, *pasted_ob);
						pasted_obs.push_back(pasted_ob);
					}

					if(pasted_obs.empty())
						return;

					// Choose a translation for the pasted objects.  All objects are moved by the same translation, so they keep their arrangement.
					Vec3d centre(0.0);
					js::AABBox group_aabb_ws = js::AABBox::emptyAABBox();
					for(size_t i=0; i<pasted_obs.size(); ++i)
					{
						centre += pasted_obs[i]->pos;
						group_aabb_ws.enlargeToHoldAABBox(pasted_obs[i]->getAABBWS());
					}
					centre /= (double)pasted_obs.size();

					Vec3d translation(0.0);
					if(centre.getDist(gui_client.cam_controller.getFirstPersonPosition()) > 50.0) // If the source objects are far from the camera:
					{
						// Position pasted objects in front of the camera.
						const float group_w = group_aabb_ws.longestLength();
						translation = gui_client.cam_controller.getFirstPersonPosition() + gui_client.cam_controller.getForwardsVec() * myMax(2.f, group_w * 2.0f) - centre;
					}
					else
					{
						// If the camera is near the source objects, position pasted objects besides the source objects.
						// Translate along an axis depending on the camera viewpoint.
						Vec3d use_offset_vec;
						if(std::fabs(gui_client.cam_controller.getRightVec().x) > std::fabs(gui_client.cam_controller.getRightVec().y))
							use_offset_vec = (gui_client.cam_controller.getRightVec().x > 0) ? Vec3d(1,0,0) : Vec3d(-1,0,0);
						else
							use_offset_vec = (gui_client.cam_controller.getRightVec().y > 0) ? Vec3d(0,1,0) : Vec3d(0,-1,0);

						// We don't want to paste directly in the same place as another object (for example a previously pasted object), otherwise users can create duplicate objects by mistake and lose them.
						// So check if there is already an object at any of the new positions, and choose another translation if so.
						for(int i=0; i<100; ++i)
						{
							const Vec3d tentative_translation = use_offset_vec * (i + 1) * 0.5f;
							bool clash = false;
							for(size_t z=0; z<pasted_obs.size(); ++z)
								if(gui_client.isObjectWithPosition(pasted_obs[z]->pos + tentative_translation))
								{
									clash = true;
									break;
								}

							if(!clash)
							{
								translation = tentative_translation;
								break;
							}
						}
					}

					for(size_t i=0; i<pasted_obs.size(); ++i)
					{
						pasted_obs[i]->pos += translation;
						pasted_obs[i]->transformChanged();
					}

					// Check permissions for all objects before creating any of them.
					for(size_t i=0; i<pasted_obs.size(); ++i)
					{
						bool ob_pos_in_parcel;
						const bool have_creation_perms = gui_client.haveParcelObjectCreatePermissions(pasted_obs[i]->pos, ob_pos_in_parcel);
						if(!have_creation_perms)
						{
							if(ob_pos_in_parcel)
								showErrorNotification("You do not have write permissions, and are not an admin for this parcel.");
							else
								showErrorNotification("You can only create objects in a parcel that you have write permissions for.");
							return;
						}
					}

					// Create the objects, by sending CreateObject messages to the server.  They are selected when they are created.
					gui_client.createObjectsAndSelectThem(pasted_obs);

					showInfoNotification((pasted_obs.size() == 1) ? "Object pasted." : (toString(pasted_obs.size()) + " objects pasted."));
				}
				catch(glare::Exception& e)
				{
					conPrint("Error while reading objects from clipboard: " + e.what());
				}
			}
			else if(mime_data->hasImage()) // Image data (for example from snip screen)
			{
				QImage image = qvariant_cast<QImage>(mime_data->imageData());

				const std::string temp_path = PlatformUtils::getTempDirPath() + "/temp.jpg";
				const bool res = image.save(QtUtils::toQString(temp_path), "JPG", 95);
				if(!res)
					throw glare::Exception("Failed to save image to disk.");

				gui_client.createImageObjectForWidthAndHeight(temp_path, image.width(), image.height(), /*has alpha=*/false);
			}
		}
	}
	catch(glare::Exception& e)
	{
		// Show error
		print(e.what());
		QErrorMessage m;
		m.showMessage(QtUtils::toQString(e.what()));
		m.exec();
	}
}


void MainWindow::on_actionPaste_Object_triggered()
{
	QClipboard* clipboard = QGuiApplication::clipboard();
	const QMimeData* mime_data = clipboard->mimeData();

	handlePasteOrDropMimeData(mime_data);
}


void MainWindow::glWidgetCutShortcutTriggered()
{
	if(gui_client.gl_ui->getKeyboardFocusWidget().nonNull())
	{
		std::string new_clipboard_content;
		gui_client.gl_ui->handleCutEvent(new_clipboard_content);

		QMimeData* mime_data = new QMimeData();
		mime_data->setText(QtUtils::toQString(new_clipboard_content));

		QGuiApplication::clipboard()->setMimeData(mime_data);
	}
}


void MainWindow::glWidgetCopyShortcutTriggered()
{
	if(gui_client.gl_ui->getKeyboardFocusWidget().nonNull())
	{
		std::string new_clipboard_content;
		gui_client.gl_ui->handleCopyEvent(new_clipboard_content);

		QMimeData* mime_data = new QMimeData();
		mime_data->setText(QtUtils::toQString(new_clipboard_content));

		QGuiApplication::clipboard()->setMimeData(mime_data);
	}
	else
	{
		on_actionCopy_Object_triggered();
	}
}


void MainWindow::glWidgetPasteShortcutTriggered()
{
	if(gui_client.gl_ui->getKeyboardFocusWidget().nonNull())
	{
		QClipboard* clipboard = QGuiApplication::clipboard();
		const QMimeData* mime_data = clipboard->mimeData();

		if(mime_data->hasText())
		{
			TextInputEvent text_input_event;
			text_input_event.text = QtUtils::toStdString(mime_data->text());
			gui_client.handleTextInputEvent(text_input_event);
		}
		return;
	}
	else
		on_actionPaste_Object_triggered();
}


void MainWindow::on_actionCloneObject_triggered()
{
	if(gui_client.selected_obs.nonEmpty())
	{
		// Position cloned objects besides the source objects.  All clones are offset by the same vector, so they keep their arrangement.
		// Translate along an axis depending on the camera viewpoint.
		Vec3d use_offset_vec;
		if(std::fabs(gui_client.cam_controller.getRightVec().x) > std::fabs(gui_client.cam_controller.getRightVec().y))
			use_offset_vec = (gui_client.cam_controller.getRightVec().x > 0) ? Vec3d(1,0,0) : Vec3d(-1,0,0);
		else
			use_offset_vec = (gui_client.cam_controller.getRightVec().y > 0) ? Vec3d(0,1,0) : Vec3d(0,-1,0);

		// Check permissions for all clones before creating any of them.
		for(auto it = gui_client.selected_obs.begin(); it != gui_client.selected_obs.end(); ++it)
		{
			bool ob_pos_in_parcel;
			const bool have_creation_perms = gui_client.haveParcelObjectCreatePermissions((*it)->pos + use_offset_vec, ob_pos_in_parcel);
			if(!have_creation_perms)
			{
				if(ob_pos_in_parcel)
					showErrorNotification("You do not have write permissions, and are not an admin for this parcel.");
				else
					showErrorNotification("You can only create objects in a parcel that you have write permissions for.");
				return;
			}
		}

		std::vector<WorldObjectRef> new_obs;
		for(auto it = gui_client.selected_obs.begin(); it != gui_client.selected_obs.end(); ++it)
		{
			const WorldObject* source_ob = it->ptr();

			WorldObjectRef new_world_object = new WorldObject();
			new_world_object->object_type = source_ob->object_type;
			new_world_object->model_url = source_ob->model_url;
			new_world_object->script = source_ob->script;
			new_world_object->materials = source_ob->materials; // TODO: clone?
			new_world_object->content = source_ob->content;
			new_world_object->target_url = source_ob->target_url;
			new_world_object->pos = source_ob->pos + use_offset_vec;
			new_world_object->axis = source_ob->axis;
			new_world_object->angle = source_ob->angle;
			new_world_object->scale = source_ob->scale;
			new_world_object->flags = source_ob->flags;// | WorldObject::LIGHTMAP_NEEDS_COMPUTING_FLAG; // Lightmaps need to be built for it.
			new_world_object->getDecompressedVoxels() = source_ob->getDecompressedVoxels();
			new_world_object->getCompressedVoxels() = source_ob->getCompressedVoxels();
			new_world_object->audio_source_url = source_ob->audio_source_url;
			new_world_object->audio_volume = source_ob->audio_volume;
			new_world_object->setAABBOS(source_ob->getAABBOS());

			new_world_object->max_model_lod_level = source_ob->max_model_lod_level;
			new_world_object->mass = source_ob->mass;
			new_world_object->friction = source_ob->friction;
			new_world_object->restitution = source_ob->restitution;

			new_obs.push_back(new_world_object);
		}

		// Create the clones, by sending CreateObject messages to the server.  They are selected when they are created.
		gui_client.createObjectsAndSelectThem(new_obs);

		showInfoNotification((new_obs.size() == 1) ? "Object cloned." : (toString(new_obs.size()) + " objects cloned."));
	}
	else
	{
		QMessageBox msgBox;
		msgBox.setText("Please select an object before cloning.");
		msgBox.exec();
	}
}


void MainWindow::on_actionDeleteObject_triggered()
{
	gui_client.deleteSelectedObjects();
}


void MainWindow::on_actionReset_Layout_triggered()
{
	ui->editorDockWidget->setFloating(false);
	this->addDockWidget(Qt::LeftDockWidgetArea, ui->editorDockWidget);
	ui->editorDockWidget->show();

	ui->chatDockWidget->setFloating(false);
	this->addDockWidget(Qt::RightDockWidgetArea, ui->chatDockWidget, Qt::Vertical);
	ui->chatDockWidget->show();

	ui->materialBrowserDockWidget->setFloating(false);
	this->addDockWidget(Qt::TopDockWidgetArea, ui->materialBrowserDockWidget, Qt::Horizontal);
	ui->materialBrowserDockWidget->show();

#if INDIGO_SUPPORT
	ui->indigoViewDockWidget->setFloating(false);
	this->addDockWidget(Qt::RightDockWidgetArea, ui->indigoViewDockWidget, Qt::Vertical);
	ui->indigoViewDockWidget->show();
#endif

	ui->helpInfoDockWidget->setFloating(true);
	ui->helpInfoDockWidget->show();
	// Position near bottom right corner of glWidget.
	ui->helpInfoDockWidget->setGeometry(QRect(ui->glWidget->mapToGlobal(ui->glWidget->geometry().bottomRight() + QPoint(-320, -120)), QSize(300, 100)));

	//this->addDockWidget(Qt::RightDockWidgetArea, ui->chatDockWidget, Qt::Vertical);
	//ui->chatDockWidget->show();

	ui->diagnosticsDockWidget->setFloating(false);
	this->addDockWidget(Qt::TopDockWidgetArea, ui->diagnosticsDockWidget, Qt::Horizontal);
	ui->diagnosticsDockWidget->show();


	// Enable tool bar
	ui->toolBar->setVisible(true);
}


void MainWindow::on_actionLogIn_triggered()
{
	if(gui_client.connection_state != GUIClient::ServerConnectionState_Connected)
	{
		QMessageBox msgBox;
		msgBox.setWindowTitle("Can't log in");
		msgBox.setText("You must be connected to a server to log in.");
		msgBox.exec();
		return;
	}

	LoginDialog dialog(settings, &credential_manager, gui_client.server_hostname);
	const int res = dialog.exec();
	if(res == QDialog::Accepted)
	{
		const std::string username = QtUtils::toStdString(dialog.usernameLineEdit->text());
		const std::string password = QtUtils::toStdString(dialog.passwordLineEdit->text());

		//conPrint("username: " + username);
		//conPrint("password: " + password);
		//this->last_login_username = username;

		// Make LogInMessage packet and enqueue to send
		MessageUtils::initPacket(scratch_packet, Protocol::LogInMessage);
		scratch_packet.writeStringLengthFirst(username);
		scratch_packet.writeStringLengthFirst(password);

		enqueueMessageToSend(*gui_client.client_thread, scratch_packet);
	}
}


void MainWindow::on_actionLogOut_triggered()
{
	// Make message packet and enqueue to send
	MessageUtils::initPacket(scratch_packet, Protocol::LogOutMessage);
	enqueueMessageToSend(*gui_client.client_thread, scratch_packet);

	settings->setValue("LoginDialog/auto_login", false); // Don't log in automatically next start.
}


void MainWindow::on_actionSignUp_triggered()
{
	if(gui_client.connection_state != GUIClient::ServerConnectionState_Connected)
	{
		QMessageBox msgBox;
		msgBox.setWindowTitle("Can't sign up");
		msgBox.setText("You must be connected to a server to sign up.");
		msgBox.exec();
		return;
	}

	SignUpDialog dialog(settings, &credential_manager, gui_client.server_hostname);
	const int res = dialog.exec();
	if(res == QDialog::Accepted)
	{
		const std::string username = QtUtils::toStdString(dialog.usernameLineEdit->text());
		const std::string email    = QtUtils::toStdString(dialog.emailLineEdit->text());
		const std::string password = QtUtils::toStdString(dialog.passwordLineEdit->text());

		conPrint("username: " + username);
		conPrint("email:    " + email);
		conPrint("password: " + password);
		//this->last_login_username = username;

		// Make message packet and enqueue to send
		MessageUtils::initPacket(scratch_packet, Protocol::SignUpMessage);
		scratch_packet.writeStringLengthFirst(username);
		scratch_packet.writeStringLengthFirst(email);
		scratch_packet.writeStringLengthFirst(password);

		enqueueMessageToSend(*gui_client.client_thread, scratch_packet);
	}
}


void MainWindow::on_actionShow_Parcels_triggered()
{
	if(ui->actionShow_Parcels->isChecked())
	{
		gui_client.addParcelObjects();
	}
	else // Else if show parcels is now unchecked:
	{
		gui_client.removeParcelObjects();
	}

	settings->setValue("mainwindow/showParcels", QVariant(ui->actionShow_Parcels->isChecked()));
}


void MainWindow::on_actionFly_Mode_triggered()
{
	gui_client.setFlyModeEnabled(ui->actionFly_Mode->isChecked());

	settings->setValue("mainwindow/flyMode", QVariant(ui->actionFly_Mode->isChecked()));
}


void MainWindow::on_actionThird_Person_Camera_triggered()
{
	settings->setValue("mainwindow/thirdPersonCamera", QVariant(ui->actionThird_Person_Camera->isChecked()));

	gui_client.thirdPersonCameraToggled(ui->actionThird_Person_Camera->isChecked());
}


void MainWindow::on_actionGoToMainWorld_triggered()
{
	URLParseResults parse_results;
	parse_results.hostname = gui_client.server_hostname;

	gui_client.connectToServer(parse_results);
}


void MainWindow::on_actionGoToPersonalWorld_triggered()
{
	if(gui_client.logged_in_user_name != "")
	{
		URLParseResults parse_results;
		parse_results.hostname = gui_client.server_hostname;
		parse_results.worldname = gui_client.logged_in_user_name;

		gui_client.connectToServer(parse_results);
	}
	else
	{
		QMessageBox msgBox;
		msgBox.setWindowTitle("Not logged in");
		msgBox.setText("You are not logged in, so we don't know your personal world name.  Please log in first.");
		msgBox.exec();
	}
}


void MainWindow::on_actionGo_to_CryptoVoxels_World_triggered()
{
	URLParseResults parse_results;
	parse_results.hostname = gui_client.server_hostname;
	parse_results.worldname = "cryptovoxels";

	gui_client.connectToServer(parse_results);
}


void MainWindow::on_actionGo_to_Parcel_triggered()
{
	GoToParcelDialog d(this->settings);
	const int code = d.exec();
	if(code == QDialog::Accepted)
	{
		try
		{
			const int parcel_num = stringToInt(QtUtils::toStdString(d.parcelNumberLineEdit->text()));

			bool found = true;
			{
				Lock lock(gui_client.world_state->mutex);

				auto res = gui_client.world_state->parcels.find(ParcelID(parcel_num));
				if(res != gui_client.world_state->parcels.end())
				{
					const Parcel* parcel = res->second.ptr();

					gui_client.cam_controller.setFirstAndThirdPersonPositions(parcel->getVisitPosition());
					gui_client.player_physics.setEyePosition(parcel->getVisitPosition());
				}
				else
					found = false;
			}

			if(!found)
			{
				QMessageBox msgBox;
				msgBox.setWindowTitle("Invalid parcel number");
				msgBox.setText("There is no parcel with that number.");
				msgBox.exec();
			}
		}
		catch(glare::Exception&)
		{
			QMessageBox msgBox;
			msgBox.setWindowTitle("Invalid parcel number");
			msgBox.setText("Please enter just a number.");
			msgBox.exec();
		}
	}
}


void MainWindow::on_actionGo_to_Position_triggered()
{
	GoToPositionDialog d(this->settings, gui_client.cam_controller.getFirstPersonPosition());
	const int code = d.exec();
	if(code == QDialog::Accepted)
	{
		const Vec3d pos(
			d.XDoubleSpinBox->value(),
			d.YDoubleSpinBox->value(),
			d.ZDoubleSpinBox->value()
		);
			
		gui_client.cam_controller.setFirstAndThirdPersonPositions(pos);
		gui_client.player_physics.setEyePosition(pos);
	}
}


void MainWindow::on_actionSet_Start_Location_triggered()
{
	settings->setValue(MainOptionsDialog::startLocationURLKey(), QtUtils::toQString(this->url_widget->getURL()));
}


void MainWindow::on_actionGo_To_Start_Location_triggered()
{
	const std::string start_URL = QtUtils::toStdString(settings->value(MainOptionsDialog::startLocationURLKey()).toString());

	if(start_URL.empty())
	{
		QMessageBox msgBox;
		msgBox.setWindowTitle("Invalid start location URL");
		msgBox.setText("You need to set a start location first with the 'Go > Set current location as start location' menu command.");
		msgBox.exec();
	}
	else
		visitSubURL(start_URL);
}


void MainWindow::on_actionFind_Object_triggered()
{
	FindObjectDialog d(this->settings);
	const int code = d.exec();
	if(code == QDialog::Accepted)
	{
		try
		{
			const int ob_id = stringToInt(QtUtils::toStdString(d.objectIDLineEdit->text()));

			bool found = true;
			{
				Lock lock(gui_client.world_state->mutex);

				auto res = gui_client.world_state->objects.find(UID(ob_id));
				if(res != gui_client.world_state->objects.end())
				{
					WorldObject* ob = res.getValue().ptr();

					gui_client.selectObject(ob, /*selected_mat_index=*/0); // Makes ob the only selected object.
				}
				else
					found = false;
			}

			if(!found)
			{
				QMessageBox msgBox;
				msgBox.setWindowTitle("Invalid object id");
				msgBox.setText("There is no object with that id.");
				msgBox.exec();
			}
		}
		catch(glare::Exception&)
		{
			QMessageBox msgBox;
			msgBox.setWindowTitle("Invalid object id");
			msgBox.setText("Please enter just a number.");
			msgBox.exec();
		}
	}
}


void MainWindow::on_actionList_Objects_Nearby_triggered()
{
	ListObjectsNearbyDialog d(this->settings, gui_client.world_state.ptr(), gui_client.cam_controller.getPosition());
	const int code = d.exec();
	if(code == QDialog::Accepted)
	{
		const UID ob_id = d.getSelectedUID();
		if(ob_id.valid())
		{
			bool found = true;
			{
				Lock lock(gui_client.world_state->mutex);
				auto res = gui_client.world_state->objects.find(UID(ob_id));
				if(res != gui_client.world_state->objects.end())
				{
					WorldObject* ob = res.getValue().ptr();

					gui_client.selectObject(ob, /*selected_mat_index=*/0); // Makes ob the only selected object.
				}
				else
					found = false;
			}

			if(!found)
			{
				QMessageBox msgBox;
				msgBox.setWindowTitle("Invalid object id");
				msgBox.setText("There is no object with that id.");
				msgBox.exec();
			}
		}
	}
}


void MainWindow::on_actionExport_view_to_Indigo_triggered()
{
	ui->indigoView->saveSceneToDisk();
}


void MainWindow::on_actionTake_Screenshot_triggered()
{
	opengl_engine->getCurrentScene()->draw_overlay_objects = false; // Hide UI

	ui->glWidget->makeCurrent();
	ImageMapUInt8Ref map = opengl_engine->drawToBufferAndReturnImageMap();
	if(map->hasAlphaChannel())
		map = map->extract3ChannelImage();

	const std::string path = this->appdata_path + "/screenshots/screenshot_" + toString((uint64)Clock::getSecsSince1970()) + ".png";
	try
	{
		FileUtils::createDirIfDoesNotExist(FileUtils::getDirectory(path));

		PNGDecoder::write(*map, path);
	
		showInfoNotification("Saved screenshot to " + path);

		settings_store->setStringValue("photo/last_saved_photo_path", path);
	}
	catch(glare::Exception& e)
	{
		QMessageBox msgBox;
		msgBox.setWindowTitle("Error");
		msgBox.setText(QtUtils::toQString("Saving screenshot to '" + path + "' failed: " + e.what()));
		msgBox.exec();
	}

	opengl_engine->getCurrentScene()->draw_overlay_objects = true; // Unhide UI.
}


ImageMapUInt8Ref MainWindow::renderCurrentViewToImageMap(int viewport_w, int viewport_h, float horizontal_fov, bool show_ui)
{
	ui->glWidget->makeCurrent();

	OpenGLScene* scene = opengl_engine->getCurrentScene();

	// Save the state we modify below, so a subsequent live frame is unaffected.
	const int   saved_viewport_w    = scene->viewport_w;
	const int   saved_viewport_h    = scene->viewport_h;
	const bool  saved_draw_overlays = scene->draw_overlay_objects;

	// The UI is laid out for the window's viewport size, so when drawing it, render at that size.
	if(show_ui)
	{
		viewport_w = saved_viewport_w;
		viewport_h = saved_viewport_h;
	}

	ImageMapUInt8Ref map;
	try
	{
		// Set the camera transform from the current camera controller, the same way GlWidget::paintGL does.
		Matrix4f world_to_camera;
		gui_client.cam_controller.getWorldToCameraMatrix(world_to_camera);

		// The sensor width is horizontal, so a horizontal field of view fov needs tan(fov/2) = (sensor_width/2) / lens_sensor_dist.
		const float sensor_width     = GlWidget::defaultSensorWidth();
		const float lens_sensor_dist = (horizontal_fov > 0) ? (sensor_width * 0.5f / std::tan(horizontal_fov * 0.5f)) : (float)gui_client.cam_controller.getEffectiveLensSensorDist();
		const float render_aspect    = (float)viewport_w / (float)viewport_h;

		scene->draw_overlay_objects = show_ui; // Draw the player's UI overlays into the render only if requested.

		opengl_engine->setViewportDims(viewport_w, viewport_h);
		opengl_engine->setPerspectiveCameraTransform(world_to_camera, sensor_width, lens_sensor_dist, render_aspect, /*lens_shift_up=*/0.f, /*lens_shift_right=*/0.f);

		opengl_engine->waitForAllBuildingProgramsToBuild();

		map = opengl_engine->drawToBufferAndReturnImageMap();
		if(map->hasAlphaChannel())
			map = map->extract3ChannelImage();
	}
	catch(...)
	{
		scene->draw_overlay_objects = saved_draw_overlays;
		opengl_engine->setViewportDims(saved_viewport_w, saved_viewport_h);
		throw;
	}

	scene->draw_overlay_objects = saved_draw_overlays;
	opengl_engine->setViewportDims(saved_viewport_w, saved_viewport_h);

	return map;
}


void MainWindow::enqueueMCPRenderRequest(const MCPRenderRequestRef& req)
{
	Lock lock(mcp_render_queue_mutex);
	mcp_render_queue.push_back(req);
}


void MainWindow::processMCPRenderRequests()
{
	// How long to wait after the scene first finishes loading before capturing, to let shadow maps etc. settle.
	const double SHADOW_SETTLE_S = 1.0;
	// Minimum time to wait after positioning the camera, to allow the initial object-query response to arrive (matches the
	// screenshot code's hack).
	const double MIN_WAIT_S = 4.0;
	// Overall safety timeout: render anyway after this long even if loading hasn't settled (e.g. a resource is unavailable).
	const double TIMEOUT_S = 30.0;

	// Pick up the next request if none is active.
	if(!mcp_active_render_request)
	{
		Lock lock(mcp_render_queue_mutex);
		if(mcp_render_queue.empty())
			return;
		mcp_active_render_request = mcp_render_queue.front();
		mcp_render_queue.pop_front();
	}

	MCPRenderRequest* req = mcp_active_render_request.ptr();

	// On the first tick for this request, move the streaming camera to the target position.  Objects stream in based on the
	// camera position, so this must happen before we wait for loading to settle.
	if(!req->started)
	{
		// Render from first person, so the camera is at cam_pos and our avatar isn't drawn in front of what the caller wants to see.
		// Left in first person afterwards.
		if(gui_client.cam_controller.thirdPersonEnabled())
			enableFirstPersonCamera();

		gui_client.cam_controller.setAngles(req->cam_angles);
		gui_client.cam_controller.setFirstAndThirdPersonPositions(req->cam_pos);
		gui_client.player_physics.setEyePosition(req->cam_pos);
		gui_client.player_physics.setFlyModeEnabled(true); // Don't fall to the ground while we wait.

		req->started = true;
		req->became_loaded = false;
		req->total_timer.reset();
		return; // Let streaming happen over subsequent frames.
	}

	// Wait for the scene to finish loading for this camera position, including the models of objects that build scripts made, which may be
	// waiting for the server to generate a mesh, which isSceneFullyLoaded() doesn't count.
	const bool loaded = gui_client.isSceneFullyLoaded() && (gui_client.numBuiltObjectsInProximityWithoutModel() == 0);
	if(loaded && !req->became_loaded)
	{
		req->became_loaded = true;
		req->settle_timer.reset();
	}
	else if(!loaded)
		req->became_loaded = false; // Regressed - more streaming was triggered; wait again.

	const bool ready =
		(req->became_loaded && (req->settle_timer.elapsed() >= SHADOW_SETTLE_S) && (req->total_timer.elapsed() >= MIN_WAIT_S)) ||
		(req->total_timer.elapsed() >= TIMEOUT_S);

	if(!ready)
		return; // Keep waiting; we'll be called again next frame.

	// The scene is ready (or we timed out): render and hand the result back to the waiting thread.
	ImageMapUInt8Ref image;
	std::string error_msg;
	try
	{
		image = renderCurrentViewToImageMap(req->width, req->height, req->horizontal_fov, req->show_ui);
	}
	catch(glare::Exception& e)
	{
		error_msg = e.what();
	}

	{
		Lock lock(req->mutex);
		req->result_image = image;
		req->success = error_msg.empty();
		req->error_msg = error_msg;
		req->done = true;
		req->condition.notifyAll();
	}

	mcp_active_render_request = NULL; // Done; ready for the next request.
}


void MainWindow::startMCPClientServerIfEnabled()
{
	if(!settings->value(MainOptionsDialog::MCPEnabledKey(), /*default=*/false).toBool())
		return;

	// Only run the local MCP endpoint while connected to a server, so MCP calls are always forwarded to the correct server.
	if(gui_client.connection_state != GUIClient::ServerConnectionState_Connected)
		return;

	const int port                = settings->value(MainOptionsDialog::MCPPortKey(), /*default=*/MainOptionsDialog::defaultMCPPort()).toInt();

	const std::string username = credential_manager.getUsernameForDomain         (gui_client.server_hostname);
	const std::string password = credential_manager.getDecryptedPasswordForDomain(gui_client.server_hostname);

	if(username.empty() || password.empty())
	{
		showErrorNotification("MCP server is enabled but there is no saved login for server '" + gui_client.server_hostname + "'; not starting the local MCP endpoint.  Log in with 'remember me' enabled first.");
		return;
	}

	try
	{
		Reference<MCPClientSharedRequestHandler> shared_handler = new MCPClientSharedRequestHandler(this, username, password);
		mcp_web_thread_manager.addThread(new web::WebListenerThread(port, shared_handler.getPointer(), /*tls_configuration=*/NULL));

		conPrint("Started local MCP endpoint on port " + toString(port) + ", forwarding non-render calls to the connected server.");
		showInfoNotification("Started local MCP endpoint on port " + toString(port) + ".");
	}
	catch(glare::Exception& e)
	{
		showErrorNotification("Failed to start local MCP endpoint: " + e.what());
	}
}


void MainWindow::cancelMCPRenderRequests()
{
	std::deque<MCPRenderRequestRef> reqs;
	{
		Lock lock(mcp_render_queue_mutex);
		reqs.swap(mcp_render_queue);
	}
	if(mcp_active_render_request)
	{
		reqs.push_back(mcp_active_render_request);
		mcp_active_render_request = NULL;
	}

	for(size_t i=0; i<reqs.size(); ++i)
	{
		MCPRenderRequest* req = reqs[i].ptr();
		Lock lock(req->mutex);
		req->success = false;
		req->error_msg = "Render request was cancelled.";
		req->done = true;
		req->condition.notifyAll();
	}
}


void MainWindow::stopMCPClientServer()
{
	// Fail any outstanding render requests first: an MCP worker thread blocked in handleRenderView() waiting on a render request
	// can't be joined until the request completes, and the GUI thread can't service render requests while blocked in killThreadsBlocking() below.
	cancelMCPRenderRequests();

	mcp_web_thread_manager.killThreadsBlocking();
}


void MainWindow::clientConnectedToServer()
{
	stopMCPClientServer(); // In case it was already running (e.g. when reconnecting to a different server).
	startMCPClientServerIfEnabled();
}


void MainWindow::clientDisconnectingFromServer()
{
	stopMCPClientServer();

	// An import sends to gui_client's connection and reads its world state, both of which are about to be cleared or replaced.
	voxels_parcel_import_thread_manager.killThreadsBlocking();

	// Close script editor windows without applying their edits, as their objects are about to be cleared.
	// Iterate over a copy, as closing a window removes it from script_editors.
	const std::map<UID, ScriptEditorWindow*> editors = script_editors;
	for(auto it = editors.begin(); it != editors.end(); ++it)
		it->second->closeWithoutApplying();
}


void MainWindow::on_actionShow_Screenshot_Folder_triggered()
{
	try
	{
		const std::string path = this->appdata_path + "/screenshots/";

		PlatformUtils::openFileBrowserWindowAtLocation(path);
	}
	catch(glare::Exception& e)
	{
		QMessageBox msgBox;
		msgBox.setWindowTitle("Error");
		msgBox.setText(QtUtils::toQString(e.what()));
		msgBox.exec();
	}
}


void MainWindow::on_actionAbout_Substrata_triggered()
{
	AboutDialog d(this, appdata_path);
	d.exec();
}


void MainWindow::on_actionOptions_triggered()
{
	const std::string prev_audio_input_dev_name = QtUtils::toStdString(settings->value(MainOptionsDialog::inputDeviceNameKey(), "Default").toString());
	const bool prev_dark_mode = settings->value(MainOptionsDialog::darkModeKey(), /*default val=*/systemPrefersDarkTheme()).toBool();

	const bool prev_mcp_enabled          = settings->value(MainOptionsDialog::MCPEnabledKey(), /*default val=*/false).toBool();
	const int prev_mcp_port              = settings->value(MainOptionsDialog::MCPPortKey(), /*default val=*/MainOptionsDialog::defaultMCPPort()).toInt();

	MainOptionsDialog d(this->settings, gui_client.onlyLoadMostImportantObjectsDefaultValue());
	const int code = d.exec();
	if(code == QDialog::Accepted)
	{
		const float dist = (float)settings->value(MainOptionsDialog::objectLoadDistanceKey(), /*default val=*/(double)GUIClient::defaultObjectLoadDistance(/*low_memory_mode=*/false)).toDouble();
		gui_client.setObjectLoadDistance(dist);

		gui_client.setOnlyLoadMostImportantObs(settings->value(MainOptionsDialog::onlyLoadMostImportantObsKey(), /*default val=*/gui_client.onlyLoadMostImportantObjectsDefaultValue()).toBool());

		if(!gui_client.photo_mode_ui) // Photo mode controls the focal length while it is enabled.  The FOV setting is applied when photo mode is exited.
			gui_client.applyFOVSetting();

		//ui->glWidget->opengl_engine->setMSAAEnabled(settings->value(MainOptionsDialog::MSAAKey(), /*default val=*/true).toBool());
		gui_client.opengl_engine->setSSAOEnabled(ui->glWidget->allow_SSAO && settings->value(MainOptionsDialog::SSAOKey(), /*default val=*/false).toBool());

		startMainTimer(); // Restart main timer, as the timer interval depends on max FPS, whiich may have changed.

		const bool new_dark_mode = settings->value(MainOptionsDialog::darkModeKey(), /*default val=*/systemPrefersDarkTheme()).toBool();
		if(new_dark_mode != prev_dark_mode)
			applyThemeFromSettings(*settings);

		// Restart the local MCP endpoint if any MCP settings changed.
		const bool mcp_settings_changed =
			(settings->value(MainOptionsDialog::MCPEnabledKey(), /*default val=*/false).toBool() != prev_mcp_enabled) ||
			(settings->value(MainOptionsDialog::MCPPortKey(), /*default val=*/MainOptionsDialog::defaultMCPPort()).toInt() != prev_mcp_port);
		if(mcp_settings_changed)
		{
			stopMCPClientServer();
			startMCPClientServerIfEnabled(); // Note: only starts the endpoint if we are currently connected to a server.
		}
	}

	gui_client.mic_read_thread_manager.enqueueMessage(new InputVolumeScaleChangedMessage(
		settings->value(MainOptionsDialog::inputScaleFactorNameKey(), /*default val=*/100).toInt() * 0.01f // input_vol_scale_factor (note: stored in percent in settings)
	));

	// Restart mic read thread if audio input device changed.
	if(QtUtils::toStdString(settings->value(MainOptionsDialog::inputDeviceNameKey(), "Default").toString()) != prev_audio_input_dev_name)
	{
		gui_client.mic_read_thread_manager.killThreadsBlocking();

		Reference<glare::MicReadThread> mic_read_thread = new glare::MicReadThread(&gui_client.msg_queue, gui_client.udp_socket, gui_client.client_avatar_uid, gui_client.server_hostname, gui_client.server_UDP_port,
			MainOptionsDialog::getInputDeviceName(settings),
			MainOptionsDialog::getInputScaleFactor(settings), // input_vol_scale_factor
			&gui_client.mic_read_status
		);
		gui_client.mic_read_thread_manager.addThread(mic_read_thread);
	}
}


void MainWindow::on_actionUndo_triggered()
{
	// While terrain mask painting, undo undoes paint strokes instead of object changes.
	if(gui_client.terrain_mask_painting_enabled)
	{
		gui_client.undoTerrainMaskStroke();
		return;
	}

	try
	{
		// Drop any picked-up objects first, which records the move as an edit.  Recording it after moving back in the undo buffer would discard the edits after the undo position.
		gui_client.dropSelectedObjects();

		std::vector<UndoRedoObjectAction> actions;
		if(gui_client.undo_buffer.getUndoActions(actions))
			gui_client.applyUndoOrRedoActions(actions);
		else
			showInfoNotification("Waiting for the server to create the objects - try again in a moment.");
	}
	catch(glare::Exception& e)
	{
		conPrint("ERROR: Exception while trying to undo change: " + e.what());
	}
}


void MainWindow::on_actionRedo_triggered()
{
	try
	{
		// Drop any picked-up objects first, which records the move as an edit.  Recording it after moving forward in the undo buffer would discard the edits after the undo position.
		gui_client.dropSelectedObjects();

		std::vector<UndoRedoObjectAction> actions;
		if(gui_client.undo_buffer.getRedoActions(actions))
			gui_client.applyUndoOrRedoActions(actions);
		else
			showInfoNotification("Waiting for the server to create the objects - try again in a moment.");
	}
	catch(glare::Exception& e)
	{
		conPrint("ERROR: Exception while trying to redo change: " + e.what());
	}
}


void MainWindow::on_actionShow_Log_triggered()
{
	this->log_window->show();
	this->log_window->raise();
}


void MainWindow::on_actionBake_Lightmaps_fast_for_all_objects_in_parcel_triggered()
{
	gui_client.bakeLightmapsForAllObjectsInParcel(WorldObject::LIGHTMAP_NEEDS_COMPUTING_FLAG);
}


void MainWindow::on_actionBake_lightmaps_high_quality_for_all_objects_in_parcel_triggered()
{
	gui_client.bakeLightmapsForAllObjectsInParcel(WorldObject::HIGH_QUAL_LIGHTMAP_NEEDS_COMPUTING_FLAG);
}


void MainWindow::on_actionRemove_lightmaps_for_all_objects_in_parcel_triggered()
{
	gui_client.removeLightmapsForAllObjectsInParcel();
}


void MainWindow::on_actionSummon_Bike_triggered()
{
	try
	{
		gui_client.summonBike();
	}
	catch(glare::Exception& e)
	{
		showErrorNotification(e.what());

		QMessageBox msgBox;
		msgBox.setText(QtUtils::toQString(e.what()));
		msgBox.exec();
	}
}


void MainWindow::on_actionSummon_Hovercar_triggered()
{
	try
	{
		gui_client.summonHovercar();
	}
	catch(glare::Exception& e)
	{
		showErrorNotification(e.what());

		QMessageBox msgBox;
		msgBox.setText(QtUtils::toQString(e.what()));
		msgBox.exec();
	}
}


void MainWindow::on_actionSummon_Boat_triggered()
{
	try
	{
		gui_client.summonBoat();
	}
	catch(glare::Exception& e)
	{
		showErrorNotification(e.what());

		QMessageBox msgBox;
		msgBox.setText(QtUtils::toQString(e.what()));
		msgBox.exec();
	}
}


void MainWindow::on_actionSummon_Jet_Ski_triggered()
{
	try
	{
		gui_client.summonJetSki();
	}
	catch(glare::Exception& e)
	{
		showErrorNotification(e.what());

		QMessageBox msgBox;
		msgBox.setText(QtUtils::toQString(e.what()));
		msgBox.exec();
	}
}


void MainWindow::on_actionSummon_Snowboard_triggered()
{
	try
	{
		gui_client.summonSnowboard();
	}
	catch(glare::Exception& e)
	{
		showErrorNotification(e.what());

		QMessageBox msgBox;
		msgBox.setText(QtUtils::toQString(e.what()));
		msgBox.exec();
	}
}


void MainWindow::on_actionSummon_Car_triggered()
{
	try
	{
		gui_client.summonCar();
	}
	catch(glare::Exception& e)
	{
		showErrorNotification(e.what());

		QMessageBox msgBox;
		msgBox.setText(QtUtils::toQString(e.what()));
		msgBox.exec();
	}
}


void MainWindow::on_actionMute_Audio_toggled(bool checked)
{
	if(checked)
	{
		gui_client.audio_engine.setMasterVolume(0.f);
	}
	else
	{	
		gui_client.audio_engine.setMasterVolume(1.f);
	}
}


void MainWindow::on_actionSave_Object_To_Disk_triggered()
{
	const WorldObjectRef selected_ob = gui_client.getSingleSelectedOb(); // Saving only works with a single selected object.
	if(selected_ob)
	{
		QString last_save_object_dir = settings->value("mainwindow/lastSaveObjectDir").toString();

		QFileDialog::Options options;
		QString selected_filter;
		const QString selected_filename = QFileDialog::getSaveFileName(this,
			tr("Select file..."),
			last_save_object_dir,
			tr("XML file (*.xml)"),
			&selected_filter,
			options
		);

		if(!selected_filename.isEmpty())
		{
			settings->setValue("mainwindow/lastSaveObjectDir", QtUtils::toQString(FileUtils::getDirectory(QtUtils::toIndString(selected_filename))));

			try
			{
				const std::string xml = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n" + selected_ob->serialiseToXML(/*tab depth=*/0);

				FileUtils::writeEntireFileTextMode(QtUtils::toStdString(selected_filename), xml);

				gui_client.showInfoNotification("Saved object to '" + QtUtils::toStdString(selected_filename) + "'.");
			}
			catch(glare::Exception& e)
			{
				QtUtils::showErrorMessageDialog("Error saving object to disk: " + e.what(), this);
			}
		}
	}
}


void MainWindow::on_actionSave_Parcel_Objects_To_Disk_triggered()
{
	QString last_save_object_dir = settings->value("mainwindow/lastSaveObjectDir").toString();

	QFileDialog::Options options;
	QString selected_filter;
	const QString selected_filename = QFileDialog::getSaveFileName(this,
		tr("Select file..."),
		last_save_object_dir,
		tr("XML file (*.xml)"),
		&selected_filter,
		options
	);

	if(!selected_filename.isEmpty())
	{
		settings->setValue("mainwindow/lastSaveObjectDir", QtUtils::toQString(FileUtils::getDirectory(QtUtils::toIndString(selected_filename))));

		try
		{
			size_t num_obs_serialised;
			const std::string xml = gui_client.serialiseAllObjectsInParcelToXML(num_obs_serialised);

			FileUtils::writeEntireFileTextMode(QtUtils::toStdString(selected_filename), xml);

			gui_client.showInfoNotification("Saved " + toString(num_obs_serialised) + " objects to '" + QtUtils::toIndString(selected_filename) + "'.");
		}
		catch(glare::Exception& e)
		{
			QtUtils::showErrorMessageDialog("Error saving objects to disk: " + e.what(), this);
		}
	}
}


class LoadObjectsFromXMLTask : public glare::Task, public PrintOutput
{
public:
	virtual void run(size_t /*thread_index*/) override
	{
		try
		{
			IndigoXMLDoc doc(xml_path);

			if(std::string(doc.getRootElement().name()) == "object")
			{
				WorldObjectRef ob = WorldObject::loadFromXMLElem(/*object file path=*/xml_path, /*convert rel paths to abs disk paths=*/false, doc.getRootElement());

				print("Creating object...");

				gui_client->createObjectLoadedFromXML(ob, *this);
			}
			else if(std::string(doc.getRootElement().name()) == "objects")
			{
				for(pugi::xml_node ob_node = doc.getRootElement().child("object"); ob_node && !stop_running; ob_node = ob_node.next_sibling("object"))
				{
					WorldObjectRef ob = WorldObject::loadFromXMLElem(/*object file path=*/xml_path, /*convert rel paths to abs disk paths=*/false, ob_node);

					print("Creating object...");

					try
					{
						gui_client->createObjectLoadedFromXML(ob, *this);
					}
					catch(glare::Exception& e)
					{
						// Catch exception and continue with next object.
						print("Error loading object from disk: " + e.what());
					}
				}
			}

			print("Done.");
		}
		catch(glare::Exception& e)
		{
			print("Error loading object(s) from disk: " + e.what());
			print("Done.");
		}
	}


	virtual void cancelTask() override
	{
		stop_running = 1;
	}

	void print(const std::string& s) override // Print a message and a newline character.
	{
		out_message_queue->enqueue(s);

		gui_client->msg_queue.enqueue(new LogMessage(s));
	}

	void printStr(const std::string& s) override // Print a message without a newline character.
	{}

	std::string xml_path;

	ThreadSafeQueue<std::string>* out_message_queue;
	GUIClient* gui_client;

	glare::AtomicInt stop_running;
};


void MainWindow::on_actionLoad_Objects_From_Disk_triggered()
{
	QString last_save_object_dir = settings->value("mainwindow/lastSaveObjectDir").toString();

	QFileDialog::Options options;
	QString selected_filter;
	const QString selected_filename = QFileDialog::getOpenFileName(this,
		tr("Select file..."),
		last_save_object_dir,
		tr("XML file (*.xml)"),
		&selected_filter,
		options
	);
	 
	if(!selected_filename.isEmpty())
	{
		settings->setValue("mainwindow/lastSaveObjectDir", QtUtils::toQString(FileUtils::getDirectory(QtUtils::toIndString(selected_filename))));

		// Do the work in another thread so we don't lock up the main thread.
		// The work will be done in a LoadObjectsFromXMLTask.
		ThreadSafeQueue<std::string> message_queue; // Messages will be emitted from LoadObjectsFromXMLTask, placed into this queue, and then read by the CreateObjectsDialog.
		
		{
			CreateObjectsDialog dialog(settings);
			dialog.msg_queue = &message_queue;

			Reference<LoadObjectsFromXMLTask> task = new LoadObjectsFromXMLTask();
			task->xml_path = QtUtils::toIndString(selected_filename);
			task->out_message_queue = &message_queue;
			task->gui_client = &gui_client;

			glare::TaskManager task_manager(1);
			task_manager.addTask(task);

			dialog.exec();

			task = NULL;
			task_manager.cancelAndWaitForTasksToComplete(); // Interrupt the LoadObjectsFromXMLTask if it hasn't completed already.
		}
	}
}


void MainWindow::on_actionImport_Voxels_Parcel_triggered()
{
	if(gui_client.connection_state != GUIClient::ServerConnectionState_Connected)
	{
		showErrorNotification("You need to be connected to a server to import a parcel.");
		return;
	}
	if(!gui_client.logged_in_user_id.valid())
	{
		showErrorNotification("You need to be logged in to import a parcel.");
		return;
	}
	if(voxels_parcel_import_thread_manager.getNumThreads() > 0)
	{
		showErrorNotification("A Voxels parcel import is already in progress.");
		if(voxels_parcel_import_dialog)
		{
			voxels_parcel_import_dialog->show();
			voxels_parcel_import_dialog->raise();
		}
		return;
	}

	// The parcel is centred where the user is standing, with its base at their feet.
	const double EYE_HEIGHT = 1.67;
	const Vec3d origin = gui_client.cam_controller.getFirstPersonPosition() - Vec3d(0, 0, EYE_HEIGHT);

	bool origin_in_parcel;
	if(!gui_client.haveParcelObjectCreatePermissions(origin, origin_in_parcel))
	{
		if(origin_in_parcel)
			showErrorNotification("You do not have write permissions, and are not an admin for this parcel.");
		else
			showErrorNotification("Stand in a parcel that you have write permissions for: the Voxels parcel is centred where you are standing.");
		return;
	}

	const QString last_dir = settings->value("mainwindow/lastVoxelsParcelDir").toString();

	QFileDialog::Options options;
	QString selected_filter;
	const QString selected_filename = QFileDialog::getOpenFileName(this,
		tr("Select Voxels parcel JSON file..."),
		last_dir,
		tr("JSON file (*.json)"),
		&selected_filter,
		options
	);

	if(selected_filename.isEmpty())
		return;

	settings->setValue("mainwindow/lastVoxelsParcelDir", QtUtils::toQString(FileUtils::getDirectory(QtUtils::toIndString(selected_filename))));

	// Importing a parcel again replaces the objects from the previous import, so check before doing that.
	bool replace_previous_import = false;
	try
	{
		const std::string group_name = VoxelsParcelImporter::getGroupNameForParcelFile(QtUtils::toIndString(selected_filename));
		UID group_uid;
		std::vector<UID> member_uids;
		VoxelsParcelImporter::findPreviousImport(&gui_client, group_name, group_uid, member_uids);
		if(!member_uids.empty())
		{
			const QMessageBox::StandardButton res = QMessageBox::question(this, "Replace previous import?",
				QtUtils::toQString("'" + group_name + "' has been imported before.  Importing it again will delete the " + toString(member_uids.size()) +
					" objects in that group and move the group here.\n\nThe deleted objects will be saved to an XML file first.\n\nReplace the previous import?"),
				QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
			if(res != QMessageBox::Yes)
				return;
			replace_previous_import = true;
		}
	}
	catch(glare::Exception& e)
	{
		showErrorNotification("Couldn't read the parcel file: " + e.what());
		return;
	}

	// Replace the dialog from a previous import, if it's still open, since the new import's log lines go through the same queue.
	delete voxels_parcel_import_dialog;
	voxels_parcel_import_log_queue.clear();

	voxels_parcel_import_dialog = new VoxelsParcelImportDialog(this, settings, &voxels_parcel_import_log_queue, &voxels_parcel_import_thread_manager);
	voxels_parcel_import_dialog->show(); // Non-modal, so the client can be used during the import.

	VoxelsParcelImportOptions import_options;
	import_options.origin = origin;
	import_options.log_queue = &voxels_parcel_import_log_queue;
	import_options.replace_previous_import = replace_previous_import;
	import_options.backup_dir = this->appdata_path + "/voxels_import_backups";
	import_options.server_hostname = gui_client.server_hostname;
	import_options.server_worldname = gui_client.server_worldname;

	voxels_parcel_import_thread_manager.addThread(new VoxelsParcelImportThread(&gui_client, QtUtils::toIndString(selected_filename), import_options));
}


void MainWindow::on_actionDelete_All_Parcel_Objects_triggered()
{
	size_t num_obs_deleted;
	gui_client.deleteAllParcelObjects(num_obs_deleted);

	gui_client.showInfoNotification("Deleted " + toString(num_obs_deleted) + " objects.");
}


void MainWindow::on_actionEnter_Fullscreen_triggered()
{
	enterFullScreenMode();
}


void MainWindow::on_actionGo_Back_triggered()
{
	gui_client.goBack();
}


void MainWindow::on_actionOpen_Gear_Inventory_triggered()
{
	gui_client.openGearInventory();
}


void MainWindow::on_actionConvert_Selected_Object_To_Gear_Item_triggered()
{
	gui_client.convertSelectedObjectToGearItem();
}


void MainWindow::diagnosticsWidgetChanged()
{
	opengl_engine->setDrawWireFrames(ui->diagnosticsWidget->showWireframesCheckBox->isChecked());

	gui_client.player_physics.setNoClipEnabled(ui->diagnosticsWidget->noClipCheckBox->isChecked());

	if(ui->diagnosticsWidget->showFrameTimeGraphsCheckBox->isChecked() && this->CPU_render_stats_widget.isNull())
	{
		opengl_engine->setProfilingEnabled(true);

		CPU_render_stats_widget = new RenderStatsWidget(opengl_engine, gui_client.gl_ui, /*widget index=*/0);
		GPU_render_stats_widget = new RenderStatsWidget(opengl_engine, gui_client.gl_ui, /*widget index=*/1);
	}
	else if(!ui->diagnosticsWidget->showFrameTimeGraphsCheckBox->isChecked() && CPU_render_stats_widget.nonNull())
	{
		opengl_engine->setProfilingEnabled(false);

		CPU_render_stats_widget = nullptr;
		GPU_render_stats_widget = nullptr;
	}

	gui_client.imgui_drawing->show_frame_time_graphs = ui->diagnosticsWidget->showFrameTimeGraphsCheckBox->isChecked(); // Keep the checkbox in the ImGUI info window in sync.

	gui_client.diagnosticsSettingsChanged();
}


// Records where the user has scrolled the diagnostics text to.  Movement caused by our own refresh is ignored: see the
// comment on diagnostics_scroll_pos_v in MainWindow.h.
void MainWindow::diagnosticsScrollChanged()
{
	if(updating_diagnostics_text)
		return;

	diagnostics_scroll_pos_v = ui->diagnosticsWidget->diagnosticsTextEdit->verticalScrollBar()->value();
	diagnostics_scroll_pos_h = ui->diagnosticsWidget->diagnosticsTextEdit->horizontalScrollBar()->value();
}


void MainWindow::diagnosticsReloadTerrain()
{
	if(gui_client.terrain_system.nonNull())
	{
		gui_client.terrain_system->shutdown();
		gui_client.terrain_system = NULL;
	}

	// Just leave terrain_system null, will be reinitialised in MainWindow::updateGroundPlane().
}


void MainWindow::sendChatMessageSlot()
{
	//conPrint("MainWindow::sendChatMessageSlot()");

	const std::string message = QtUtils::toIndString(ui->chatMessageLineEdit->text());

	// Make message packet and enqueue to send
	MessageUtils::initPacket(scratch_packet, Protocol::ChatMessageID);
	scratch_packet.writeStringLengthFirst(message);

	enqueueMessageToSend(*gui_client.client_thread, scratch_packet);

	ui->chatMessageLineEdit->clear();
}


void MainWindow::sendLightmapNeededFlagsSlot()
{
	gui_client.sendLightmapNeededFlagsSlot();
}


// Object transform has been edited, e.g. by the object editor.
void MainWindow::objectTransformEditedSlot()
{
	try
	{
		gui_client.objectTransformEdited();
	}
	catch(glare::Exception& e)
	{
		QMessageBox msgBox;
		msgBox.setWindowTitle("Error");
		msgBox.setText(QtUtils::toQString(e.what()));
		msgBox.exec();
	}
}


// Object property (that is not a transform property) has been edited, e.g. by the object editor.
void MainWindow::objectEditedSlot()
{
	try
	{
		gui_client.objectEdited();
	}
	catch(glare::Exception& e)
	{
		QMessageBox msgBox;
		msgBox.setWindowTitle("Error");
		msgBox.setText(QtUtils::toQString(e.what()));
		msgBox.exec();
	}
}


// The Edit Script button in the object editor was clicked.  Opens a script editor window for the object being edited, or raises the existing one.
// Script editor windows are independent of the selection: they stay open and usable when their object is deselected.
void MainWindow::openScriptEditorSlot()
{
	const UID ob_uid = ui->objectEditor->getEditingObUID();

	auto res = script_editors.find(ob_uid);
	if(res != script_editors.end())
	{
		res->second->show();
		res->second->raise();
		res->second->activateWindow();
		return;
	}

	ScriptEditorWindow* editor = new ScriptEditorWindow(this, base_dir_path);
	editor->setAttribute(Qt::WA_DeleteOnClose);
	editor->resource_manager = gui_client.resource_manager.ptr();
	const bool read_only = !ui->objectEditor->isScriptEditable();
	editor->setWindowTitle(QtUtils::toQString("Script Editor for object " + ob_uid.toString() + (read_only ? " [Read only - no edit permissions]" : "")));

	// Offset the window from the saved position, so that multiple script editor windows don't exactly overlap.
	const int offset_px = 30 * (int)script_editors.size();
	editor->move(editor->pos() + QPoint(offset_px, offset_px));

	editor->initialise(ui->objectEditor->getScriptText());
	editor->setReadOnly(read_only);

	connect(editor, &ScriptEditorWindow::shaderChanged, this, [this, ob_uid, editor]() { scriptChangedInEditor(ob_uid, editor); });
	connect(editor, &ScriptEditorWindow::openServerScriptLogSignal, this, &MainWindow::openServerScriptLogSlot);
	connect(editor, &ScriptEditorWindow::unblockScriptUISignal, this, [this, ob_uid]() { unblockScriptUIForObject(ob_uid); });
	connect(editor, &QObject::destroyed, this, [this, ob_uid]() { script_editors.erase(ob_uid); });

	script_editors[ob_uid] = editor;

	updateScriptEditorBlockedNotice(ob_uid, editor);

	// Get recent output from the object's server-side script, e.g. an error that happened while we weren't connected.  It will be shown in the editor output when it arrives.
	gui_client.requestServerScriptOutputForObject(ob_uid);

	editor->show();
	editor->raise();
}


// The script was edited in the object editor's script text box.  Update the object's script editor window, if open.
void MainWindow::objectEditorScriptTextEditedSlot()
{
	auto res = script_editors.find(ui->objectEditor->getEditingObUID());
	if(res != script_editors.end())
		res->second->update(ui->objectEditor->getScriptText());
}


// A script editor window applied its script, e.g. the Apply button was clicked or the window was closed after editing.
// The script in the window is authoritative: it replaces the object's current script, even if that was changed by someone else meanwhile.
void MainWindow::scriptChangedInEditor(UID ob_uid, ScriptEditorWindow* editor)
{
	const std::string script = QtUtils::toIndString(editor->getShaderText());

	const WorldObjectRef selected_ob = gui_client.getSingleSelectedOb(); // The object editor only shows an object when a single object is selected.
	if(selected_ob && (selected_ob->uid == ob_uid))
	{
		// Apply via the object editor, so that the object editor stays in sync with the object.
		ui->objectEditor->setScriptText(script);

		BitUtils::setBit(selected_ob->changed_flags, WorldObject::SCRIPT_CHANGED); // Reload the script even if the text is unchanged, e.g. when Apply is clicked.

		objectEditedSlot();
	}
	else
	{
		try
		{
			gui_client.setObjectScript(ob_uid, script);
		}
		catch(glare::Exception& e)
		{
			showErrorNotification("Could not apply script: " + e.what());
		}
	}
}


// Parcel has been edited, e.g. by the parcel editor.
void MainWindow::parcelEditedSlot()
{
	if(gui_client.selected_parcel.nonNull())
	{
		ui->parcelEditor->toParcel(*gui_client.selected_parcel);

		Lock lock(gui_client.world_state->mutex);
		//this->selected_parcel->from_local_other_dirty = true;
		gui_client.world_state->dirty_from_local_parcels.insert(gui_client.selected_parcel);
	}
}


// World settings have been changed in local UI.
void MainWindow::worldSettingsChangedSlot()
{
	WorldSettings new_world_settings;
	this->ui->worldSettingsWidget->toWorldSettings(new_world_settings);

	gui_client.worldSettingsChangedFromUI(new_world_settings);
}


// An environment setting has been edited in the environment options dock widget
void MainWindow::environmentSettingChangedSlot()
{
	if(ui->glWidget->opengl_engine.nonNull())
	{
		const float theta = myClamp(::degreeToRad((float)ui->environmentOptionsWidget->sunThetaRealControl->value()), 0.01f, Maths::pi<float>() - 0.01f);
		const float phi   = ::degreeToRad((float)ui->environmentOptionsWidget->sunPhiRealControl->value());
		const Vec4f sundir = GeometrySampling::dirForSphericalCoords(phi, theta);

		opengl_engine->setSunDir(sundir);
	}
}


void MainWindow::bakeObjectLightmapSlot()
{
	const WorldObjectRef selected_ob = gui_client.getSingleSelectedOb(); // Triggered from the object editor, which is only enabled for a single selected object.
	if(selected_ob.nonNull())
	{
		// Don't bake lightmaps for objects with sketal animation for now (creating second UV set removes joints and weights).
		const bool has_skeletal_anim = selected_ob->opengl_engine_ob.nonNull() && selected_ob->opengl_engine_ob->mesh_data.nonNull() &&
			!selected_ob->opengl_engine_ob->mesh_data->animation_data.animations.empty();

		if(has_skeletal_anim)
		{
			showErrorNotification("You cannot currently bake lightmaps for objects with skeletal animation.");
		}
		else
		{
			selected_ob->lightmap_baking = true;

			BitUtils::setBit(selected_ob->flags, WorldObject::LIGHTMAP_NEEDS_COMPUTING_FLAG);
			gui_client.objs_with_lightmap_rebuild_needed.insert(selected_ob);
			lightmap_flag_timer->start(/*msec=*/20); // Trigger sending update-lightmap update flag message later.
		}
	}
}


void MainWindow::bakeObjectLightmapHighQualSlot()
{
	const WorldObjectRef selected_ob = gui_client.getSingleSelectedOb(); // Triggered from the object editor, which is only enabled for a single selected object.
	if(selected_ob.nonNull())
	{
		// Don't bake lightmaps for objects with sketal animation for now (creating second UV set removes joints and weights).
		const bool has_skeletal_anim = selected_ob->opengl_engine_ob.nonNull() && selected_ob->opengl_engine_ob->mesh_data.nonNull() &&
			!selected_ob->opengl_engine_ob->mesh_data->animation_data.animations.empty();

		if(has_skeletal_anim)
		{
			showErrorNotification("You cannot currently bake lightmaps for objects with skeletal animation.");
		}
		else
		{
			selected_ob->lightmap_baking = true;

			BitUtils::setBit(selected_ob->flags, WorldObject::HIGH_QUAL_LIGHTMAP_NEEDS_COMPUTING_FLAG);
			gui_client.objs_with_lightmap_rebuild_needed.insert(selected_ob);
			lightmap_flag_timer->start(/*msec=*/20); // Trigger sending update-lightmap update flag message later.
		}
	}
}


void MainWindow::removeLightmapSignalSlot()
{
	const WorldObjectRef selected_ob = gui_client.getSingleSelectedOb(); // Triggered from the object editor, which is only enabled for a single selected object.
	if(selected_ob.nonNull())
	{
		selected_ob->lightmap_url.clear();

		objectEditedSlot();
	}
}


void MainWindow::posAndRot3DControlsToggledSlot()
{
	gui_client.posAndRot3DControlsToggled(ui->objectEditor->posAndRot3DControlsEnabled());
	
	settings->setValue("objectEditor/show3DControlsCheckBoxChecked", ui->objectEditor->posAndRot3DControlsEnabled());
}


void MainWindow::materialSelectedInBrowser(const std::string& path)
{
	const WorldObjectRef selected_ob = gui_client.getSingleSelectedOb(); // Materials are applied via the object editor, which is only enabled for a single selected object.
	if(selected_ob.nonNull())
	{
		const bool have_edit_permissions = gui_client.objectModificationAllowedWithMsg(*selected_ob, "edit");
		if(have_edit_permissions)
			this->ui->objectEditor->materialSelectedInBrowser(path);
		else
			showErrorNotification("You do not have write permissions for this object, so you can't apply a material to it.");
	}
}


void MainWindow::URLChangedSlot()
{
	const std::string URL = this->url_widget->getURL();
	visitSubURL(URL);
}


void MainWindow::visitSubURL(const std::string& URL) // Visit a substrata 'sub://' URL.  Checks hostname and only reconnects if the hostname is different from the current one.
{
	try
	{
		gui_client.visitSubURL(URL);
	}
	catch(glare::Exception& e) // Handle URL parse failure
	{
		conPrint(e.what());
		QMessageBox msgBox;
		msgBox.setText(QtUtils::toQString(e.what()));
		msgBox.exec();
	}
}


static MouseButton fromQtMouseButton(Qt::MouseButton b)
{
	if(b == Qt::MouseButton::LeftButton)
		return MouseButton::Left;
	else if(b == Qt::MouseButton::RightButton)
		return MouseButton::Right;
	else if(b == Qt::MouseButton::MiddleButton)
		return MouseButton::Middle;
	else if(b == Qt::MouseButton::BackButton)
		return MouseButton::Back;
	else if(b == Qt::MouseButton::ForwardButton)
		return MouseButton::Forward;
	else
		return MouseButton::None;
}


static uint32 fromQTMouseButtons(Qt::MouseButtons b)
{
	uint32 res = 0;
	if(BitUtils::isBitSet((uint32)b, (uint32)Qt::MouseButton::LeftButton))   res |= MouseButton::Left;
	if(BitUtils::isBitSet((uint32)b, (uint32)Qt::MouseButton::MiddleButton)) res |= MouseButton::Middle;
	if(BitUtils::isBitSet((uint32)b, (uint32)Qt::MouseButton::RightButton))  res |= MouseButton::Right;
	return res;
}


static uint32 fromQtModifiers(Qt::KeyboardModifiers modifiers)
{
	const bool ctrl_key_down = (modifiers & Qt::ControlModifier) != 0;
	const bool alt_key_down  = (modifiers & Qt::AltModifier)     != 0;
	const bool shift_down    = (modifiers & Qt::ShiftModifier)   != 0;

	return 
		(ctrl_key_down ? Modifiers::Ctrl  : 0) |
		(alt_key_down  ? Modifiers::Alt   : 0) |
		(shift_down    ? Modifiers::Shift : 0);
}


void MainWindow::glWidgetMousePressed(QMouseEvent* e)
{
	if(!opengl_engine)
		return;

	if(ui->glWidget->imGuiWantsMouseInput()) // If the mouse is over an ImGui window, don't pass the event on to the client.
		return;

	const Vec2f widget_pos((float)e->pos().x(), (float)e->pos().y());

	MouseEvent mouse_event;
	mouse_event.cursor_pos = Vec2i(e->pos().x(), e->pos().y()) * ui->glWidget->devicePixelRatio(); // Use devicePixelRatio to convert from logical to physical pixel coords.
	mouse_event.gl_coords = GLCoordsForGLWidgetPos(this, widget_pos);
	mouse_event.button = fromQtMouseButton(e->button());
	mouse_event.modifiers = fromQtModifiers(e->modifiers());

	gui_client.mousePressed(mouse_event);

	if(mouse_event.accepted)
		e->accept();
}


void MainWindow::glWidgetMouseReleased(QMouseEvent* e)
{
	if(!opengl_engine)
		return;

	if(ui->glWidget->imGuiWantsMouseInput())
		return;

	const Vec2f widget_pos((float)e->pos().x(), (float)e->pos().y());
	const Vec2f gl_coords = GLCoordsForGLWidgetPos(this, widget_pos);

	MouseEvent mouse_event;
	mouse_event.cursor_pos = Vec2i(e->pos().x(), e->pos().y()) * ui->glWidget->devicePixelRatio(); // Use devicePixelRatio to convert from logical to physical pixel coords.
	mouse_event.gl_coords = gl_coords;
	mouse_event.button = fromQtMouseButton(e->button());
	mouse_event.modifiers = fromQtModifiers(e->modifiers());

	gui_client.mouseReleased(mouse_event);

	if(mouse_event.accepted)
		e->accept();
}


void MainWindow::setUIForSelectedObject() // Enable/disable delete object action etc..
{
	this->ui->actionCloneObject->setEnabled(gui_client.selected_obs.nonEmpty());
	this->ui->actionDeleteObject->setEnabled(gui_client.selected_obs.nonEmpty());
}


void MainWindow::startObEditorTimerIfNotActive()
{
	// Set a timer to call updateObjectEditorObTransformSlot() later. Not calling this every frame avoids stutters with webviews playing back videos interacting with Qt updating spinboxes.
	if(!update_ob_editor_transform_timer->isActive())
		update_ob_editor_transform_timer->start(/*msec=*/50);
}


void MainWindow::startLightmapFlagTimer()
{
	lightmap_flag_timer->start(/*msec=*/20); // Trigger sending update-lightmap update flag message later.
}


void MainWindow::showAvatarSettings()
{
	on_actionAvatarSettings_triggered();
}


void MainWindow::setCamRotationOnMouseDragEnabled(bool enabled)
{
	ui->glWidget->setCamRotationOnMouseDragEnabled(enabled);
}


bool MainWindow::isCursorHidden()
{
	return ui->glWidget->isCursorHidden();
}


void MainWindow::hideCursor()
{
	ui->glWidget->hideCursor();
}


void MainWindow::setKeyboardCameraMoveEnabled(bool enabled)
{
	ui->glWidget->setKeyboardCameraMoveEnabled(enabled);
}


bool MainWindow::isKeyboardCameraMoveEnabled()
{
	return ui->glWidget->isKeyboardCameraMoveEnabled();
}


bool MainWindow::hasFocus()
{
	return ui->glWidget->hasFocus();
}


void MainWindow::setHelpInfoLabelToDefaultText()
{
	this->ui->helpInfoLabel->setText(default_help_info_message);
}


void MainWindow::setHelpInfoLabel(const std::string& text)
{
	this->ui->helpInfoLabel->setText(QtUtils::toQString(text));
}


void MainWindow::showParcelEditor()
{
	ui->objectEditor->hide();
	ui->parcelEditor->show();
}


void MainWindow::setParcelEditorForParcel(const Parcel& parcel)
{
	ui->parcelEditor->setFromParcel(parcel);
}


void MainWindow::setParcelEditorEnabled(bool b)
{
	ui->parcelEditor->setEnabled(b);
}


void MainWindow::enableThirdPersonCamera()
{
	ui->actionThird_Person_Camera->setChecked(true);
	ui->actionThird_Person_Camera->triggered(true); // Need to manually trigger the action.
}


void MainWindow::toggleFlyMode()
{
	ui->actionFly_Mode->toggle();
	ui->actionFly_Mode->triggered(ui->actionFly_Mode->isChecked()); // Need to manually emit triggered signal, toggle doesn't do it.
}


void MainWindow::toggleThirdPersonCameraMode()
{
	ui->actionThird_Person_Camera->toggle();
	ui->actionThird_Person_Camera->triggered(ui->actionThird_Person_Camera->isChecked()); // Need to manually emit triggered signal, toggle doesn't do it.
}


void MainWindow::enableThirdPersonCameraIfNotAlreadyEnabled()
{
	if(!ui->actionThird_Person_Camera->isChecked())
		ui->actionThird_Person_Camera->trigger();
}


void MainWindow::enableFirstPersonCamera()
{
	ui->actionThird_Person_Camera->setChecked(false);
	ui->actionThird_Person_Camera->triggered(false); // Need to manually trigger the action.
}


void MainWindow::openURL(const std::string& URL)
{
	QDesktopServices::openUrl(QtUtils::toQString(URL));
}


Vec2i MainWindow::getMouseCursorWidgetPos()
{
	const QPoint mouse_point = ui->glWidget->mapFromGlobal(QCursor::pos());

	return Vec2i(mouse_point.x(), mouse_point.y()) * ui->glWidget->devicePixelRatio(); // Use devicePixelRatio to convert from logical to physical pixel coords.
}


std::string MainWindow::getUsernameForDomain(const std::string& domain)
{
	return credential_manager.getUsernameForDomain(domain);
}


std::string MainWindow::getDecryptedPasswordForDomain(const std::string& domain)
{
	return credential_manager.getDecryptedPasswordForDomain(domain);
}


CredentialManager* MainWindow::getCredentialManager()
{
	// credential_manager is a member of MainWindow, and gui_client.shutdown(), which kills the upload threads, is called in MainWindow::closeEvent(), before MainWindow is destroyed.
	return &credential_manager;
}


bool MainWindow::inScreenshotTakingMode()
{
	return !screenshot_output_path.empty();
}


void MainWindow::takeScreenshot()
{
	on_actionTake_Screenshot_triggered();
}


void MainWindow::showScreenshots()
{
	on_actionShow_Screenshot_Folder_triggered();
}


void MainWindow::doObjectSelectionTraceForMouseEvent(QMouseEvent* e)
{
	const Vec2f widget_pos((float)e->pos().x(), (float)e->pos().y());
	const Vec2f gl_coords = GLCoordsForGLWidgetPos(this, widget_pos);

	MouseEvent mouse_event;
	mouse_event.cursor_pos = Vec2i(e->pos().x(), e->pos().y()) * ui->glWidget->devicePixelRatio(); // Use devicePixelRatio to convert from logical to physical pixel coords.
	mouse_event.gl_coords = gl_coords;
	mouse_event.button = fromQtMouseButton(e->button());
	mouse_event.modifiers = fromQtModifiers(e->modifiers());

	gui_client.doObjectSelectionTraceForMouseEvent(mouse_event);
}


void MainWindow::glWidgetMouseDoubleClicked(QMouseEvent* e)
{
	//conPrint("MainWindow::glWidgetMouseDoubleClicked()");

	if(ui->glWidget->imGuiWantsMouseInput())
		return;

	const Vec2f widget_pos((float)e->pos().x(), (float)e->pos().y());
	const Vec2f gl_coords = GLCoordsForGLWidgetPos(this, widget_pos);

	MouseEvent mouse_event;
	mouse_event.cursor_pos = Vec2i(e->pos().x(), e->pos().y()) * ui->glWidget->devicePixelRatio(); // Use devicePixelRatio to convert from logical to physical pixel coords.
	mouse_event.gl_coords = gl_coords;
	mouse_event.button = fromQtMouseButton(e->button());
	mouse_event.modifiers = fromQtModifiers(e->modifiers());

	gui_client.mouseDoubleClicked(mouse_event);
}


void MainWindow::glWidgetMouseMoved(QMouseEvent* e)
{
	if(ui->glWidget->opengl_engine.isNull() || !ui->glWidget->opengl_engine->initSucceeded())
		return;

	if(ui->glWidget->imGuiWantsMouseInput())
		return;

	const Vec2f widget_pos((float)e->pos().x(), (float)e->pos().y());
	const Vec2f gl_coords = GLCoordsForGLWidgetPos(this, widget_pos);

	MouseEvent mouse_event;
	mouse_event.cursor_pos = Vec2i(e->pos().x(), e->pos().y()) * ui->glWidget->devicePixelRatio(); // Use devicePixelRatio to convert from logical to physical pixel coords.
	mouse_event.gl_coords = gl_coords;
	mouse_event.modifiers = fromQtModifiers(e->modifiers());
	mouse_event.button_state = fromQTMouseButtons(e->buttons());

	gui_client.mouseMoved(mouse_event);

	if(mouse_event.accepted)
	{
		e->accept();
		return;
	}
}


void MainWindow::updateObjectEditorObTransformSlot()
{
	const WorldObjectRef selected_ob = gui_client.getSingleSelectedOb(); // The object editor only shows an object when a single object is selected.
	if(selected_ob.nonNull())
		ui->objectEditor->setTransformFromObject(*selected_ob);
}


void setKeyEventFromQt(const QKeyEvent* e, KeyEvent& event_out)
{
	KeyEvent& ev = event_out;
	
	ev.key = Key::Key_None;
	ev.native_virtual_key = e->nativeVirtualKey();
	//ev.text = QtUtils::toStdString(e->text());
	ev.modifiers = fromQtModifiers(e->modifiers());

	const int qt_key = e->key();

	// Just check for keys we use currently.  TODO: all keys
	if(qt_key == Qt::Key::Key_Escape)
		ev.key = Key::Key_Escape;
	else if(qt_key == Qt::Key::Key_Backspace)
		ev.key = Key::Key_Backspace;
	else if(qt_key == Qt::Key::Key_Delete)
		ev.key = Key::Key_Delete;
	else if(qt_key == Qt::Key::Key_Space)
		ev.key = Key::Key_Space;
	else if(qt_key == Qt::Key::Key_Enter)
		ev.key = Key::Key_Enter;
	else if(qt_key == Qt::Key::Key_Return)
		ev.key = Key::Key_Return;

	else if(qt_key == Qt::Key::Key_BracketLeft)
		ev.key = Key::Key_LeftBracket;
	else if(qt_key == Qt::Key::Key_BracketRight)
		ev.key = Key::Key_RightBracket;

	else if(qt_key == Qt::Key::Key_PageUp)
		ev.key = Key::Key_PageUp;
	else if(qt_key == Qt::Key::Key_PageDown)
		ev.key = Key::Key_PageDown;

	else if(qt_key == Qt::Key::Key_Home)
		ev.key = Key::Key_Home;
	else if(qt_key == Qt::Key::Key_End)
		ev.key = Key::Key_End;

	else if(qt_key == Qt::Key::Key_Equal)
		ev.key = Key::Key_Equals;
	else if(qt_key == Qt::Key::Key_Minus)
		ev.key = Key::Key_Minus;
	else if(qt_key == Qt::Key::Key_Plus)
		ev.key = Key::Key_Plus;

	else if(qt_key == Qt::Key::Key_Left)
		ev.key = Key::Key_Left;
	else if(qt_key == Qt::Key::Key_Right)
		ev.key = Key::Key_Right;
	else if(qt_key == Qt::Key::Key_Up)
		ev.key = Key::Key_Up;
	else if(qt_key == Qt::Key::Key_Down)
		ev.key = Key::Key_Down;

	// A-Z
	if(qt_key >= Qt::Key_A && qt_key <= Qt::Key_Z)
		ev.key = (Key)((int)Key::Key_A + ((int)qt_key - (int)Qt::Key_A));

	// 0-9
	if(qt_key >= Qt::Key_0 && qt_key <= Qt::Key_9)
		ev.key = (Key)((int)Key::Key_0 + ((int)qt_key - (int)Qt::Key_0));

	// F1-F12
	if(qt_key >= Qt::Key_F1 && qt_key <= Qt::Key_F12)
		ev.key = (Key)((int)Key::Key_F1 + ((int)qt_key - (int)Qt::Key_F1));
}


void MainWindow::enterFullScreenMode()
{
	// Save window state (saves which dock widgets are open etc.)
	this->pre_fullscreen_window_state = this->saveState();

	//this->setWindowFlags(Qt::Window);
	this->showFullScreen();

	this->ui->menubar->hide();
	this->ui->toolBar->hide();
	this->ui->statusbar->hide();

	hideAllDockWidgets();

	gui_client.showInfoNotification("Full-screen mode entered.  Press ALT + ENTER to exit it.");
}


void MainWindow::hideAllDockWidgets()
{
	this->ui->helpInfoDockWidget->hide();
	this->ui->chatDockWidget->hide();
	this->ui->editorDockWidget->hide();
	this->ui->materialBrowserDockWidget->hide();
	this->ui->environmentDockWidget->hide();
	this->ui->worldSettingsWidget->hide();
	this->ui->diagnosticsDockWidget->hide();
	this->ui->worldSettingsDockWidget->hide();
}

void MainWindow::exitFromFullScreenMode()
{
	this->showNormal();
	this->ui->menubar->show();
	this->ui->statusbar->show();
	this->restoreState(this->pre_fullscreen_window_state);
}


void MainWindow::glWidgetKeyPressed(QKeyEvent* e)
{
	// If ALT+ENTER is pressed, enter or exit fullscreen mode.
	if((e->key() == Qt::Key_Return) && ((e->modifiers() & Qt::AltModifier) != 0))
	{
		if(this->isFullScreen())
			exitFromFullScreenMode();
		else
			enterFullScreenMode();
		return;
	}

	// F2 toggles the ImGui info window.  Handled before the imGuiWantsKeyboardInput() check below, so that the window can always be closed again.
	if(e->key() == Qt::Key_F2)
	{
		if(!ui->glWidget->show_imgui_window)
			ui->glWidget->checkInitImGui();
		ui->glWidget->show_imgui_window = !ui->glWidget->show_imgui_window;
		return;
	}

	if(ui->glWidget->imGuiWantsKeyboardInput()) // If ImGui is using the keyboard input (e.g. the user is typing into an ImGui text field), don't pass the event on to the client.
		return;

	KeyEvent key_event;
	setKeyEventFromQt(e, key_event);

	if(!e->text().isEmpty() && 
		key_event.key != Key::Key_Backspace && 
		key_event.key != Key::Key_Delete &&
		key_event.key != Key::Key_Left &&
		key_event.key != Key::Key_Right &&
		key_event.key != Key::Key_Return &&
		key_event.key != Key::Key_Enter &&
		key_event.key != Key::Key_Escape
		)
	{
		TextInputEvent text_input_event;
		text_input_event.text = QtUtils::toStdString(e->text());
		gui_client.handleTextInputEvent(text_input_event);
		if(text_input_event.accepted)
			return;
	}

	gui_client.keyPressed(key_event);
}


void MainWindow::glWidgetkeyReleased(QKeyEvent* e)
{
	if(ui->glWidget->imGuiWantsKeyboardInput())
		return;

	KeyEvent key_event;
	setKeyEventFromQt(e, key_event);

	gui_client.keyReleased(key_event);
}


void MainWindow::glWidgetFocusOut()
{
	gui_client.focusOut();
}


void MainWindow::glWidgetMouseWheelEvent(QWheelEvent* e)
{
	if(ui->glWidget->imGuiWantsMouseInput())
		return;

	const Vec2f widget_pos((float)e->pos().x(), (float)e->pos().y());
	const Vec2f gl_coords = GLCoordsForGLWidgetPos(this, widget_pos);

	MouseWheelEvent mouse_event;
	mouse_event.cursor_pos = Vec2i(e->pos().x(), e->pos().y()) * ui->glWidget->devicePixelRatio(); // Use devicePixelRatio to convert from logical to physical pixel coords.
	mouse_event.gl_coords = gl_coords;
	mouse_event.angle_delta = Vec2f((float)e->angleDelta().x() / 8.f, (float)e->angleDelta().y() / 8.f); // angleDelta() returns "the relative amount that the wheel was rotated, in eighths of a degree".
	mouse_event.modifiers = fromQtModifiers(e->modifiers());

	gui_client.onMouseWheelEvent(mouse_event);

	if(mouse_event.accepted)
	{
		e->accept();
		return;
	}
}


void MainWindow::gamepadButtonXChanged(bool pressed)
{
	gui_client.gamepadButtonXChanged(pressed);
}


void MainWindow::gamepadButtonAChanged(bool pressed)
{
	gui_client.gamepadButtonAChanged(pressed);
}


void MainWindow::glWidgetViewportResized(int w, int h)
{
	gui_client.viewportResized(w, h);
}


// Called from GlWidget::paintGL() while it is building an ImGui frame.
void MainWindow::buildImGuiUI()
{
	gui_client.buildImGuiContent(last_timerEvent_CPU_work_elapsed, last_updateGL_time); // See ImGUIDrawing.cpp for the window contents.
}


void MainWindow::setGLWidgetContextAsCurrent()
{
	this->ui->glWidget->makeCurrent();
}


bool MainWindow::connectedToUsersWorldOrGodUser()
{
	return gui_client.connectedToUsersWorldOrGodUser();
}


Vec2i MainWindow::getGlWidgetPosInGlobalSpace()
{
	const QPoint p = this->ui->glWidget->mapToGlobal(this->ui->glWidget->pos());
	return Vec2i(p.x(), p.y());
}


// See https://doc.qt.io/qt-5/qdesktopservices.html, this slot should be called when the user clicks on a sub:// link somewhere in the system.
void MainWindow::handleURL(const QUrl &url)
{
	try
	{
		URLParseResults parse_results = URLParser::parseURL(QtUtils::toStdString(url.toString()));
		
		gui_client.connectToServer(parse_results);
	}
	catch(glare::Exception& e)
	{
		QtUtils::showErrorMessageDialog("Error parsing URL: " + e.what(), this);
	}
}


void MainWindow::openServerScriptLogSlot()
{
	const std::string hostname = gui_client.server_hostname.empty() ? "substrata.info" : gui_client.server_hostname;

	QDesktopServices::openUrl(QtUtils::toQString("https://" + hostname + "/script_log"));
}


void MainWindow::webViewDataLinkHovered(const std::string& url)
{
	if(url.empty())
	{
		ui->glWidget->setCursorIfNotHidden(Qt::ArrowCursor);
	}
	else
	{
		ui->glWidget->setCursorIfNotHidden(Qt::PointingHandCursor);
	}
}


#if 0 // Use SDL for gamepad input:

// game_controller
bool MainWindow::gamepadAttached()
{
	return game_controller != nullptr;
}
static float removeDeadZone(float x)
{
	if(std::fabs(x) < (8000.f / 32768.f))
		return 0.f;
	else
		return x;
}

float MainWindow::gamepadButtonL2()
{
	const Sint16 val = SDL_GameControllerGetAxis(game_controller, /*axis=*/SDL_CONTROLLER_AXIS_TRIGGERLEFT);
	return (float)val / SDL_JOYSTICK_AXIS_MAX;
}

float MainWindow::gamepadButtonR2()
{
	const Sint16 val = SDL_GameControllerGetAxis(game_controller, /*axis=*/SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
	return (float)val / SDL_JOYSTICK_AXIS_MAX;
}

// NOTE: seems to be an issue in SDL that the left axis maps to the left keypad instead of left stick on a Logitech F310 gamepad.
float MainWindow::gamepadAxisLeftX()
{
	const Sint16 val = SDL_GameControllerGetAxis(game_controller, /*axis=*/SDL_CONTROLLER_AXIS_LEFTX);
	return removeDeadZone(val / 32768.f);
}

float MainWindow::gamepadAxisLeftY()
{
	const Sint16 val = SDL_GameControllerGetAxis(game_controller, /*axis=*/SDL_CONTROLLER_AXIS_LEFTY);
	return removeDeadZone(val / 32768.f);
}

float MainWindow::gamepadAxisRightX()
{
	const Sint16 val = SDL_GameControllerGetAxis(game_controller, /*axis=*/SDL_CONTROLLER_AXIS_RIGHTX);
	return removeDeadZone(val / 32768.f);
}

float MainWindow::gamepadAxisRightY()
{
	const Sint16 val = SDL_GameControllerGetAxis(game_controller, /*axis=*/SDL_CONTROLLER_AXIS_RIGHTY);
	return removeDeadZone(val / 32768.f);
}

#else

bool MainWindow::gamepadAttached()
{
	return ui->glWidget->gamepad != nullptr;
}

float MainWindow::gamepadButtonL2()
{
	return ui->glWidget->gamepad ? (float)ui->glWidget->gamepad->buttonL2() : 0.0f;
}

float MainWindow::gamepadButtonR2()
{
	return ui->glWidget->gamepad ? (float)ui->glWidget->gamepad->buttonR2() : 0.0f;
}

float MainWindow::gamepadAxisLeftX()
{
	return ui->glWidget->gamepad ? (float)ui->glWidget->gamepad->axisLeftX() : 0.0f;
}

float MainWindow::gamepadAxisLeftY()
{
	return ui->glWidget->gamepad ? (float)ui->glWidget->gamepad->axisLeftY() : 0.0f;
}

float MainWindow::gamepadAxisRightX()
{
	return ui->glWidget->gamepad ? (float)ui->glWidget->gamepad->axisRightX() : 0.0f;
}

float MainWindow::gamepadAxisRightY()
{
	return ui->glWidget->gamepad ? (float)ui->glWidget->gamepad->axisRightY() : 0.0f;
}
#endif


bool MainWindow::supportsSharedGLContexts() const
{
#if defined(_WIN32)
	return true;
#else
	return false; // Not implemented yet for Mac and Linux
#endif
}


void* MainWindow::makeNewSharedGLContext()
{
#if defined(_WIN32)
	return (void*)ui->glWidget->makeNewSharedGLContext();
#else
	return nullptr;
#endif
}


void MainWindow::makeGLContextCurrent(void* context_)
{
#if defined(_WIN32)
	HWND hwnd = reinterpret_cast<HWND>(ui->glWidget->winId());
	HDC hdc = GetDC(hwnd);

	HGLRC handle = (HGLRC)context_;
	BOOL res = wglMakeCurrent(hdc, handle);
	assert(res != 0);
#endif
}


void* MainWindow::getID3D11Device() const
{
#if defined(_WIN32)
	return (void*)d3d_device.ptr;
#else
	return nullptr;
#endif
}


std::string MainWindow::showOpenFileDialog(const std::string& caption, const std::vector<FileTypeFilter>& file_type_filters, const std::string& settings_key, [[maybe_unused]] int file_picker_id)
{
	QString previous_file = "";

	QSettings local_settings("Glare Technologies", "Cyberspace");

	std::string filter; // e.g. "Images (*.png *.xpm *.jpg);;Text files (*.txt);;XML files (*.xml)"  (see https://doc.qt.io/qt-6/qfiledialog.html)
	for(size_t i=0; i<file_type_filters.size(); ++i)
	{
		const FileTypeFilter& f = file_type_filters[i];
		filter += f.description + " (";
		for(size_t z=0; z<f.file_types.size(); ++z)
		{
			filter += "*." + f.file_types[z];
			if(z + 1 < f.file_types.size())
				filter += " ";
		}
		filter += ")";
		if(i + 1 < file_type_filters.size())
			filter += ";;";
	}

	const QString file = QFileDialog::getOpenFileName(this, QtUtils::toQString(caption), previous_file, QtUtils::toQString(filter));

	if(!file.isNull())
		local_settings.setValue(QtUtils::toQString(settings_key), QtUtils::toQString(FileUtils::getDirectory(QtUtils::toIndString(file)))); // Store dir selected

	return QtUtils::toStdString(file);
}


// The mouse was double-clicked on a web-view object
void MainWindow::webViewMouseDoubleClicked(QMouseEvent* e)
{
	doObjectSelectionTraceForMouseEvent(e);
}


#if (QT_VERSION >= QT_VERSION_CHECK(6, 0, 0))
typedef qintptr NativeEventArgType;
#else
typedef long NativeEventArgType;
#endif


// Override nativeEvent() so we can handle WM_COPYDATA messages from other Substrata processes.
// See https://www.programmersought.com/article/216036067/
bool MainWindow::nativeEvent(const QByteArray& event_type, void* message, NativeEventArgType* result)
{
#if defined(_WIN32)
	if(event_type == "windows_generic_MSG")
	{
		MSG* msg = reinterpret_cast<MSG*>(message);

		if(msg->message == WM_COPYDATA)
		{
			COPYDATASTRUCT* copy_data = reinterpret_cast<COPYDATASTRUCT*>(msg->lParam);

			const std::string text_body((const char*)copy_data->lpData, (const char*)copy_data->lpData + copy_data->cbData);

			if(hasPrefix(text_body, "openSubURL:"))
			{
				const std::string url = eatPrefix(text_body, "openSubURL:");

				conPrint("Opening URL '" + url + "'...");

				try
				{
					URLParseResults parse_results = URLParser::parseURL(url);
		
					gui_client.connectToServer(parse_results);

					// Flash the taskbar icon, since the this window may not be visible.
					QApplication::alert(this);
				}
				catch(glare::Exception& e)
				{
					conPrint("Error parsing URL: " + e.what()); // TODO: show message box?
				}
			}
		}
	}
#endif

	return QWidget::nativeEvent(event_type, message, result); // Hand on to Qt processing
}


// If we receive a file-open event before the mainwindow has been created, (e.g. main_window is NULL), then store the url to use when the mainwindow is created.
// However if the mainwindow has already been created, call connectToServer on it.
// Note that this event will only be sent on Macs: "Note: This class is currently supported for macOS only."
// See https://www.programmersought.com/article/55521160114/ - "Use url scheme in mac os to evoke qt program and get startup parameters"
class OpenEventFilter : public QObject
{
public:
	OpenEventFilter() : main_window(NULL) {}

	virtual bool eventFilter(QObject* obj, QEvent* event)
	{
		if(event->type() == QEvent::FileOpen)
		{
			QFileOpenEvent* fileEvent = static_cast<QFileOpenEvent*>(event);
			if(!fileEvent->url().isEmpty())
			{
				const QString qurl = fileEvent->url().toString();

				if(main_window)
				{
					try
					{
						URLParseResults parse_results = URLParser::parseURL(QtUtils::toStdString(qurl));

						main_window->gui_client.connectToServer(parse_results);

						QApplication::alert(main_window); // Flash the taskbar icon, since the this window may not be visible.
					}
					catch(glare::Exception& e)
					{
						conPrint("Error parsing URL: " + e.what()); // TODO: show message box?
					}
				}
				else
					url = QtUtils::toStdString(qurl);
			}
			return true; // Should the event be filtered out, e.g. have we handled it?
		}
		else
		{
			return QObject::eventFilter(obj, event);
		}
	}

	MainWindow* main_window;
	std::string url;
};


class ThemeEventFilter : public QObject
{
public:
	virtual bool eventFilter(QObject* obj, QEvent* event)
	{
#if defined(_WIN32)
		if(event->type() == QEvent::Show && obj->isWidgetType())
		{
			QWidget* widget = static_cast<QWidget*>(obj);
			if(widget->isWindow())
				setNativeWindowsDarkTitleBar(widget, s_dark_mode_enabled);
		}
#endif

		return QObject::eventFilter(obj, event);
	}
};


// Enable bugsplat unless the DISABLE_BUGSPLAT env var is set to a non-zero value.
#ifdef BUGSPLAT_SUPPORT
static bool shouldEnableBugSplat()
{
	try
	{
		const std::string val = PlatformUtils::getEnvironmentVariable("DISABLE_BUGSPLAT");
		return val == "0";
	}
	catch(glare::Exception&)
	{
		return true;
	}
}
#endif

#ifndef FUZZING


static void qtMessageHandler(QtMsgType type, const QMessageLogContext& context, const QString& msg)
{
	std::string msgstr = QtUtils::toStdString(msg);
	std::string typestr;
	switch(type)
	{
	case QtDebugMsg:    typestr = "Debug";    break;
	case QtInfoMsg:     typestr = "Info";     break;
	case QtWarningMsg:  typestr = "Warning";  break;
	case QtCriticalMsg: typestr = "Critical"; break;
	case QtFatalMsg:    typestr = "Fatal";    break;
	default: break;
	}
	std::string context_str;
	if(context.file)
		context_str = " (" + std::string(context.file) + ":" + toString(context.line) + ", " + (context.function ? std::string(context.function) : "") + ")";
	else
		context_str = " (no location info)";

	const std::string formatted_msg = "Qt: " + typestr + ": " + msgstr + context_str;
	qt_debug_msgs.push_back(formatted_msg);
}


#ifdef BUGSPLAT_SUPPORT
static bool bugSplatExceptionCallback(UINT nCode, LPVOID lpVal1, LPVOID lpVal2)
{
	if(nCode == MDSCB_EXCEPTIONCODE)
	{
		// Flush the log file to ensure all buffered data is written to disk.
		if(log_file)
		{
			log_file->getFileStream() << (doubleToStringNDecimalPlaces(Clock::getTimeSinceInit(), 3) + " s:   Crash caught by BugSplat.");
			log_file->flush();
		}
	}
	return false; // Continue with default BugSplat handling
}
#endif


int main(int argc, char *argv[])
{
	ZoneScoped; // Tracy profiler

	MiniDmpSender* minidump_sender = nullptr;
#ifdef BUGSPLAT_SUPPORT
	if(shouldEnableBugSplat())
	{
		ZoneScopedN("Bugsplat initialization"); // Tracy profiler

		// BugSplat initialization.
		minidump_sender = new MiniDmpSender(
			L"Substrata", // database
			L"Substrata", // app
			StringUtils::UTF8ToPlatformUnicodeEncoding(cyberspace_version).c_str(), // version
			NULL, // app identifier
			MDSF_USEGUARDMEMORY | MDSF_LOGFILE | MDSF_PREVENTHIJACKING // flags
		);
		minidump_sender->setCallback(bugSplatExceptionCallback);

		// The following calls add support for collecting crashes for abort(), vectored exceptions, out of memory,
		// pure virtual function calls, and for invalid parameters for OS functions.
		// These calls should be used for each module that links with a separate copy of the CRT.
		SetGlobalCRTExceptionBehavior();
		SetPerThreadCRTExceptionBehavior(); // This call needed in each thread of your app
	}
#endif

	qInstallMessageHandler(qtMessageHandler); // Install our message handler.

	QLoggingCategory::setFilterRules("qt.gamepad=true"); // Enable logging of information from the Qt gamepad subsystem for now.

	QApplication::setAttribute(Qt::AA_UseDesktopOpenGL); // See https://forum.qt.io/topic/73255/qglwidget-blank-screen-on-different-computer/7

	//QtWebEngine::initialize();
	QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
//	QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
//	QCoreApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
//	QtWebEngineQuick::initialize();

	// Note that this is deliberately constructed outside of the try..catch block below, because QErrorMessage crashes when displayed if
	// GuiClientApplication has been destroyed. (stupid qt).
	GuiClientApplication app(argc, argv);
	s_system_palette = app.palette();
	s_default_style_name = QApplication::style()->objectName();

	{
		QSettings startup_settings("Glare Technologies", "Cyberspace");
		applyThemeFromSettings(startup_settings);
	}

	try
	{
		OpenEventFilter* open_even_filter = new OpenEventFilter();
		app.installEventFilter(open_even_filter);

		ThemeEventFilter* theme_event_filter = new ThemeEventFilter();
		app.installEventFilter(theme_event_filter);

#if defined(_WIN32)
		const bool com_init_success = WMFVideoReader::initialiseCOM();
#endif

		const std::string cyberspace_base_dir_path = PlatformUtils::getResourceDirectoryPath();

		GUIClient::staticInit(cyberspace_base_dir_path);

		const std::string appdata_path = PlatformUtils::getOrCreateAppDataDirectory("Cyberspace");

		try
		{
			log_file = new FileOutStream(appdata_path + "/log.txt", /*openmode=*/std::ios::out);

#ifdef BUGSPLAT_SUPPORT
			if(minidump_sender)
				minidump_sender->sendAdditionalFile(StringUtils::UTF8ToPlatformUnicodeEncoding(appdata_path + "/log.txt").c_str());
#endif
		}
		catch(glare::Exception& e)
		{
			conPrint("Failed to open log file for writing: " + e.what());
		}

#if defined(_WIN32)
		// Initialize the Media Foundation platform.
		WMFVideoReader::initialiseWMF();
#endif


		QDir::setCurrent(QtUtils::toQString(cyberspace_base_dir_path));
	
		conPrint("cyberspace_base_dir_path: " + cyberspace_base_dir_path);

		// Get a vector of the args.  Note that we will use app.arguments(), because it's the only way to get the args in Unicode in Qt.
		const QStringList arg_list = app.arguments();
		std::vector<std::string> args;
		for(int i = 0; i < arg_list.size(); ++i)
			args.push_back(QtUtils::toIndString(arg_list.at((int)i)));


		std::map<std::string, std::vector<ArgumentParser::ArgumentType> > syntax;
		syntax["--test"] = std::vector<ArgumentParser::ArgumentType>(); // Run unit tests
		syntax["-h"] = std::vector<ArgumentParser::ArgumentType>(1, ArgumentParser::ArgumentType_string); // Specify hostname to connect to
		syntax["-u"] = std::vector<ArgumentParser::ArgumentType>(1, ArgumentParser::ArgumentType_string); // Specify server URL to connect to
		syntax["-linku"] = std::vector<ArgumentParser::ArgumentType>(1, ArgumentParser::ArgumentType_string); // Specify server URL to connect to, when a user has clicked on a substrata URL hyperlink.
		syntax["--processanims"] = std::vector<ArgumentParser::ArgumentType>(); // Build animation data
		syntax["--screenshotslave"] = std::vector<ArgumentParser::ArgumentType>(); // Run GUI as a screenshot-taking slave.
		syntax["--testscreenshot"] = std::vector<ArgumentParser::ArgumentType>(); // Test screenshot taking
		syntax["--no_MDI"] = std::vector<ArgumentParser::ArgumentType>(); // Disable MDI in graphics engine
		syntax["--no_bindless"] = std::vector<ArgumentParser::ArgumentType>(); // Disable bindless textures in graphics engine
		syntax["--no_ssao"] = std::vector<ArgumentParser::ArgumentType>(); // Disable SSAO for this run, regardless of the saved setting
		syntax["--sun_angles"] = std::vector<ArgumentParser::ArgumentType>(2, ArgumentParser::ArgumentType_double); // Override the world's sun angles for this run.  Args: angle from vertical, azimuth angle (degrees), as for the sun_vert_angle and sun_azimuth_angle URL parameters.
		syntax["--use_temp_resources_db"] = std::vector<ArgumentParser::ArgumentType>(); // Use a temporary, fresh resource database.  For testing.
		// Measure the GPU time of each render pass from a fixed camera, write a report to a file, then exit.  Args: output path, x, y, z, heading, pitch (see CameraController).
		syntax["--measure_gpu_times"] = { ArgumentParser::ArgumentType_string, ArgumentParser::ArgumentType_double, ArgumentParser::ArgumentType_double, ArgumentParser::ArgumentType_double,
			ArgumentParser::ArgumentType_double, ArgumentParser::ArgumentType_double };
		syntax["--measure_frames"] = std::vector<ArgumentParser::ArgumentType>(1, ArgumentParser::ArgumentType_int); // Number of frames for --measure_gpu_times to measure.  Default 300.
		// Shader A/B mode for --measure_gpu_times.  Args: target shader file path, variant A file path, variant B file path.  See GPUTimeMeasurement::setShaderAB().
		syntax["--ab_shader"] = std::vector<ArgumentParser::ArgumentType>(3, ArgumentParser::ArgumentType_string);
		syntax["--ab_rounds"] = std::vector<ArgumentParser::ArgumentType>(1, ArgumentParser::ArgumentType_int); // Number of samples of each variant for --ab_shader.  Default 3.
		syntax["--window_size"] = std::vector<ArgumentParser::ArgumentType>(2, ArgumentParser::ArgumentType_int); // Size of the 3D view in physical pixels (width, height), for this run only.

		if(args.size() == 3 && args[1] == "-NSDocumentRevisionsDebugMode")
			args.resize(1); // This is some XCode debugging rubbish, remove it

		ArgumentParser parsed_args(args, syntax);

		if(parsed_args.isArgPresent("--test"))
		{
			TestSuite::test();
			return 0;
		}

		// Build .subanim processed animation files from animation GLBs.
		if(parsed_args.isArgPresent("--processanims"))
		{
			AvatarGraphics::processAnimationData();
			return 0;
		}


		//std::string server_hostname = "substrata.info";
		//std::string server_userpath = "";
		std::string server_URL = "sub://substrata.info";
		bool server_URL_explicitly_specified = false;

		if(parsed_args.isArgPresent("-h"))
		{
			server_URL = "sub://" + parsed_args.getArgStringValue("-h");
			server_URL_explicitly_specified = true;
		}
			//server_hostname = parsed_args.getArgStringValue("-h");
		if(parsed_args.isArgPresent("-u"))
		{
			server_URL = parsed_args.getArgStringValue("-u");
			server_URL_explicitly_specified = true;
			//const std::string URL = parsed_args.getArgStringValue("-u");
			//try
			//{
			//	URLParseResults parse_res = URLParser::parseURL(URL);

			//	server_hostname = parse_res.hostname;
			//	server_userpath = parse_res.userpath;
			//}
			//catch(glare::Exception& e) // Handle URL parse failure
			//{
			//	QMessageBox msgBox;
			//	msgBox.setText(QtUtils::toQString(e.what()));
			//	msgBox.exec();
			//	return 1;
			//}
		}
		else if(parsed_args.isArgPresent("-linku"))
		{
#if defined(_WIN32)
			// If we already have a Substrata application open on this computer, we want to tell that one to go to the URL, instead of opening another Substrata.
			// Search for an already existing Window called "Substrata vx.y"
			// If it exists, send a Windows message to that process, telling it to open the URL, and return from this process.
			// TODO: work out how to do this on Mac and Linux, if it's needed.
			const std::string target_window_title = computeWindowTitle();
			const HWND target_hwnd = ::FindWindowA(NULL, target_window_title.c_str());
			if(target_hwnd != 0)
			{
				const std::string msg_body = "openSubURL:" + parsed_args.getArgStringValue("-linku");

				COPYDATASTRUCT copy_data;
				copy_data.dwData = 0;
				copy_data.cbData = (DWORD)msg_body.size(); // The size, in bytes, of the data pointed to by the lpData member.
				copy_data.lpData = (void*)msg_body.data(); // The data to be passed to the receiving application

				SendMessage(target_hwnd,
					WM_COPYDATA,
					NULL,
					(LPARAM)&copy_data
				);
				return 0;
			}
			else
			{
				server_URL = parsed_args.getArgStringValue("-linku");
				server_URL_explicitly_specified = true;
			}
#else
			server_URL = parsed_args.getArgStringValue("-linku");
			server_URL_explicitly_specified = true;
#endif
		}

		if(!open_even_filter->url.empty())
		{
			// If we have received a url from a file-open event on Mac:
			server_URL = open_even_filter->url; // Use it
			server_URL_explicitly_specified = true;
		}


		int app_exec_res;
		{ // Scope of MainWindow mw.

			// We want to call connectToServer as quickly as possible to hide the latency of setting up the TLS connection to the server.
			// So do the bare minimum of initialisation, call connectToServer, then do the reset (setting up UI etc.)

			MainWindow mw(cyberspace_base_dir_path, appdata_path, parsed_args);
			mw.minidump_sender = minidump_sender;

			// If the user didn't explicitly specify a URL (e.g. on the command line), and there is a valid start location URL setting, use it.
			if(!server_URL_explicitly_specified)
			{
				const std::string start_loc_URL_setting = QtUtils::toStdString(mw.settings->value(MainOptionsDialog::startLocationURLKey()).toString());
				if(!start_loc_URL_setting.empty())
					server_URL = start_loc_URL_setting;
			}

			try
			{
				URLParseResults parse_results = URLParser::parseURL(server_URL);

				mw.gui_client.connectToServer(parse_results);
			}
			catch(glare::Exception& e)
			{
				QtUtils::showErrorMessageDialog(e.what(), &mw);
			}

			// Do rest of initialisation now we have called connectToServer().
			mw.gui_client.postConnectInitialise();

			bool enable_CEF = true;
			try
			{
				const std::string val = PlatformUtils::getEnvironmentVariable("SUBSTRATA_ENABLE_CEF");
				if(toLowerCase(val) == "false")
					enable_CEF = false;
			}
			catch(glare::Exception& )
			{}

			if(enable_CEF)
				CEF::initialiseCEF(cyberspace_base_dir_path, appdata_path);

			open_even_filter->main_window = &mw;

			if(parsed_args.isArgPresent("--screenshotslave"))
				mw.run_as_screenshot_slave = true;

			if(parsed_args.isArgPresent("--testscreenshot"))
				mw.test_screenshot_taking = true;

			if(parsed_args.isArgPresent("--measure_gpu_times"))
			{
				const int num_frames = parsed_args.isArgPresent("--measure_frames") ? parsed_args.getArgIntValue("--measure_frames") : 300;
				if(num_frames < 1)
					throw glare::Exception("--measure_frames must be at least 1.");

				mw.gpu_time_measurement.set(new GPUTimeMeasurement(
					parsed_args.getArgStringValue("--measure_gpu_times", 0),
					/*cam pos=*/Vec3d(parsed_args.getArgDoubleValue("--measure_gpu_times", 1), parsed_args.getArgDoubleValue("--measure_gpu_times", 2), parsed_args.getArgDoubleValue("--measure_gpu_times", 3)),
					/*cam angles=*/Vec3d(parsed_args.getArgDoubleValue("--measure_gpu_times", 4), parsed_args.getArgDoubleValue("--measure_gpu_times", 5), /*roll=*/0),
					num_frames
				));

				if(parsed_args.isArgPresent("--ab_shader"))
					mw.gpu_time_measurement->setShaderAB(parsed_args.getArgStringValue("--ab_shader", 0), parsed_args.getArgStringValue("--ab_shader", 1), parsed_args.getArgStringValue("--ab_shader", 2),
						/*num rounds=*/parsed_args.isArgPresent("--ab_rounds") ? parsed_args.getArgIntValue("--ab_rounds") : 3);
			}

			// Needs to be done before initialiseUI(), which constructs the GlWidget.
			// Vsync is always off for --measure_gpu_times, so that the wall-clock frame time is how long a frame actually takes, and the GPU isn't left waiting on vsync.
			GlWidget::setVSyncEnabled(!parsed_args.isArgPresent("--measure_gpu_times") && mw.settings->value(MainOptionsDialog::VSyncKey(), /*default val=*/true).toBool());

			mw.initialiseUI();

			if(!enable_CEF)
				mw.logMessage("!!!!! Disallowing CEF usage due to SUBSTRATA_ENABLE_CEF env var being set to false !!!!!");
			else
			{
				if(CEF::initialisationFailed())
					mw.logMessage("CEF initialisation failed: " + CEF::getInitialisationFailureErrorString()); // Log CEF initialisation failure now that mw.log_window has been created.
				else
					mw.logMessage("CEF initialised successfully.");
			}

			mw.show(); // Calls glWidget->initializeGL() which initialises OpenGLEngine.
			applyThemeFromSettings(*mw.settings); // Re-apply now that native windows exist, so title bar color updates on Windows.

			if(parsed_args.isArgPresent("--window_size"))
			{
				const int gl_w = parsed_args.getArgIntValue("--window_size", 0);
				const int gl_h = parsed_args.getArgIntValue("--window_size", 1);
				if(gl_w < 16 || gl_h < 16)
					throw glare::Exception("--window_size must be at least 16 x 16.");

				// Put the window on the primary screen, wherever it was last time, so that runs are comparable.  Keep it to the one screen: spanning two makes the
				// compositor do extra work, and they may have different pixel ratios.
				if(mw.isMaximized() || mw.isFullScreen())
					mw.showNormal();
				mw.hideAllDockWidgets(); // So the window is just the 3D view (plus menu, toolbar and status bar), and fits on the screen.  Not saved, see window_size_from_command_line.
				mw.layout()->activate(); // Lay out again now, so the size of the non-3D-view parts below doesn't include the hidden dock widgets.
				const QScreen* screen = QApplication::primaryScreen();
				const QRect screen_rect = screen->availableGeometry();
				mw.move(screen_rect.topLeft());

				// Size the main window so that the 3D view comes out at the requested size.  Qt sizes are in logical pixels, so convert using the screen's device pixel ratio.
				const double dpr = screen->devicePixelRatio();
				const QSize gl_logical_size((int)std::lround(gl_w / dpr), (int)std::lround(gl_h / dpr));
				const QSize non_gl_size = mw.size() - mw.ui->glWidget->size(); // Space taken by docks, toolbars, status bar etc.
				mw.resize(gl_logical_size + non_gl_size);

				// The other widgets don't always keep their size when the window is resized, so correct for any difference.
				mw.layout()->activate();
				mw.resize(mw.size() + (gl_logical_size - mw.ui->glWidget->size()));
				if(mw.frameGeometry().width() > screen_rect.width() || mw.frameGeometry().height() > screen_rect.height())
					conPrint("Warning: --window_size " + toString(gl_w) + " x " + toString(gl_h) + " doesn't fit on the screen, so the window will run off it.");

				mw.window_size_from_command_line = true;
			}

			mw.raise();

			if(!mw.ui->glWidget->opengl_engine->initSucceeded())
			{
				const std::string msg = "OpenGL engine initialisation failed: " + mw.ui->glWidget->opengl_engine->getInitialisationErrorMsg();
				
				mw.logMessage(msg);
				
				QtUtils::showErrorMessageDialog(msg, &mw);
				return 1;
			}
			mw.opengl_engine = mw.ui->glWidget->opengl_engine;
			mw.gui_client.opengl_engine = mw.opengl_engine;

			mw.gui_client.cam_controller.setFirstAndThirdPersonPositions(Vec3d(0,0,4.7));
			mw.ui->glWidget->setCameraController(&mw.gui_client.cam_controller);


			mw.afterGLInitInitialise();


			app_exec_res = app.exec();

			open_even_filter->main_window = NULL;
		} // End scope of MainWindow mw

#if defined(_WIN32)
		WMFVideoReader::shutdownWMF();
#endif

		delete log_file;
		log_file = nullptr;
		
		GUIClient::staticShutdown();

#if defined(_WIN32)
		if(com_init_success) WMFVideoReader::shutdownCOM();
#endif

		return app_exec_res;
	}
	catch(Indigo::IndigoException& e)
	{
		// Show error
		conPrint(toStdString(e.what()));
		QErrorMessage m;
		m.showMessage(QtUtils::toQString(e.what()));
		m.exec();
		return 1;
	}
	catch(glare::Exception& e)
	{
		// Show error
		conPrint(e.what());
		QErrorMessage m;
		m.showMessage(QtUtils::toQString(e.what()));
		m.exec();
		return 1;
	}
}


#endif // End #ifndef FUZZING
