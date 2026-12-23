/*=====================================================================
SDLClient.cpp
-------------
Copyright Glare Technologies Limited 2024 -
=====================================================================*/


#include "GUIClient.h"
#include "SDLUIInterface.h"
#if EMSCRIPTEN
#include <settings/EmscriptenSettingsStore.h>
#else
#include <settings/RegistrySettingsStore.h>
#include <settings/XMLSettingsStore.h>
#endif
#include "TestSuite.h"
#include "URLParser.h"
#include "ModelLoading.h"
#include "ImGUIDrawing.h"
#include "CEF.h"
#include "../shared/URLUtils.h"
#include <maths/GeometrySampling.h>
#include <graphics/FormatDecoderGLTF.h>
#include <graphics/MeshSimplification.h>
#include <graphics/TextRenderer.h>
#include <graphics/EXRDecoder.h>
#include <opengl/OpenGLEngine.h>
#include <opengl/TransformGizmo.h>
#include <opengl/RenderStatsWidget.h>
#include <opengl/GLMeshBuilding.h>
#include <opengl/ui/GLUILineEdit.h>
#include <indigo/TextureServer.h>
#include <opengl/MeshPrimitiveBuilding.h>
#include <utils/Exception.h>
#include <utils/Clock.h>
#include <utils/StandardPrintOutput.h>
#include <utils/IncludeWindows.h>
#include <utils/PlatformUtils.h>
#include <utils/FileUtils.h>
#include <utils/ConPrint.h>
#include <utils/Parser.h>
#include <utils/StringUtils.h>
#include <utils/LimitedAllocator.h>
#include <utils/ComObHandle.h>
#include <utils/FileInStream.h>
#include <networking/URL.h>
#include <webserver/Escaping.h>
#include <direct3d/Direct3DUtils.h>
#include <GL/gl3w.h>
#include <SDL_opengl.h>
#include <SDL.h>
#include <backends/imgui_impl_opengl3.h>
#include <backends/imgui_impl_sdl2.h>
#include <imgui_internal.h>
#include <string>
#if EMSCRIPTEN
#include <emscripten.h>
#include <emscripten/html5.h>
#include <unistd.h>
#include "emscripten_browser_clipboard.h"
#endif
#include <tracy/Tracy.hpp>
#include <tracy/TracyOpenGL.hpp>
#ifdef _WIN32
#include <d3d11.h>
#include <d3d11_4.h>
#include <mfobjects.h>
#endif


// If we are building on Windows, and we are not in Release mode (e.g. BUILD_TESTS is enabled), then make sure the console window is shown.
// Unfortunately the console window does not stay open if no breakpoint is hit.  The only way I know of fixing this is to manually set the 
// subsystem in the VS project settings (Linker > System > SubSystem)
#if defined(_WIN32) && defined(BUILD_TESTS)
#pragma comment(linker, "/SUBSYSTEM:CONSOLE")
#endif

#if !defined(EMSCRIPTEN)
#define EM_BOOL bool
#endif

static void doOneMainLoopIter();


GUIClient* gui_client = NULL;
static glare::TaskManager* main_task_manager = nullptr;
static glare::TaskManager* high_priority_task_manager = nullptr;
#if defined(EMSCRIPTEN)
static size_t target_main_task_manager_num_threads = 0;
static size_t target_high_priority_task_manager_num_threads = 0;
static size_t target_loader_task_manager_num_threads = 0;
#endif


static GLUILineEdit* getKeyboardFocusLineEdit()
{
	if(!gui_client || !gui_client->gl_ui)
		return NULL;
	return dynamic_cast<GLUILineEdit*>(gui_client->gl_ui->getKeyboardFocusWidget().ptr());
}


#if EMSCRIPTEN
// Mobile browsers only show their virtual keyboard while an HTML input element has focus.  So while a GLUILineEdit has
// keyboard focus from a touch, show an HTML text input at the top of the page (where the keyboard won't cover it), and
// copy its value to the line edit as it changes.  See virtualKeyboardTextChanged() etc. below.
EM_JS(void, showVirtualKeyboard, (const char* initial_text), {
	var input = document.getElementById('virtual_keyboard_input');
	if(!input)
	{
		input = document.createElement('input');
		input.id = 'virtual_keyboard_input';
		input.type = 'text';
		input.enterKeyHint = 'send'; // Label for the keyboard's enter key.  Android defaults to 'Go' for an input that isn't in a form.
		input.style.cssText = 'position: fixed; left: 0; top: 0; width: 100%; box-sizing: border-box; padding: 8px; font-size: 16px; z-index: 1000; display: none;'; // A font size of at least 16px stops iOS zooming in on focus.

		input.addEventListener('input', function(event) {
			Module.ccall('virtualKeyboardTextChanged', null, ['string'], [input.value]);
		});

		input.addEventListener('keydown', function(event) {
			if(event.key == 'Enter')
			{
				event.preventDefault();
				Module._virtualKeyboardEnterPressed();
				input.blur();
			}
			event.stopPropagation(); // Keep these away from window-level key listeners, such as the Ctrl+V one in main().  (SDL itself listens on the canvas, see SDL_HINT_EMSCRIPTEN_KEYBOARD_ELEMENT.)
		});
		input.addEventListener('keyup',    function(event) { event.stopPropagation(); });
		input.addEventListener('keypress', function(event) { event.stopPropagation(); });

		// When the input loses focus (keyboard dismissed, or a tap elsewhere), hide it and remove keyboard focus from the line edit,
		// so that tapping the line edit again shows the input again.
		input.addEventListener('blur', function(event) {
			input.style.display = 'none';
			window.scrollTo(0, 0); // Undo any scrolling the browser did to show the input above the keyboard.
			Module._virtualKeyboardHidden();
		});

		document.body.appendChild(input);
	}
	input.value = UTF8ToString(initial_text);
	input.style.display = 'block';
	input.focus({ preventScroll: true }); // Don't scroll the page to show the input, it's at the top where the keyboard won't cover it.
	input.setSelectionRange(input.value.length, input.value.length);
});

// Returns true if the primary pointing device is a finger, e.g. on phones and tablets.
EM_JS(bool, primaryPointerIsCoarse, (), {
	return window.matchMedia('(pointer: coarse)').matches;
});

EM_JS(void, hideVirtualKeyboard, (), {
	var input = document.getElementById('virtual_keyboard_input');
	if(input)
		input.blur(); // The blur listener hides it.
});
#endif


class SDLClientGLUICallbacks : public GLUICallbacks
{
public:
	SDLClientGLUICallbacks() : sys_cursor_arrow(NULL), sys_cursor_Ibeam(NULL) {}

	virtual void startTextInput()
	{
		//conPrint("startTextInput");
		SDL_StartTextInput();
#if EMSCRIPTEN
		// Called when keyboard focus moves to a widget.  Only line edits take text, other widgets (e.g. drop-down lists) take keyboard focus for arrow keys etc.
		GLUILineEdit* line_edit = getKeyboardFocusLineEdit();
		if(line_edit && gui_client->last_input_was_touch)
			showVirtualKeyboard(line_edit->getText().c_str());
		else
			hideVirtualKeyboard();
#endif
	}

	virtual void stopTextInput()
	{
		//conPrint("stopTextInput");
		SDL_StopTextInput();
#if EMSCRIPTEN
		hideVirtualKeyboard();
#endif
	}

	virtual void setMouseCursor(MouseCursor cursor)
	{
		//conPrint("setMouseCursor");
		if(cursor == MouseCursor_Arrow)
		{
			if(!sys_cursor_arrow)
				sys_cursor_arrow = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_ARROW);
			SDL_SetCursor(sys_cursor_arrow);
		}
		else if(cursor == MouseCursor_IBeam)
		{
			if(!sys_cursor_Ibeam)
				sys_cursor_Ibeam = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_IBEAM);
			SDL_SetCursor(sys_cursor_Ibeam);
		}
		else
			assert(0);
	}

	SDL_Cursor* sys_cursor_arrow;
	SDL_Cursor* sys_cursor_Ibeam;
};


static void setGLAttribute(SDL_GLattr attr, int value)
{
	const int result = SDL_GL_SetAttribute(attr, value);
	if(result != 0)
	{
		const char* err = SDL_GetError();
		throw glare::Exception("Failed to set OpenGL attribute: " + (err ? std::string(err) : "[Unknown]"));
	}
}


Reference<OpenGLEngine> opengl_engine;

Timer* timer;
Timer* time_since_last_frame;
Timer* stats_timer;
Timer* mem_usage_sampling_timer;
Timer* last_update_URL_timer;
int num_frames = 0;
bool reset = false;
double fps = 0;
bool wireframes = false;

#if defined(_WIN32)
ComObHandle<ID3D11Device> d3d_device;
ComObHandle<IMFDXGIDeviceManager> device_manager;
#endif

SDL_Window* win;
SDL_GLContext gl_context;

float sun_phi = 1.f;
float sun_theta = Maths::pi<float>() / 4;

StandardPrintOutput print_output;
bool quit = false;

SDLUIInterface* sdl_ui_interface = NULL;

Vec2i mouse_move_origin(0, 0);

static std::vector<float> mem_usage_values;

static bool show_imgui_info_window = false;

Reference<RenderStatsWidget> CPU_render_stats_widget;
Reference<RenderStatsWidget> GPU_render_stats_widget;


static double cur_canvas_css_W = 800; // Current device-independent pixel width.  Canvas element css width in WebGL.
static double cur_canvas_css_H = 800;

#if EMSCRIPTEN

// Define getLocationHost() function
EM_JS(char*, getLocationHost, (), {
	return stringToNewUTF8(window.location.host);
});

// Define getLocationPathname() function
EM_JS(char*, getLocationPathname, (), {
	return stringToNewUTF8(window.location.pathname);
});

// Define getLocationSearch() function
// Get the ?a=b part of the URL (see https://developer.mozilla.org/en-US/docs/Web/API/Location)
EM_JS(char*, getLocationSearch, (), {
	return stringToNewUTF8(window.location.search);
});

// Define updateURL(const char* new_URL) function
EM_JS(void, updateURL, (const char* new_URL), {
	history.replaceState(null, "",  UTF8ToString(new_URL)); // See https://developer.mozilla.org/en-US/docs/Web/API/History/replaceState
});

// Define getUserAgentString() function
EM_JS(char*, getUserAgentString, (), {
	return stringToNewUTF8(window.navigator.userAgent);
});

// From https://groups.google.com/g/angleproject/c/0ZuTYrgaXYw/m/UNdsgYLLCgAJ
EM_JS(char*, getTranslatedShaderSource, (int32_t nm), {
	var ext = GLctx.getExtension('WEBGL_debug_shaders');
	if (ext) {
		if (GL.shaders[nm]) {
			var jsString = ext.getTranslatedShaderSource(GL.shaders[nm]);
			var lengthBytes = lengthBytesUTF8(jsString) + 1;
			var stringOnWasmHeap = _malloc(lengthBytes);
			stringToUTF8(jsString, stringOnWasmHeap, lengthBytes);
			return stringOnWasmHeap;
		}
		else {
			return 0;
		}
	}
	else {
		return 0;
	}
});

#endif


int main(int argc, char** argv)
{
	try
	{
#if defined(EMSCRIPTEN)
		const std::string base_dir = "";
#else
		const std::string base_dir = PlatformUtils::getResourceDirectoryPath();
#endif

		GUIClient::staticInit(base_dir);


		std::map<std::string, std::vector<ArgumentParser::ArgumentType> > syntax;
		syntax["--test"] = std::vector<ArgumentParser::ArgumentType>(); // Run unit tests
		syntax["-h"] = std::vector<ArgumentParser::ArgumentType>(1, ArgumentParser::ArgumentType_string); // Specify hostname to connect to
		syntax["-u"] = std::vector<ArgumentParser::ArgumentType>(1, ArgumentParser::ArgumentType_string); // Specify server URL to connect to
		syntax["-linku"] = std::vector<ArgumentParser::ArgumentType>(1, ArgumentParser::ArgumentType_string); // Specify server URL to connect to, when a user has clicked on a substrata URL hyperlink.
		syntax["--extractanims"] = std::vector<ArgumentParser::ArgumentType>(2, ArgumentParser::ArgumentType_string); // Extract animation data
		syntax["--screenshotslave"] = std::vector<ArgumentParser::ArgumentType>(); // Run GUI as a screenshot-taking slave.
		syntax["--testscreenshot"] = std::vector<ArgumentParser::ArgumentType>(); // Test screenshot taking
		syntax["--no_MDI"] = std::vector<ArgumentParser::ArgumentType>(); // Disable MDI in graphics engine
		syntax["--no_bindless"] = std::vector<ArgumentParser::ArgumentType>(); // Disable bindless textures in graphics engine
		syntax["--low_memory"] = std::vector<ArgumentParser::ArgumentType>(); // Enable low memory mode (same as mobile/iPad)

		std::vector<std::string> args;
		for(int i=0; i<argc; ++i)
			args.push_back(argv[i]);

		if(args.size() == 3 && args[1] == "-NSDocumentRevisionsDebugMode")
			args.resize(1); // This is some XCode debugging rubbish, remove it

		ArgumentParser parsed_args(args, syntax);

#if !defined(EMSCRIPTEN)
		if(parsed_args.isArgPresent("--test"))
		{
			TestSuite::test();
			return 0;
		}
#endif


		// NOTE: this code is also in MainWindow.cpp
#if defined(_WIN32)
		const std::string font_path       = PlatformUtils::getFontsDirPath() + "/Segoeui.ttf"; // SegoeUI is shipped with Windows 7 onwards: https://learn.microsoft.com/en-us/typography/fonts/windows_7_font_list
		const std::string emoji_font_path = PlatformUtils::getFontsDirPath() + "/Seguiemj.ttf";
#elif defined(__APPLE__)
		const std::string font_path       = "/System/Library/Fonts/SFNS.ttf";
		const std::string emoji_font_path = "/System/Library/Fonts/SFNS.ttf";
#else
		// Linux:
		const std::string font_path       = base_dir + "/data/resources/TruenoLight-E2pg.otf";
		const std::string emoji_font_path = base_dir + "/data/resources/TruenoLight-E2pg.otf"; 
#endif

		TextRendererRef text_renderer = new TextRenderer();

		TextRendererFontFaceSizeSetRef fonts       = new TextRendererFontFaceSizeSet(text_renderer, font_path);
		TextRendererFontFaceSizeSetRef emoji_fonts = new TextRendererFontFaceSizeSet(text_renderer, emoji_font_path);


		timer = new Timer();
		time_since_last_frame = new Timer();
		stats_timer = new Timer();
		mem_usage_sampling_timer = new Timer();
		last_update_URL_timer = new Timer();

		const std::string appdata_path = PlatformUtils::getOrCreateAppDataDirectory("Cyberspace");

#if EMSCRIPTEN
		Reference<EmscriptenSettingsStore> settings_store = new EmscriptenSettingsStore();
#elif defined(_WIN32)
		Reference<RegistrySettingsStore> settings_store = new RegistrySettingsStore("Glare Technologies", "Cyberspace");
#else
		Reference<XMLSettingsStore> settings_store = new XMLSettingsStore(appdata_path + "/settings_store.xml");
#endif
		


#if EMSCRIPTEN
		const double device_pixel_ratio = emscripten_get_device_pixel_ratio();
#else
		const double device_pixel_ratio = 1.0;
#endif
		printVar(device_pixel_ratio);


		//=========================== Init SDL and OpenGL ================================
		SDL_SetHint(SDL_HINT_EMSCRIPTEN_KEYBOARD_ELEMENT, "#canvas"); // Target the canvas element

		if(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0)
			throw glare::Exception("SDL_Init Error: " + std::string(SDL_GetError()));


		// Set GL attributes, needs to be done before window creation.
#if EMSCRIPTEN
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
		setGLAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);

		SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8); // Enable alpha channel for video alpha cutout

#elif defined(__APPLE__)
		setGLAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4); // We need to request a specific version for a core profile.
		setGLAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
		setGLAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
#else
		setGLAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4); // We need to request a specific version for a core profile.
		setGLAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 6);
		setGLAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
#endif

#if EMSCRIPTEN
		// Parse URL query params early so ?low_memory=1 / ?low_memory=0 can override low_memory_mode before GL/engine init.
		URLParseResults early_url_parse_results;
		{
			char* search_str = getLocationSearch();
			const std::string search(search_str);
			free(search_str);
			if(search.size() >= 1)
			{
				try
				{
					const std::map<std::string, std::string> queries = URL::parseQuery(search.substr(1));
					URLParser::processQueryKeyValues(queries, early_url_parse_results);
				}
				catch(glare::Exception& e)
				{
					conPrint("Warning: error parsing URL query params: " + e.what());
				}
			}
		}

		// device_pixel_ratio > 1 is probably a mobile device
		bool low_memory_mode = device_pixel_ratio > 1.0;
		if(early_url_parse_results.parsed_low_memory)
			low_memory_mode = early_url_parse_results.low_memory;
		conPrint("Using low memory mode: " + boolToString(low_memory_mode) + (early_url_parse_results.parsed_low_memory ? " (from URL query param)" : " (from device_pixel_ratio > 1.0)"));
#else
		const bool low_memory_mode = parsed_args.isArgPresent("--low_memory");
		conPrint("Using low memory mode: " + boolToString(low_memory_mode));
#endif


#if EMSCRIPTEN
		// In theory, since we are not doing hi dpi rendering, we can have MSAA on.
		// However MSAA causes iPad to give context lost errors, so just disable if device_pixel_ratio != 1.
		const bool use_MSAA = !low_memory_mode;
#else
		const bool use_MSAA = settings_store->getBoolValue("setting/MSAA", /*default value=*/true);
#endif
		conPrint("Using MSAA: " + boolToString(use_MSAA));
		if(use_MSAA)
		{
			setGLAttribute(SDL_GL_MULTISAMPLEBUFFERS, 1); // Enable MULTISAMPLE
			setGLAttribute(SDL_GL_MULTISAMPLESAMPLES, 4);
		}
		else
		{
			setGLAttribute(SDL_GL_MULTISAMPLEBUFFERS, 0); // Disable MULTISAMPLE
			setGLAttribute(SDL_GL_MULTISAMPLESAMPLES, 0);
		}

		int primary_W = 1800;
		int primary_H = 1100;

#if EMSCRIPTEN
		// This seems to return the canvas width and height before it is properly sized to the full window width (e.g. is 300x150px), so don't bother calling it.
		// emscripten_get_canvas_element_size("#canvas", &primary_W, &primary_H);
		
		primary_W = 256; // Use small resolution in case these values are used, in which case we don't want to allocate a massive buffer that then gets thrown away.
		primary_H = 256;
#endif

#if EMSCRIPTEN
		const char* window_name = "Substrata Web Client"; // Seems to get used for the web page title
#else
		const char* window_name = "Substrata SDL Client";
#endif
		// SDL_WINDOW_ALLOW_HIGHDPI results in 1:1 drawable (viewport) pixels to device/hardware pixels.
		// This is too high res for mobile - rendering is too slow.  So just leave it off for now.
		win = SDL_CreateWindow(window_name, 600, 100, primary_W, primary_H, SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE);
		if(win == nullptr)
			throw glare::Exception("SDL_CreateWindow Error: " + std::string(SDL_GetError()));

		cur_canvas_css_W = primary_W;
		cur_canvas_css_H = primary_H;

#if EMSCRIPTEN
		EmscriptenWebGLContextAttributes attrs;
		emscripten_webgl_init_context_attributes(&attrs);

		attrs.premultipliedAlpha = EM_FALSE; // Disable premultiplied alpha, to get desired blending behaviour for our alpha=0 cutout regions for video playing on web.
		attrs.powerPreference = EM_WEBGL_POWER_PREFERENCE_HIGH_PERFORMANCE; // This is required, otherwise we get a "WebGL: lost context" error on iPad.

		EMSCRIPTEN_WEBGL_CONTEXT_HANDLE ctx = emscripten_webgl_create_context("canvas", &attrs);
		if(ctx == 0)
			throw glare::Exception("emscripten_webgl_create_context failed.");

		emscripten_webgl_make_context_current(ctx);
		//gl_context = (SDL_GLContext)ctx;
		//SDL_GL_MakeCurrent(win, gl_context);

		gl_context = SDL_GL_CreateContext(win);
		if(!gl_context)
			throw glare::Exception("OpenGL context could not be created! SDL Error: " + std::string(SDL_GetError()));
#else
		gl_context = SDL_GL_CreateContext(win);
		if(!gl_context)
			throw glare::Exception("OpenGL context could not be created! SDL Error: " + std::string(SDL_GetError()));
#endif


#if !EMSCRIPTEN
		if(!settings_store->getBoolValue("setting/vsync", /*default value=*/true))
			SDL_GL_SetSwapInterval(0); // Disable Vsync
#endif

		//SDL_SetHint("SDL_HINT_MOUSE_RELATIVE_WARP_MOTION", "true");


		SDL_GameController* game_controller = nullptr;
		if(SDL_NumJoysticks() < 1)
		{
			conPrint("No joysticks / gamepads connected!\n");
		}
		else
		{
			// Load joystick
			game_controller = SDL_GameControllerOpen(/*device index=*/0);
			if(game_controller == nullptr)
				conPrint("Warning: Unable to open game controller! SDL Error: " + std::string(SDL_GetError()));
		}


#if !defined(EMSCRIPTEN)
		gl3wInit();
#endif

		// Create main task manager.
		// This is for doing work like texture compression and EXR loading, that will be created by LoadTextureTasks etc.
		// Alloc these on the heap as Emscripten may have issues with stack-allocated objects before the emscripten_set_main_loop() call.
#if defined(EMSCRIPTEN)
		// Start with <= 2 threads per task manager so all startup threads fit in PTHREAD_POOL_SIZE=9.
		// In normal (non-low-memory) mode, doOneMainLoopIter() adds threads up to the target counts below once the main loop is running.
		const size_t main_task_manager_num_threads = myClamp<size_t>(PlatformUtils::getNumLogicalProcessors(), 1, 2);
		target_main_task_manager_num_threads = myClamp<size_t>(PlatformUtils::getNumLogicalProcessors(), 1, low_memory_mode ? 2 : 8);
		target_loader_task_manager_num_threads = myClamp<size_t>(PlatformUtils::getNumLogicalProcessors() / 2, 1, low_memory_mode ? 2 : 8);
#else
		const size_t main_task_manager_num_threads = myClamp<size_t>(PlatformUtils::getNumLogicalProcessors(), 1, 512);
#endif
		main_task_manager = new glare::TaskManager("main task manager", main_task_manager_num_threads);
		main_task_manager->setThreadPriorities(MyThread::Priority_Lowest);


		// Create high-priority task manager.
		// For short, processor intensive tasks that the main thread depends on, such as computing animation data for the current frame, or executing Jolt physics tasks.
#if defined(EMSCRIPTEN)
		const size_t high_priority_task_manager_num_threads = myClamp<size_t>(PlatformUtils::getNumLogicalProcessors(), 1, 2);
		target_high_priority_task_manager_num_threads = myClamp<size_t>(PlatformUtils::getNumLogicalProcessors(), 1, low_memory_mode ? 2 : 8);
#else
		const size_t high_priority_task_manager_num_threads = myClamp<size_t>(PlatformUtils::getNumLogicalProcessors(), 1, 512);
#endif
		high_priority_task_manager = new glare::TaskManager("high_priority_task_manager", high_priority_task_manager_num_threads);


		//Reference<glare::Allocator> mem_allocator = new glare::GeneralMemAllocator(/*arena_size_B=*/2 * 1024 * 1024 * 1024ull);
		Reference<glare::Allocator> mem_allocator = new glare::MallocAllocator();
		Reference<glare::Allocator> worker_allocator = new glare::LimitedAllocator(/*max_size_B=*/low_memory_mode ? (256 * 1024 * 1024ull) : (512 * 1024 * 1024ull));
		//Reference<glare::Allocator> mem_allocator = new glare::MallocAllocator();


		EXRDecoder::setTaskManager(main_task_manager);

		bool on_apple_device = false;
#if defined(EMSCRIPTEN)
		char* user_agent_str = getUserAgentString();
		const std::string user_agent(user_agent_str);
		free(user_agent_str);

		conPrint("user_agent: " + user_agent);
		on_apple_device = StringUtils::containsString(user_agent, "Mac OS") || StringUtils::containsString(user_agent, "iPhone OS");
#else
		#if defined(__APPLE__)
		on_apple_device = true;
		#endif
#endif
		printVar(on_apple_device);


		// Initialise ImGUI
		ImGui::CreateContext();
		ImGui::GetIO().ConfigWindowsMoveFromTitleBarOnly = true;
		ImGui_ImplSDL2_InitForOpenGL(win, gl_context);
		ImGui_ImplOpenGL3_Init();

		// Create OpenGL engine
		OpenGLEngineSettings settings;
		settings.compress_textures = true;
		settings.shadow_mapping = true;
		settings.depth_fog = true;
		settings.render_water_caustics = !low_memory_mode;
		settings.msaa_samples = use_MSAA ? 4 : 1;
		settings.render_to_offscreen_renderbuffers = !low_memory_mode;
		settings.ssao_support = false;
		settings.ssao = false;

		if(parsed_args.isArgPresent("--no_MDI"))
			settings.allow_multi_draw_indirect = false;
		if(parsed_args.isArgPresent("--no_bindless"))
			settings.allow_bindless_textures = false;

		if(on_apple_device)
			settings.use_multiple_phong_uniform_bufs = true; // Work around Mac OpenGL bug with changing the phong uniform buffer between rendering batches (see https://issues.chromium.org/issues/338348430)

		if(low_memory_mode)
		{
			settings.max_tex_GPU_mem_usage = 128 * 1024 * 1024ull;
			settings.max_tex_CPU_mem_usage = 32  * 1024 * 1024ull;
			settings.shadow_mapping_detail = OpenGLEngineSettings::ShadowMappingDetail_low;
			settings.static_shadow_maps = false; // Shadows only out to the end of the dynamic cascades (36 m).
		}

		opengl_engine = new OpenGLEngine(settings);

		
		std::string data_dir = "/data";
#if !defined(EMSCRIPTEN)
		if(PlatformUtils::isEnvironmentVariableDefined("GLARE_CORE_TRUNK_DIR"))
			data_dir = PlatformUtils::getEnvironmentVariable("GLARE_CORE_TRUNK_DIR") + "/opengl";
#endif
		
		opengl_engine->initialise(data_dir, /*texture_server=*/NULL, &print_output, main_task_manager, high_priority_task_manager, mem_allocator);
		if(!opengl_engine->initSucceeded())
			throw glare::Exception("OpenGL init failed: " + opengl_engine->getInitialisationErrorMsg());
		opengl_engine->setViewportDims(primary_W, primary_H);


		sun_phi = 1.f;
		sun_theta = Maths::pi<float>() / 4;
		opengl_engine->setSunDir(normalise(Vec4f(std::cos(sun_phi) * sin(sun_theta), std::sin(sun_phi) * sin(sun_theta), cos(sun_theta), 0)));
		opengl_engine->setEnvMapTransform(Matrix3f::rotationMatrix(Vec3f(0,0,1), sun_phi));




#if EMSCRIPTEN
		const bool is_probably_touch_device = primaryPointerIsCoarse();
#else
		const bool is_probably_touch_device = false;
#endif
		if(is_probably_touch_device)
			ImGui::GetStyle().ScrollbarSize = 28.f;
		gui_client = new GUIClient(base_dir, appdata_path, parsed_args, is_probably_touch_device, low_memory_mode);
		gui_client->opengl_engine = opengl_engine;

		std::string cache_dir = appdata_path;


		sdl_ui_interface = new SDLUIInterface();
		sdl_ui_interface->window = win;
		sdl_ui_interface->gl_context = gl_context;
		sdl_ui_interface->gui_client = gui_client;
		sdl_ui_interface->game_controller = game_controller;
		sdl_ui_interface->appdata_path = appdata_path;
		sdl_ui_interface->settings_store = settings_store;
		sdl_ui_interface->d3d11_device = nullptr;


		gui_client->preConnectInitialise(cache_dir, settings_store, sdl_ui_interface, high_priority_task_manager, worker_allocator);


		URLParseResults url_parse_results;
#if EMSCRIPTEN
		// Extract URL details to connect to from from webpage URL
		char* location_host_str = getLocationHost();
		const std::string location_host(location_host_str);
		free(location_host_str);

		url_parse_results.hostname = location_host;

		char* location_path_str = getLocationPathname();
		const std::string location_path(location_path_str);
		free(location_path_str);

		char* search_str = getLocationSearch(); // Get the query part of the URL, will be something like "?world=bleh&x=1&y=2&z=3", or just the empty string
		const std::string search(search_str);
		free(search_str);

		// Parse location path to extract parcel ID if present.
		if(location_path != "/webclient/webclient.html" && location_path != "/webclient.html") // Don't try and parse legacy URLs
		{
			Parser path_parser(location_path);
			if(path_parser.parseString("/webclient"))
			{
			}
			else if(path_parser.parseString("/visit"))
			{
			}

			path_parser.parseChar('/'); // Parse '/' if present

			if(path_parser.parseString("parcel/"))
			{
				int parcel_id;
				if(path_parser.parseInt(parcel_id))
				{
					url_parse_results.parcel_uid = parcel_id;
					url_parse_results.parsed_parcel_uid = true;
				}
			}
			else
			{
				// Parse worldname, if present
				try
				{
					url_parse_results.worldname = URLUtils::parseAndUnescapeWorldName(path_parser);
				}
				catch(glare::Exception& e)
				{
					conPrint("Failed to parse worldname from location: " + e.what());
				}
			}
		}

		if(search.size() >= 1)
		{
			const std::map<std::string, std::string> queries = URL::parseQuery(search.substr(1)); // Remove '?' prefix from search string, then parse into keys and values.

			URLParser::processQueryKeyValues(queries, url_parse_results);
		}
#else
		std::string server_URL = "sub://substrata.info"; // Default URL

		if(parsed_args.isArgPresent("-h"))
		{
			server_URL = "sub://" + parsed_args.getArgStringValue("-h");
		}
		if(parsed_args.isArgPresent("-u"))
		{
			server_URL = parsed_args.getArgStringValue("-u");
		}

		try
		{
			url_parse_results = URLParser::parseURL(server_URL);
		}
		catch(glare::Exception& e) // Handle URL parse failure
		{
			conPrint(e.what());
			sdl_ui_interface->showPlainTextMessageBox("Error parsing URL", e.what());
			return 1;
		}

#endif
		if(url_parse_results.parsed_imgui)
			show_imgui_info_window = url_parse_results.imgui;

		gui_client->connectToServer(url_parse_results);

		gui_client->postConnectInitialise();

#ifdef _WIN32
		// Create a GPU device.  Needed to get hardware accelerated video decoding and for hardware texture sharing for CEF.
		Direct3DUtils::createGPUDeviceAndMFDeviceManager(d3d_device, device_manager);
		gui_client->device_manager = device_manager.ptr;
		gui_client->d3d_device = d3d_device.ptr;

		sdl_ui_interface->d3d11_device = (void*)d3d_device.ptr;
#endif //_WIN32


		CEF::initialiseCEF(base_dir, appdata_path);

		// NOTE: use 1 for device_pixel_ratio as we are not doing high DPI rendering.
		gui_client->afterGLInitInitialise(/*device_pixel_ratio*/1.f, opengl_engine, fonts, emoji_fonts);

		gui_client->gl_ui->callbacks = new SDLClientGLUICallbacks();

		// No UI scaling is needed for high device_pixel_ratio (mobile) devices: webclient.html's viewport meta tag makes CSS pixels device-independent pixels.





#if EMSCRIPTEN
		// Stop SDL from accepting Ctrl+V events, so that paste events will be properly triggered.
		EM_ASM({
			window.addEventListener('keydown', function(event){
				if (event.ctrlKey && event.key == 'v')
					event.stopImmediatePropagation();
			}, true);
		});

		// Close our server connection when the page is hidden, as the page may be kept alive in the back/forward cache.
		// If the page is later restored from the cache, its connection is closed and state is stale, so just reload it.
		EM_ASM({
			window.addEventListener('pagehide', function(event){
				Module._onPageHide();
			});
			window.addEventListener('pageshow', function(event){
				if (event.persisted)
					window.location.reload();
			});
		});

		// Set paste event callback.  The lambda function will execute when a paste action is detected in the browser.
		emscripten_browser_clipboard::paste([](const std::string& paste_data, void* /*callback_data*/){
			TextInputEvent text_input_event;
			text_input_event.text = paste_data;
			gui_client->gl_ui->handleTextInputEvent(text_input_event);
		});
#endif


		//---------------------- Set env material -------------------
		{
			OpenGLMaterial env_mat;
			opengl_engine->setEnvMat(env_mat);
		}
		opengl_engine->setCirrusTexture(opengl_engine->getTexture(base_dir + "/data/resources/cirrus.exr"));


#if EMSCRIPTEN
		// Just disable bloom in low_memory_mode / on mobile devices, is not working properly, probably due to lack of floating point buffer formats or something similar.
		const bool bloom = !low_memory_mode;
#else
		const bool bloom = settings_store->getBoolValue("setting/bloom", /*default val=*/true);
#endif
		conPrint("Bloom enabled: " + boolToString(bloom));
		if(bloom)
			opengl_engine->getCurrentScene()->bloom_strength = 0.3f;

		opengl_engine->getCurrentScene()->draw_aurora = true;

		
		
		conPrint("Starting main loop...");
#if EMSCRIPTEN
		//emscripten_request_animation_frame_loop(doOneMainLoopIter, 0);

		emscripten_set_main_loop(doOneMainLoopIter, /*fps=*/0, /*simulate_infinite_loop=*/true); // fps 0 to use requestAnimationFrame as recommended.
#else
		while(!quit)
		{
			doOneMainLoopIter();
		}
#endif

		conPrint("main finished...");

		CPU_render_stats_widget = NULL;
		GPU_render_stats_widget = NULL;

		gui_client->shutdown();
		delete gui_client;
		gui_client = NULL;

		CEF::shutdownCEF();

		opengl_engine = NULL;

		high_priority_task_manager->waitForTasksToComplete();
		main_task_manager->waitForTasksToComplete();

		EXRDecoder::clearTaskManager(); // Needs to be shut down before main_task_manager is destroyed as uses it.

		delete high_priority_task_manager;
		high_priority_task_manager = nullptr;
		delete main_task_manager;
		main_task_manager = nullptr;


		GUIClient::staticShutdown();

		SDL_Quit();
		return 0;
	}
	catch(glare::Exception& e)
	{
		stdErrPrint(e.what());
		return 1;
	}
}


static float sensorWidth() { return 0.035f; }
static float lensSensorDist() { return 0.025f; }


static Vec2f GLCoordsForGLWidgetPos(OpenGLEngine& gl_engine, const Vec2f widget_pos, double device_pixel_ratio)
{
	const int vp_width  = gl_engine.getViewPortWidth();
	const int vp_height = gl_engine.getViewPortHeight();

	const double use_vp_width  = vp_width  / device_pixel_ratio;
	const double use_vp_height = vp_height / device_pixel_ratio;

	return Vec2f(
		(float)( (widget_pos.x - use_vp_width /2) / (use_vp_width /2)),
		(float)(-(widget_pos.y - use_vp_height/2) / (use_vp_height/2))
	);
}


static inline Key getKeyForSDLKey(SDL_Keycode sym)
{
	switch(sym)
	{
		case SDLK_ESCAPE: return Key_Escape;
		case SDLK_BACKSPACE: return Key_Backspace;
		case SDLK_DELETE: return Key_Delete;
		case SDLK_SPACE: return Key_Space;
		case SDLK_RETURN: return Key_Return;
		case SDLK_KP_ENTER: return Key_Enter;
		case SDLK_LEFTBRACKET: return Key_LeftBracket;
		case SDLK_RIGHTBRACKET: return Key_RightBracket;
		case SDLK_PAGEUP: return Key_PageUp;
		case SDLK_PAGEDOWN: return Key_PageDown;
		case SDLK_HOME: return Key_Home;
		case SDLK_END: return Key_End;
		case SDLK_EQUALS: return Key_Equals;
		case SDLK_PLUS: return Key_Plus;
		case SDLK_MINUS: return Key_Minus;
		case SDLK_LEFT: return Key_Left;
		case SDLK_RIGHT: return Key_Right;
		case SDLK_UP: return Key_Up;
		case SDLK_DOWN: return Key_Down;
		default: break;
	};
		
	if(sym >= SDLK_a && sym <= SDLK_z)
		return (Key)(Key_A + (sym - SDLK_a));

	if(sym >= SDLK_0 && sym <= SDLK_9)
		return (Key)(Key_0 + (sym - SDLK_0));

	if(sym >= SDLK_F1 && sym <= SDLK_F12)
		return (Key)(Key_F1 + (sym - SDLK_F1));

	return Key_None;
}


static MouseButton convertSDLMouseButton(uint8 sdl_button)
{
	if(sdl_button == 1)
		return MouseButton::Left;
	else if(sdl_button == 2)
		return MouseButton::Right;
	else if(sdl_button == 3)
		return MouseButton::Middle;
	else
		return MouseButton::None;
}


static uint32 convertSDLMouseButtonState(uint32 sdl_state)
{
	uint32 res = 0;
	if(sdl_state & SDL_BUTTON_LMASK) res |= (uint32)MouseButton::Left;
	if(sdl_state & SDL_BUTTON_MMASK) res |= (uint32)MouseButton::Middle;
	if(sdl_state & SDL_BUTTON_RMASK) res |= (uint32)MouseButton::Right;
	return res;
}


static uint32 convertSDLModifiers(SDL_Keymod sdl_keymod)
{
	uint32 modifiers = 0;
	if((sdl_keymod & SDL_Keymod::KMOD_ALT) != 0)
		modifiers |= Modifiers::Alt;
	if((sdl_keymod & SDL_Keymod::KMOD_CTRL) != 0)
		modifiers |= Modifiers::Ctrl;
	if((sdl_keymod & SDL_Keymod::KMOD_SHIFT) != 0)
		modifiers |= Modifiers::Shift;
	return modifiers;
}


static void convertFromSDKKeyEvent(SDL_Event ev, KeyEvent& key_event)
{
	key_event.key = getKeyForSDLKey(ev.key.keysym.sym);
	key_event.native_virtual_key = 0; // TODO
	// TODO: set key_event.text
	key_event.modifiers = convertSDLModifiers((SDL_Keymod)ev.key.keysym.mod);
}

static void convertFromSDLTextInputEvent(SDL_Event ev, TextInputEvent& text_input_event)
{
	text_input_event.text = std::string(ev.text.text);
}


static size_t last_total_memory = 0;
static uintptr_t last_dynamic_top = 0;

static double last_timerEvent_CPU_work_elapsed = 0;
double last_updateGL_time = 0;

static bool doing_cam_rotate_mouse_drag = false; // Is the mouse pointer hidden, and will moving the mouse rotate the camera?
// TODO: replace with ui_interface->getCamRotationOnMouseDragEnabled

static bool have_received_input = false;
static bool tried_initialise_audio_engine = false;

// Gesture detection for touch input, which has no right mouse button and typically no keyboard.  SDL sends touches as left mouse button events, with which == SDL_TOUCH_MOUSEID.
// A touch held still for TOUCH_LONG_PRESS_TIME_S sends a context menu request to the UI.  If a widget accepts it, the initial left press is cancelled and the rest of that touch is ignored.
// A short stationary touch tap on the 3D world (not accepted by UI, not dragged, and shorter than TOUCH_LONG_PRESS_TIME_S) triggers the 'use' action on release (equivalent to pressing E).
static const double TOUCH_LONG_PRESS_TIME_S = 0.5;
static const int TOUCH_LONG_PRESS_MAX_MOVE_PX = 10; // A touch that moves further than this from where it started is a drag, not a long-press or tap.
static bool touch_long_press_pending = false; // True while a touch is down that will become a long-press if held still for long enough.
static bool touch_long_press_fired = false; // True after the long-press has been sent, until the touch is released.
static bool touch_tap_use_pending = false; // True while a touch on the 3D world is down that will trigger the 'use' action ('E') if released without dragging or long-pressing.
static double touch_down_time = 0;
static Vec2i touch_down_pos(0, 0);
static bool imgui_captured_touch_press = false; // True while a touch that started on an ImGui window/popup is down.

// On touch screens there is no hover before a press, and no cursor move away after release, so ImGui::GetIO().WantCaptureMouse
// lags by a frame on touch-down and stays true after lifting a finger off an ImGui window.  Hit-test visible ImGui windows directly.
static bool imguiCapturesTouchAtPos(float x, float y)
{
	ImGuiContext* ctx = ImGui::GetCurrentContext();
	if(!ctx)
		return false;
	if(ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
		return true;
	const ImVec2 pos(x, y);
	for(int i = 0; i < ctx->Windows.Size; ++i)
	{
		ImGuiWindow* w = ctx->Windows[i];
		if(w->WasActive && !w->Hidden && !(w->Flags & ImGuiWindowFlags_NoInputs))
		{
			const ImRect r = w->Collapsed ? w->TitleBarRect() : w->Rect();
			if(r.Contains(pos))
				return true;
		}
	}
	return false;
}


static void doOneMainLoopIter()
{
	Timer loop_iter_timer;


#ifdef EMSCRIPTEN
	// Web browsers need to wait for an input gesture is completed before trying to play sounds.
	if(have_received_input && !tried_initialise_audio_engine)
	{
		gui_client->initAudioEngine();
		tried_initialise_audio_engine = true;
	}

	// In normal (non-low-memory) mode, ramp up task manager threads from their initial <= 2 startup count,
	// adding at most 1 Web Worker per frame so the main thread yields cleanly to the browser event loop between spawns.
	if(main_task_manager && main_task_manager->getNumThreads() < target_main_task_manager_num_threads)
		main_task_manager->addThreads(1);
	else if(high_priority_task_manager && high_priority_task_manager->getNumThreads() < target_high_priority_task_manager_num_threads)
		high_priority_task_manager->addThreads(1);
	else if(gui_client && gui_client->model_and_texture_loader_task_manager.getNumThreads() < target_loader_task_manager_num_threads)
		gui_client->model_and_texture_loader_task_manager.addThreads(1);
#endif

	CEF::doMessageLoopWork();


	if(SDL_GL_MakeCurrent(win, gl_context) != 0)
		conPrint("SDL_GL_MakeCurrent failed.");


#if 0 // EMSCRIPTEN // Print when memory size increases
	const size_t total_memory = (size_t)EM_ASM_PTR(return HEAP8.length);
	const uintptr_t dynamic_top = (uintptr_t)sbrk(0);
	if(total_memory != last_total_memory)
	{
		conPrint("************* total_memory increased to " + ::getMBSizeString(total_memory));
		last_total_memory = total_memory;
	}
	if(dynamic_top != last_dynamic_top)
	{
		conPrint("************* dynamic_top increased to " + ::getMBSizeString((size_t)dynamic_top));
		last_dynamic_top = dynamic_top;
	}
#endif

	double canvas_drawable_pixels_per_css_pixels = (double)opengl_engine->getViewPortWidth() / cur_canvas_css_W;

	// Handle any events
	SDL_Event e;
	while(SDL_PollEvent(&e))
	{
		if(show_imgui_info_window)
		{
			// Ensure ImGui sees the exact touch coordinates on button down/up even if SDL didn't emit a preceding SDL_MOUSEMOTION.
			if((e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) && (e.button.which == SDL_TOUCH_MOUSEID))
				ImGui::GetIO().AddMousePosEvent((float)e.button.x, (float)e.button.y);

			ImGui_ImplSDL2_ProcessEvent(&e); // Pass event onto ImGUI
		}

		const bool imgui_captures_mouse_ev    = show_imgui_info_window && ImGui::GetIO().WantCaptureMouse;
		const bool imgui_captures_keyboard_ev = show_imgui_info_window && ImGui::GetIO().WantCaptureKeyboard;

		if(e.type == SDL_QUIT) // "An SDL_QUIT event is generated when the user clicks on the close button of the last existing window" - https://wiki.libsdl.org/SDL_EventType#Remarks
		{
			quit = true;
		}
		else if(e.type == SDL_WINDOWEVENT) // If user closes the window:
		{
			if(e.window.event == SDL_WINDOWEVENT_CLOSE)
			{
				quit = true;
			}
			else if(/*e.window.event == SDL_WINDOWEVENT_RESIZED || */e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED)
			{
				int w, h;
				SDL_GL_GetDrawableSize(win, &w, &h);

				conPrint("Got size changed event, SDL drawable size is " + toString(w) + " x " + toString(h));
						
				opengl_engine->setViewportDims(w, h);

#if EMSCRIPTEN
				emscripten_get_element_css_size("canvas", &cur_canvas_css_W, &cur_canvas_css_H);
				// conPrint("emscripten_get_element_css_size returned " + toString(cur_canvas_css_W) + " x " + toString(cur_canvas_css_H));
#else
				cur_canvas_css_W = w;
				cur_canvas_css_H = h;
#endif

				canvas_drawable_pixels_per_css_pixels = (double)opengl_engine->getViewPortWidth() / cur_canvas_css_W;

				gui_client->gl_ui->setCurrentDevicePixelRatio((float)canvas_drawable_pixels_per_css_pixels); // Use the actual computed device pixel ratio for the canvas element.

				gui_client->viewportResized(w, h); // Do this last so UI will reposition
			}
		}
		else if(e.type == SDL_KEYDOWN)
		{
			gui_client->last_input_was_touch = false;
			if(e.key.keysym.sym == SDLK_F1 || e.key.keysym.sym == SDLK_F2)
				show_imgui_info_window = !show_imgui_info_window;

			if(e.key.keysym.sym == SDLK_F3)
			{
				// Dump out the translated shader source (e.g. ANGLE's HLSL output)
#if EMSCRIPTEN
				for(int i=0; i<100; ++i)
				{
					char* translated_code = getTranslatedShaderSource(i);
					if(translated_code)
					{
						conPrint("shader " + toString(i) + " translated_code:");
						conPrint(std::string(translated_code));
						free(translated_code);
					}
					else
						conPrint("translated_code was NULL");
				}
#endif
			}
			else if(e.key.keysym.sym == SDLK_F5)
			{
#if EMSCRIPTEN
				EM_ASM( window.location.reload(); ); // Just passing F5 on to the browser doesn't trigger a reload.  Need to call this.
				continue;
#endif
			}

			if(!imgui_captures_keyboard_ev)
			{
				KeyEvent key_event;
				convertFromSDKKeyEvent(e, key_event);

				if(key_event.key == Key_X && (key_event.modifiers & (uint32)Modifiers::Ctrl)) // Check for cut command
				{
					//conPrint("CTRL + X detected");
					std::string new_clipboard_contents;
					gui_client->gl_ui->handleCutEvent(new_clipboard_contents);
#if EMSCRIPTEN
					emscripten_browser_clipboard::copy(new_clipboard_contents);
#else
					SDL_SetClipboardText(new_clipboard_contents.c_str());
#endif
				}
				else if(key_event.key == Key_C && (key_event.modifiers & (uint32)Modifiers::Ctrl)) // Check for copy command
				{
					//conPrint("CTRL + C detected");
					std::string new_clipboard_contents;
					gui_client->gl_ui->handleCopyEvent(new_clipboard_contents);
#if EMSCRIPTEN
					emscripten_browser_clipboard::copy(new_clipboard_contents);
#else
					SDL_SetClipboardText(new_clipboard_contents.c_str());
#endif
				}
				else if(key_event.key == Key_V && (key_event.modifiers & (uint32)Modifiers::Ctrl)) // Check for paste command
				{
					TextInputEvent text_input_event;
					char* keyboard_text = SDL_GetClipboardText(); // Caller must call SDL_free() on the returned pointer when done with it
					text_input_event.text = std::string(keyboard_text);
					SDL_free(keyboard_text);

					gui_client->gl_ui->handleTextInputEvent(text_input_event);
				}
				else
					gui_client->keyPressed(key_event);
			}
		}
		else if(e.type == SDL_KEYUP)
		{
			if(!imgui_captures_keyboard_ev)
			{
				KeyEvent key_event;
				convertFromSDKKeyEvent(e, key_event);

				gui_client->keyReleased(key_event);
			}

			have_received_input = true;
		}
		else if(e.type == SDL_TEXTINPUT)
		{
			TextInputEvent text_input_event;
			convertFromSDLTextInputEvent(e, text_input_event);

			gui_client->gl_ui->handleTextInputEvent(text_input_event);
		}
		else if(e.type == SDL_MOUSEMOTION)
		{
			gui_client->last_input_was_touch = (e.motion.which == SDL_TOUCH_MOUSEID);
			// conPrint("SDL_MOUSEMOTION, pos: " + Vec2i(e.motion.x, e.motion.y).toString());

			// A touch that moves too far is a drag, so can't become a long-press or a tap.
			if((touch_long_press_pending || touch_tap_use_pending) && (e.motion.which == SDL_TOUCH_MOUSEID))
			{
				const Vec2i delta = Vec2i(e.motion.x, e.motion.y) - touch_down_pos;
				if(delta.x * delta.x + delta.y * delta.y > TOUCH_LONG_PRESS_MAX_MOVE_PX * TOUCH_LONG_PRESS_MAX_MOVE_PX)
				{
					touch_long_press_pending = false;
					touch_tap_use_pending = false;
				}
			}

			const bool is_touch = (e.motion.which == SDL_TOUCH_MOUSEID);
			const bool imgui_captures_this_ev = is_touch ? (show_imgui_info_window && imgui_captured_touch_press) : imgui_captures_mouse_ev;
			const bool ignore_touch_motion = touch_long_press_fired && is_touch; // Ignore the rest of a touch after a long-press, e.g. so it doesn't rotate the camera.

			if(!imgui_captures_this_ev && !ignore_touch_motion)
			{
				if(doing_cam_rotate_mouse_drag && (e.motion.state & SDL_BUTTON_LMASK))
				{
					Vec2i delta(e.motion.xrel, -e.motion.yrel);

					// conPrint("delta: " + delta.toString());

#if EMSCRIPTEN
					const double speed_factor = 1.0; // This gives similar results in a web browser to the 0.35 below.
#else
					const double speed_factor = 0.35; // To make delta similar to what Qt gives.
#endif
					gui_client->cam_controller.updateRotation(/*pitch_delta=*/delta.y * speed_factor, /*heading_delta=*/delta.x * speed_factor);

					// On Windows/linux, reset the cursor position to where we started, so we never run out of space to move.
					// QCursor::setPos() does not work on mac, and also gives a message about Substrata trying to control the computer, which we want to avoid.
					// So don't use setPos() on Mac.
#if !defined(OSX) && !defined(EMSCRIPTEN)
					SDL_WarpMouseInWindow(win, mouse_move_origin.x, mouse_move_origin.y);
#endif

					SDL_GetMouseState(&mouse_move_origin.x, &mouse_move_origin.y);
				}
			

				MouseEvent move_event;
				move_event.cursor_pos = Vec2i(e.motion.x, e.motion.y);
				move_event.gl_coords = GLCoordsForGLWidgetPos(*opengl_engine, Vec2f((float)e.motion.x, (float)e.motion.y), canvas_drawable_pixels_per_css_pixels);
				move_event.modifiers = convertSDLModifiers(SDL_GetModState());
				move_event.button_state = convertSDLMouseButtonState(e.motion.state);
				gui_client->mouseMoved(move_event);
			}
		}
		else if(e.type == SDL_MOUSEBUTTONDOWN)
		{
			const bool is_touch = (e.button.which == SDL_TOUCH_MOUSEID);
			gui_client->last_input_was_touch = is_touch;
			if(is_touch)
			{
				gui_client->touchInputReceived();
				imgui_captured_touch_press = show_imgui_info_window && imguiCapturesTouchAtPos((float)e.button.x, (float)e.button.y);
			}
			const bool imgui_captures_this_ev = is_touch ? imgui_captured_touch_press : imgui_captures_mouse_ev;
			if(!imgui_captures_this_ev)
			{
				// conPrint("SDL_MOUSEBUTTONDOWN, pos: " + Vec2i(e.button.x, e.button.y).toString() + ", clicks: " + toString(e.button.clicks));

				SDL_GetMouseState(&mouse_move_origin.x, &mouse_move_origin.y);

				// Start timing a possible long-press or short tap for a touch.
				const bool is_touch_single_press = is_touch && (e.button.button == SDL_BUTTON_LEFT) && (e.button.clicks == 1);
				if(is_touch_single_press)
				{
					touch_long_press_pending = true;
					touch_long_press_fired = false;
					touch_tap_use_pending = false;
					touch_down_time = Clock::getCurTimeRealSec();
					touch_down_pos = Vec2i(e.button.x, e.button.y);
				}

				MouseEvent mouse_event;
				mouse_event.cursor_pos = Vec2i(e.button.x, e.button.y);
				mouse_event.gl_coords = GLCoordsForGLWidgetPos(*opengl_engine, Vec2f((float)e.button.x, (float)e.button.y), canvas_drawable_pixels_per_css_pixels);
				mouse_event.button = convertSDLMouseButton(e.button.button);
				mouse_event.modifiers = convertSDLModifiers(SDL_GetModState());

				if(e.button.clicks == 1) // Single click:
				{
					const bool had_key_focus_widget = gui_client->gl_ui->getKeyboardFocusWidget().nonNull();

					gui_client->mousePressed(mouse_event);
					if(!mouse_event.accepted)
					{
						//conPrint("Entering relative mouse mode to true...");
						if(!is_touch) // Don't enter pointer-lock / relative mouse mode for touch input (no cursor to hide, and pointer lock breaks touch coordinates).
							SDL_SetRelativeMouseMode(SDL_TRUE); // Hide mouse cursor and constrain to window and report relative mouse motion.
						doing_cam_rotate_mouse_drag = true;

						// If this is a touch on the 3D world (not UI, not dismissing a focused widget such as a context menu or text input, and not grabbing a gizmo),
						// trigger the 'use' action (equivalent to pressing E) if released without dragging or long-pressing.
						if(is_touch_single_press && !had_key_focus_widget && !(gui_client->transform_gizmo && gui_client->transform_gizmo->isGrabbed()))
							touch_tap_use_pending = true;
					}
				}
				else if(e.button.clicks >= 2) // Double click (or later click in a multi-click sequence):
				{
					if(is_touch)
					{
						touch_long_press_pending = false;
						touch_long_press_fired = false;
						touch_tap_use_pending = false;
					}

					gui_client->mouseDoubleClicked(mouse_event);
				}
			}
		}
		else if(e.type == SDL_MOUSEBUTTONUP)
		{
			const bool is_touch = (e.button.which == SDL_TOUCH_MOUSEID);
			gui_client->last_input_was_touch = is_touch;
			// If this is the end of a touch that was sent as a long-press, release the right button that the long-press pressed, instead of the left button.
			const bool end_of_touch_long_press = touch_long_press_fired && is_touch;
			bool do_touch_tap_use = false;
			const bool imgui_captures_this_ev = is_touch ? imgui_captured_touch_press : imgui_captures_mouse_ev;
			if(is_touch)
			{
				if(touch_tap_use_pending && (e.button.button == SDL_BUTTON_LEFT) && ((Clock::getCurTimeRealSec() - touch_down_time) < TOUCH_LONG_PRESS_TIME_S))
				{
					const Vec2i delta = Vec2i(e.button.x, e.button.y) - touch_down_pos;
					if(delta.x * delta.x + delta.y * delta.y <= TOUCH_LONG_PRESS_MAX_MOVE_PX * TOUCH_LONG_PRESS_MAX_MOVE_PX)
						do_touch_tap_use = true;
				}
				touch_long_press_pending = false;
				touch_long_press_fired = false;
				touch_tap_use_pending = false;
				imgui_captured_touch_press = false;
			}

			// Always end any camera rotation drag / relative mouse mode on release, even if the pointer ended over an ImGui window.
			if(doing_cam_rotate_mouse_drag && e.button.clicks < 2)
			{
				SDL_SetRelativeMouseMode(SDL_FALSE);
				doing_cam_rotate_mouse_drag = false;
			}

			if(!imgui_captures_this_ev)
			{
				MouseEvent mouse_event;
				mouse_event.cursor_pos = Vec2i(e.button.x, e.button.y);
				mouse_event.gl_coords = GLCoordsForGLWidgetPos(*opengl_engine, Vec2f((float)e.button.x, (float)e.button.y), canvas_drawable_pixels_per_css_pixels);
				mouse_event.button = end_of_touch_long_press ? MouseButton::Right : convertSDLMouseButton(e.button.button);
				mouse_event.modifiers = convertSDLModifiers(SDL_GetModState());
				gui_client->gl_ui->handleMouseRelease(mouse_event);

				// conPrint("SDL_MOUSEBUTTONUP, pos: " + Vec2i(e.button.x, e.button.y).toString() + ", clicks: " + toString(e.button.clicks));

				if(do_touch_tap_use && !mouse_event.accepted)
				{
					const double canvas_drawable_pixels_per_css_pixels_y = (double)opengl_engine->getViewPortHeight() / cur_canvas_css_H;
					const Vec2i use_pos(
						(int)std::round(e.button.x * canvas_drawable_pixels_per_css_pixels),
						(int)std::round(e.button.y * canvas_drawable_pixels_per_css_pixels_y)
					);
					gui_client->useActionTriggeredAtPos(use_pos);
				}
			}

			have_received_input = true;
		}
		else if(e.type == SDL_MOUSEWHEEL)
		{
			if(!imgui_captures_mouse_ev)
			{
				MouseWheelEvent wheel_event;
				wheel_event.cursor_pos = Vec2i(e.wheel.mouseX, e.wheel.mouseY);
				wheel_event.gl_coords = GLCoordsForGLWidgetPos(*opengl_engine, Vec2f((float)e.wheel.mouseX, (float)e.wheel.mouseY), canvas_drawable_pixels_per_css_pixels);
				wheel_event.angle_delta = Vec2f(e.wheel.preciseX, e.wheel.preciseY) * 15.f; // Most mouse wheels have 15 degree increments, preciseY seems to be -1 or 1.
				wheel_event.modifiers = convertSDLModifiers(SDL_GetModState());
				gui_client->onMouseWheelEvent(wheel_event);
			}
		}
	}


	// If a touch has been held still for long enough, send a context menu request to the UI.
	// Only cancel the left press and ignore the rest of the touch if a widget actually handles the request,
	// so holdable widgets without context menus (such as the movement D-pad) stay pressed.
	if(touch_long_press_pending && ((Clock::getCurTimeRealSec() - touch_down_time) >= TOUCH_LONG_PRESS_TIME_S))
	{
		touch_long_press_pending = false;
		touch_tap_use_pending = false;

		MouseEvent mouse_event;
		mouse_event.cursor_pos = touch_down_pos;
		mouse_event.gl_coords = GLCoordsForGLWidgetPos(*opengl_engine, Vec2f((float)touch_down_pos.x, (float)touch_down_pos.y), canvas_drawable_pixels_per_css_pixels);
		mouse_event.button = MouseButton::Right;
		mouse_event.modifiers = convertSDLModifiers(SDL_GetModState());
		gui_client->gl_ui->handleContextMenuRequest(mouse_event); // Only sent to the UI, not to the world, e.g. web views.

		if(mouse_event.accepted)
		{
			touch_long_press_fired = true;

			// Stop any camera rotation drag that the touch started.
			if(doing_cam_rotate_mouse_drag)
			{
				SDL_SetRelativeMouseMode(SDL_FALSE);
				doing_cam_rotate_mouse_drag = false;
			}

			gui_client->gl_ui->cancelMousePress(); // Cancel the left press from the start of the touch, so that e.g. a button under the touch isn't clicked when the touch is released.
		}
	}


	MouseCursorState mouse_cursor_state;
	{
		SDL_GetMouseState(&mouse_cursor_state.cursor_pos.x, &mouse_cursor_state.cursor_pos.y); // Get mouse cursor pos
		mouse_cursor_state.gl_coords = GLCoordsForGLWidgetPos(*opengl_engine, Vec2f((float)mouse_cursor_state.cursor_pos.x, (float)mouse_cursor_state.cursor_pos.y), canvas_drawable_pixels_per_css_pixels);
	
		const SDL_Keymod mod_state = SDL_GetModState();
		mouse_cursor_state.ctrl_key_down = (mod_state & KMOD_CTRL) != 0;
		mouse_cursor_state.alt_key_down  = (mod_state & KMOD_ALT)  != 0;
	}
	
	try
	{
		gui_client->timerEvent(mouse_cursor_state);
	}
	catch(glare::Exception& e)
	{
		conPrint("ERROR: Excep while calling gui_client->timerEvent(): " + e.what());
	}

	if(stats_timer->elapsed() > 1.0)
	{
		// Update statistics
		fps = num_frames / stats_timer->elapsed();
		// conPrint("fps: " + doubleToStringNDecimalPlaces(fps, 1));
		stats_timer->reset();
		num_frames = 0;
	}

#if TRACE_ALLOCATIONS
	if(mem_usage_sampling_timer->elapsed() > 0.25f)
	{
		mem_usage_sampling_timer->reset();
		mem_usage_values.push_back((float)MemAlloc::getTotalAllocatedB() / (1024 * 1024));
	}
#endif

	last_timerEvent_CPU_work_elapsed = loop_iter_timer.elapsed(); // Everything before graphics draw

	Timer drawing_timer;

	int gl_w, gl_h;
	SDL_GL_GetDrawableSize(win, &gl_w, &gl_h);
	if(gl_w > 0 && gl_h > 0)
	{
		// Work out current camera transform
		Matrix4f world_to_camera_space_matrix;
		gui_client->cam_controller.getWorldToCameraMatrix(world_to_camera_space_matrix);

		const float near_draw_dist = 0.22f;
		const float max_draw_dist = 100000.f;

		const float sensor_width = sensorWidth();
		const float lens_sensor_dist = (float)gui_client->cam_controller.getEffectiveLensSensorDist();
		const float viewport_aspect_ratio = (float)gl_w / (float)gl_h;
		const float render_aspect_ratio = viewport_aspect_ratio;
		opengl_engine->setViewportDims(gl_w, gl_h);
		opengl_engine->setNearDrawDistance(near_draw_dist);
		opengl_engine->setMaxDrawDistance(max_draw_dist);
		opengl_engine->setPerspectiveCameraTransform(world_to_camera_space_matrix, sensor_width, lens_sensor_dist, render_aspect_ratio, /*lens shift up=*/0.f, /*lens shift right=*/0.f);
		opengl_engine->draw();
	}

	if(show_imgui_info_window)
	{
		// Draw ImGUI GUI controls
		ImGui_ImplOpenGL3_NewFrame();
		ImGui_ImplSDL2_NewFrame();
		ImGui::NewFrame();

		gui_client->buildImGuiContent(last_timerEvent_CPU_work_elapsed, last_updateGL_time); // Draw the window contents shared with the Qt client.  See ImGUIDrawing.cpp.

#if TRACE_ALLOCATIONS
		if(ImGui::Begin("Memory"))
		{
			ImGui::TextUnformatted("mem usage (MB)");
			ImGui::PlotLines("mem usage", mem_usage_values.data(), (int)mem_usage_values.size(),
					/*values offset=*/0, /* overlay text=*/NULL,
				/*scale min=*/0.0, /*scale max=*/std::numeric_limits<float>::max(),
				/*graph size=*/ImVec2(500, 200));
		}
		ImGui::End();
#endif

		ImGui::Render();
		ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

		// Create or destroy the render stats widgets, to match the 'show frame time graphs' checkbox in the ImGUI window.
		const bool show_frame_time_graphs = gui_client->imgui_drawing->show_frame_time_graphs;
		if(show_frame_time_graphs && CPU_render_stats_widget.isNull())
		{
			opengl_engine->setProfilingEnabled(true);

			CPU_render_stats_widget = new RenderStatsWidget(opengl_engine, gui_client->gl_ui, /*widget index=*/0);
			GPU_render_stats_widget = new RenderStatsWidget(opengl_engine, gui_client->gl_ui, /*widget index=*/1);
		}
		else if(!show_frame_time_graphs && CPU_render_stats_widget.nonNull())
		{
			opengl_engine->setProfilingEnabled(false);

			CPU_render_stats_widget = nullptr;
			GPU_render_stats_widget = nullptr;
		}
	}

	// Plot the total time spent on CPU work this frame.
	// Note that we can't just measure the time of this timerEvent method with glWidget->updateGL(), because updateGL() will block for vsync, so it will include a lot of waiting time.
	// Instead use the sum of work time in this method plus the work time in OpenGLEngine::draw().
	if(CPU_render_stats_widget)
		CPU_render_stats_widget->addFrameTime((float)(last_timerEvent_CPU_work_elapsed + opengl_engine->last_draw_CPU_time));

	if(GPU_render_stats_widget)
		GPU_render_stats_widget->addFrameTime((float)opengl_engine->last_total_draw_GPU_time);
	
	// Display
	SDL_GL_SwapWindow(win);
	FrameMark; // Tracy profiler

#if EMSCRIPTEN
	static bool hid_loading_overlay = false;
	if(!hid_loading_overlay)
	{
		hid_loading_overlay = true;
		EM_ASM({ if (window.hideLoadingOverlay) window.hideLoadingOverlay(); });
	}
#endif

	last_updateGL_time = drawing_timer.elapsed();

	time_since_last_frame->reset();

	

#if EMSCRIPTEN
	// Update URL with current camera position
	// We can't do this too often or we will get an "Attempt to use history.replacestate() more than 100 times per 30 seconds" error in Safari.
	if(last_update_URL_timer->elapsed() > 0.5)
	{
		const std::string url_path = gui_client->getCurrentWebClientURLPath();
	
		updateURL(url_path.c_str());

		last_update_URL_timer->reset();
	}
#endif

	num_frames++;
}


static std::string sanitiseString(const std::string& s)
{
	std::string res = s;
	for(size_t i=0; i<s.size(); ++i)
		if(!::isAlphaNumeric(s[i]))
			res[i] = '_';
	return res;
}


// onPageHide is called from the 'pagehide' listener registered in main().
// The browser may keep this page alive in the back/forward cache after navigating away (e.g. to the login page), which would keep our
// server connection and avatar alive too, so close the connection.
extern "C"
#if EMSCRIPTEN
EMSCRIPTEN_KEEPALIVE
#endif
void onPageHide()
{
	if(gui_client && gui_client->client_thread)
		gui_client->client_thread->kill(); // Closes the websocket.
}


// Callable from browser DevTools console as Module._printMemoryStats() to inspect CPU + GPU memory usage.
extern "C"
#if EMSCRIPTEN
EMSCRIPTEN_KEEPALIVE
#endif
void printMemoryStats()
{
	if(gui_client)
		conPrint("\n" + gui_client->getMemoryDiagnosticsString());
	else
		conPrint("printMemoryStats(): gui_client not initialised.");
}


#if EMSCRIPTEN
// virtualKeyboardTextChanged, virtualKeyboardEnterPressed and virtualKeyboardHidden are called from the HTML input created in showVirtualKeyboard().
extern "C" EMSCRIPTEN_KEEPALIVE
void virtualKeyboardTextChanged(const char* text)
{
	GLUILineEdit* line_edit = getKeyboardFocusLineEdit();
	if(line_edit)
	{
		line_edit->setText(text);

		KeyEvent end_key_event; // Move the cursor to the end of the text.  Also updates the text widget and calls on_text_changed.
		end_key_event.key = Key_End;
		end_key_event.native_virtual_key = 0;
		line_edit->handleKeyPressedEvent(end_key_event);
	}
}


extern "C" EMSCRIPTEN_KEEPALIVE
void virtualKeyboardEnterPressed()
{
	GLUILineEdit* line_edit = getKeyboardFocusLineEdit();
	if(line_edit)
	{
		KeyEvent key_event;
		key_event.key = Key_Return;
		key_event.native_virtual_key = 0;
		line_edit->handleKeyPressedEvent(key_event);
	}
}


extern "C" EMSCRIPTEN_KEEPALIVE
void virtualKeyboardHidden()
{
	if(gui_client && gui_client->gl_ui && getKeyboardFocusLineEdit())
		gui_client->gl_ui->setKeyboardFocusWidget(NULL);
}
#endif


// processFilePickerFile is called from JS code in webclient.html.
extern "C"
#if EMSCRIPTEN
EMSCRIPTEN_KEEPALIVE
#endif
void processFilePickerFile(unsigned char* data, int length, const char* filename_, int pick_type_id)
{
	const std::string filename(filename_);

	// conPrint("In C++ processFilePickerFile: " + toString(length) + ", filename: '" + filename + "', pick_type_id: " + toString(pick_type_id));

	// conPrint("--Content--");
	// conPrint(std::string(data, data + length));
	// conPrint("--end Content--");

	try
	{
		if(pick_type_id == UIInterface::PICK_ANIMATION_FILE)
		{
			if(!filename.empty())
			{
				// Save to a temporary file
				const std::string local_temp_path = "/tmp/" + sanitiseString(removeDotAndExtension(filename)) + "." + getExtension(filename);
				FileUtils::writeEntireFile(local_temp_path, (const char*)data, length);
			
				gui_client->handleAnimationFilePickedFromEmscripten(local_temp_path);
			}
			else
				gui_client->showErrorNotification("Please choose a file");
		}
		else if(pick_type_id == UIInterface::PICK_AVATAR_MODEL)
		{
			// Empty filename is acceptable, in that case we use the default Xbot model.
			std::string model_path;
			if(!filename.empty())
			{
				// Save to a temporary file
				model_path = "/tmp/" + sanitiseString(removeDotAndExtension(filename)) + "." + getExtension(filename);
				FileUtils::writeEntireFile(model_path, (const char*)data, length);
			}

			ModelLoading::MakeGLObjectResults results;
			if(!model_path.empty())
			{
				ModelLoading::makeGLObjectForModelFile(*gui_client->opengl_engine, *gui_client->opengl_engine->vert_buf_allocator, /*allocator=*/nullptr, model_path, /*do_opengl_stuff=*/false,
					results
				);
			}
			else
			{
				// We will be using the default Xbot model
				results.ob_to_world = Matrix4f::rotationAroundXAxis(Maths::pi_2<float>()); // If we used the default xbot bmesh we need to rotate it upright.
			
				results.materials.resize(2);
				results.materials[0] = new WorldMaterial();
				results.materials[0]->colour_rgb = Avatar::defaultMat0Col();
				results.materials[0]->metallic_fraction.val = Avatar::default_mat0_metallic_frac;
				results.materials[0]->roughness.val = Avatar::default_mat0_roughness;

				results.materials[1] = new WorldMaterial();
				results.materials[1]->colour_rgb = Avatar::defaultMat1Col();
				results.materials[1]->metallic_fraction.val = Avatar::default_mat1_metallic_frac;
			}

			// NOTE: a bunch of this code is duplicated from AvatarSettingsDialog.

			Vec4f original_toe_pos = results.batched_mesh ? results.batched_mesh->animation_data.getNodePositionModelSpace("LeftToe_End", /*use_retarget_adjustment=*/false) : Vec4f(0,0.0362269469f,0,1);

			// TEMP: Load animation data for ready-player-me type avatars
			float foot_bottom_height = original_toe_pos[1] - 0.0362269469f; // Should be ~= 0

			if(results.batched_mesh)
			{
				// Do retargetting on a copy as we don't want to send the animation data with all animations from extracted_avatar_anim.bin to the server when uploading the mesh.
				AnimationData animation_data_copy = results.batched_mesh->animation_data;

				animation_data_copy.loadAndRetargetAnim(*gui_client->animation_manager.getAnimation("Idle.subanim", *gui_client->resource_manager));

				Vec4f new_toe_pos = animation_data_copy.getNodePositionModelSpace("LeftToe_End", /*use_retarget_adjustment=*/true);
				conPrint("new_toe_pos: " + new_toe_pos.toStringNSigFigs(4));

				foot_bottom_height = new_toe_pos[1] - 0.03f; // Height of foot bottom for avatar with retargetted animation, off ground.

				conPrint("foot_bottom_height: " + doubleToStringNSigFigs(foot_bottom_height, 4));
			}


			// Construct transformation to bring ready-player-me avatars to z-up and standing on the ground.
			// We want to translate the avatar down from 1.67 metres in the sky (which is the default substrata eye height), to the ground
			const Matrix4f pre_ob_to_world_matrix = Matrix4f::translationMatrix(0, 0, -1.67f - foot_bottom_height) * results.ob_to_world;

			// conPrint("processAvatarModelFile(): pre_ob_to_world_matrix: " + pre_ob_to_world_matrix.toString());

			gui_client->updateOurAvatarModel(results.batched_mesh, model_path, pre_ob_to_world_matrix, results.materials);
		}
		else
			throw glare::Exception("processFilePickerFile(): Invalid/unhandled pick_type_id: " + toString(pick_type_id));
	}
	catch(glare::Exception& e)
	{
		conPrint("Excep: " + e.what());

		gui_client->showErrorNotification(e.what());
	}
}
