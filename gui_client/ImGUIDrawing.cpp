/*=====================================================================
ImGUIDrawing.cpp
----------------
Copyright Glare Technologies Limited 2026 -
=====================================================================*/
#include "ImGUIDrawing.h"


#include "GUIClient.h"
#include <utils/ConPrint.h>
#include <utils/StringUtils.h>
#include <imgui.h>


ImGUIDrawing::ImGUIDrawing(GUIClient* gui_client_)
:	gui_client(gui_client_),
	show_frame_time_graphs(false),
	do_graphics_diagnostics(false),
	do_physics_diagnostics(false),
	do_terrain_diagnostics(false),
	do_memory_diagnostics(false),
	first_draw(true)
{
}


ImGUIDrawing::~ImGUIDrawing()
{
}


static int cur_debug_tex_index = 0;
static bool ssao_enabled = false;
static int cur_msaa_option = 2; //gui_client->opengl_engine->getMSAASamples();
static int cur_shadow_map_detail_index = 1;


void ImGUIDrawing::drawWindows(double last_timerEvent_CPU_work_elapsed, double last_updateGL_time)
{
	if(first_draw)
	{
		ssao_enabled = gui_client->opengl_engine->isSSAOEnabled();
		if(gui_client->settings)
		{
			do_graphics_diagnostics = gui_client->settings->getBoolValue("imgui/do_graphics_diagnostics", false);
			do_physics_diagnostics  = gui_client->settings->getBoolValue("imgui/do_physics_diagnostics",  false);
			do_terrain_diagnostics  = gui_client->settings->getBoolValue("imgui/do_terrain_diagnostics",  false);
			do_memory_diagnostics   = gui_client->settings->getBoolValue("imgui/do_memory_diagnostics",   false);
		}
		first_draw = false;
	}
	//ImGui::ShowDemoWindow();

	const ImVec2 display_size = ImGui::GetIO().DisplaySize;
	const float win_w = (display_size.x > 0.f) ? myMin(600.f, myMax(200.f, display_size.x - 20.f)) : 600.f;
	const float win_h = (display_size.y > 0.f) ? myMin(900.f, myMax(200.f, display_size.y - 20.f)) : 900.f;
	const float win_x = (display_size.x > 0.f) ? myMin(400.f, myMax(10.f, display_size.x - win_w - 10.f)) : 400.f;
	const float win_y = 10.f;
	ImGui::SetNextWindowPos(ImVec2(win_x, win_y), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(ImVec2(win_w, win_h), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowCollapsed(false, ImGuiCond_FirstUseEver);
	if(ImGui::Begin("Info"))
	{
		// Allow touch drag-scrolling anywhere on the window body (outside active widgets like scrollbars/combos).
		if(gui_client->last_input_was_touch && ImGui::IsWindowHovered() && ImGui::IsMouseDragging(ImGuiMouseButton_Left) && !ImGui::IsAnyItemActive())
			ImGui::SetScrollY(ImGui::GetScrollY() - ImGui::GetIO().MouseDelta.y);

		ImGui::Checkbox("Draw chunks", &gui_client->draw_chunks);

		ImGui::SetNextItemOpen(true, ImGuiCond_FirstUseEver);
		if(ImGui::CollapsingHeader("Graphics engine"))
		{
			if(ImGui::Checkbox("use SSR and SSGI", &ssao_enabled))
				gui_client->opengl_engine->setSSAOEnabled(ssao_enabled);

			const char* MSAA_options[] = { "Disabled", "2", "4", "8", "16" };
			const int MSAA_vals[] = { -1, 2, 4, 8, 16 };

			if(ImGui::Combo("MSAA", &cur_msaa_option, MSAA_options, staticArrayNumElems(MSAA_options)))
			{
				gui_client->opengl_engine->setMSAASamples(MSAA_vals[cur_msaa_option]);
			}

			const char* shadow_map_detail_levels[] = { 
				"low (1024 * 1024)",
				"medium (2048 * 2048)",
				"high (4096 * 4096)",
				"ultra (8192 * 8192)",
			};
			if(ImGui::Combo("shadow map details", &cur_shadow_map_detail_index, shadow_map_detail_levels, staticArrayNumElems(shadow_map_detail_levels)))
				gui_client->opengl_engine->setShadowMappingDetail((OpenGLEngineSettings::ShadowMappingDetail)cur_shadow_map_detail_index);

			if(ImGui::Button("show shadow mapping AABBs"))
				gui_client->opengl_engine->showShadowMappingDebugAABBs();


			const char** names      = gui_client->opengl_engine->getDebugPassViewNames();
			const size_t names_size = gui_client->opengl_engine->getDebugPassViewNamesSize();

			if(ImGui::Combo("Debug pass view", &cur_debug_tex_index, names, (int)names_size))
			{
				gui_client->opengl_engine->setCurDebugTexIndex(cur_debug_tex_index);
			}

			ImGui::Spacing();

			ImGui::SetNextItemOpen(true, ImGuiCond_FirstUseEver);
			if(ImGui::CollapsingHeader("Irradiance probes"))
			{
				ImGui::Checkbox("use probes", &gui_client->opengl_engine->use_probe_grid);
				ImGui::Checkbox("use probe visibility", &gui_client->opengl_engine->use_probe_visibility);
				ImGui::Checkbox("draw debug spheres", &gui_client->opengl_engine->draw_probe_debug_spheres);
				ImGui::Checkbox("update probes", &gui_client->opengl_engine->probe_updates_enabled);

#if !defined(EMSCRIPTEN) // debugDumpProbeCapture() uses glReadPixels on a float buffer, so it's desktop-only.
				// Capture has to run after draw(), since the env shader reads sun direction and radiance from the
				// per-frame MaterialCommonUniforms block.  Deferred to just after draw() next frame.
				if(ImGui::Button("capture probe at camera"))
				{
					try
					{
						const std::string dir = "d:/files";

						gui_client->opengl_engine->captureProbe(gui_client->cam_controller.getPosition().toVec4fPoint());
						gui_client->opengl_engine->debugDumpProbeCapture(dir + "/probe_capture.exr");

						// Convolve into probe 1.  Probe 0 is the global sky probe, which the sky bake owns.
						gui_client->opengl_engine->convolveProbeCaptureToTile(/*probe_index=*/1);
						gui_client->opengl_engine->debugDumpProbeAtlas(dir + "/probe_atlas.exr");

						last_probe_capture_msg = "Wrote probe_capture and probe_atlas to " + dir;
					}
					catch(glare::Exception& e)
					{
						last_probe_capture_msg = "Capture failed: " + e.what();
					}
				}

				if(ImGui::Button("clear probe irradiance atlas"))
				{
					try
					{
						gui_client->opengl_engine->clearProbeIrradianceAtlas();
					}
					catch(glare::Exception& e)
					{
						last_probe_capture_msg = "clearProbeIrradianceAtlas failed: " + e.what();
					}
				}

				if(ImGui::Button("capture complete probe grid at camera"))
				{
					try
					{
						Timer capture_timer;
						gui_client->opengl_engine->captureProbeGrid(gui_client->cam_controller.getPosition().toVec4fPoint());
						const double elapsed = capture_timer.elapsed();

						gui_client->opengl_engine->debugDumpProbeAtlas("d:/files/probe_atlas.exr");

						last_probe_capture_msg = "Captured probe grid in " + doubleToStringNDecimalPlaces(elapsed * 1000.0, 1) + " ms";
					}
					catch(glare::Exception& e)
					{
						last_probe_capture_msg = "Grid capture failed: " + e.what();
					}
				}

				//if(ImGui::Button("capture probe grid at camera"))
				// capture_probe_grid_at_camera = true;

				if(!last_probe_capture_msg.empty())
					ImGui::TextUnformatted(last_probe_capture_msg.c_str());
#endif // !defined(EMSCRIPTEN) 
			}
		} // end if (graphics engine) section

		ImGui::TextColored(ImVec4(1,1,0,1), "Stats");
		ImGui::TextUnformatted(("FPS: " + doubleToStringNDecimalPlaces(gui_client->last_fps, 1)).c_str());

		ImGui::SetNextItemOpen(true, ImGuiCond_FirstUseEver);
		if(ImGui::CollapsingHeader("Diagnostics"))
		{
			bool diag_changed = false;
			if(ImGui::Checkbox("graphics", &do_graphics_diagnostics)) { diag_changed = true; if(gui_client->settings) gui_client->settings->setBoolValue("imgui/do_graphics_diagnostics", do_graphics_diagnostics); }
			if(ImGui::Checkbox("physics",  &do_physics_diagnostics))  { diag_changed = true; if(gui_client->settings) gui_client->settings->setBoolValue("imgui/do_physics_diagnostics",  do_physics_diagnostics); }
			if(ImGui::Checkbox("terrain",  &do_terrain_diagnostics))  { diag_changed = true; if(gui_client->settings) gui_client->settings->setBoolValue("imgui/do_terrain_diagnostics",  do_terrain_diagnostics); }
			if(ImGui::Checkbox("memory",   &do_memory_diagnostics))   { diag_changed = true; if(gui_client->settings) gui_client->settings->setBoolValue("imgui/do_memory_diagnostics",   do_memory_diagnostics); }

			if((diagnostics_timer.elapsed() > 1.0) || diag_changed)
			{
				last_diagnostics = gui_client->getDiagnosticsString(do_graphics_diagnostics, do_physics_diagnostics, do_terrain_diagnostics, do_memory_diagnostics, last_timerEvent_CPU_work_elapsed, last_updateGL_time);
				diagnostics_timer.reset();
			}

			ImGui::Checkbox("show frame time graphs", &show_frame_time_graphs); // The client creates/destroys its RenderStatsWidgets to match this flag.

			if(ImGui::Button("Print memory stats to console"))
				conPrint("\n" + gui_client->getMemoryDiagnosticsString());

			ImGui::TextUnformatted(last_diagnostics.c_str());
		}
	}
	ImGui::End();
}
