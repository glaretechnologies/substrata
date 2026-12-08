/*=====================================================================
GestureUI.cpp
-------------
Copyright Glare Technologies Limited 2021 -
=====================================================================*/
#include "GestureUI.h"


#include "GUIClient.h"
#include "GestureManagerUI.h"
#include <settings/SettingsStore.h>
#include <graphics/SRGBUtils.h>
#include <tracy/Tracy.hpp>


GestureUI::GestureUI()
:	gui_client(NULL),
	gestures_visible(false),
	vehicle_buttons_visible(false),
	untoggle_button_time(-1),
	close_gesture_manager_soon(false)
{}


GestureUI::~GestureUI()
{}


void GestureUI::create(GUIClient* gui_client_, GLUIRef gl_ui_)
{
	ZoneScoped; // Tracy profiler

	gui_client = gui_client_;
	gl_ui = gl_ui_;

	gestures_visible        = gui_client->getSettingsStore()->getBoolValue("GestureUI/gestures_visible",        /*default val=*/false);
	vehicle_buttons_visible = false;

	// Start with the default gestures.  These can be overridden with the user's custom settings when they log in.
	this->gesture_settings = GestureSettings::defaultGestureSettings();

	rebuildGestureWidgets();

	{
		GLUIButton::CreateArgs args;
		args.tooltip = "Manage gestures";
		edit_gestures_button = new GLUIButton(*gl_ui, gui_client->resources_dir_path + "/buttons/plus.png", args);
		edit_gestures_button->handler = this;
		gl_ui->addWidget(edit_gestures_button);
	}

	// Create left and right tab buttons
	{
		GLUIButton::CreateArgs args;
		args.tooltip = "View gestures";
		expand_button = new GLUIButton(*gl_ui, gui_client->resources_dir_path + "/buttons/Waving 1.png", args);
		expand_button->handler = this;
		gl_ui->addWidget(expand_button);
	}
	
	{
		GLUIButton::CreateArgs args;
		args.tooltip = "Hide gestures";
		collapse_button = new GLUIButton(*gl_ui, gui_client->resources_dir_path + "/buttons/right_tab.png", args);
		collapse_button->handler = this;
		gl_ui->addWidget(collapse_button);
	}
	
	{
		{
			GLUIButton::CreateArgs args;
			args.tooltip = "Summon vehicle";
			vehicle_button = new GLUIButton(*gl_ui, gui_client->resources_dir_path + "/buttons/bike.png", args);
			vehicle_button->handler = this;
			gl_ui->addWidget(vehicle_button);
		}

		{
			GLUITextButton::CreateArgs args;
			args.tooltip = "Summon bike";
			summon_bike_button = new GLUITextButton(*gl_ui, "Summon bike", args);
			summon_bike_button->setVisible(vehicle_buttons_visible);
			summon_bike_button->handler = this;
			gl_ui->addWidget(summon_bike_button);
		}
		{
			GLUITextButton::CreateArgs args;
			args.tooltip = "Summon car";
			summon_car_button = new GLUITextButton(*gl_ui, "Summon car", args);
			summon_car_button->setVisible(vehicle_buttons_visible);
			summon_car_button->handler = this;
			gl_ui->addWidget(summon_car_button);
		}
		{
			GLUITextButton::CreateArgs args;
			args.tooltip = "Summon boat";
			summon_boat_button = new GLUITextButton(*gl_ui, "Summon boat", args);
			summon_boat_button->setVisible(vehicle_buttons_visible);
			summon_boat_button->handler = this;
			gl_ui->addWidget(summon_boat_button);
		}
		{
			GLUITextButton::CreateArgs args;
			args.tooltip = "Summon jet ski";
			summon_jetski_button = new GLUITextButton(*gl_ui, "Summon jet ski", args);
			summon_jetski_button->setVisible(vehicle_buttons_visible);
			summon_jetski_button->handler = this;
			gl_ui->addWidget(summon_jetski_button);
		}
		{
			GLUITextButton::CreateArgs args;
			args.tooltip = "Summon snowboard";
			summon_snowboard_button = new GLUITextButton(*gl_ui, "Summon snowboard", args);
			summon_snowboard_button->setVisible(vehicle_buttons_visible);
			summon_snowboard_button->handler = this;
			gl_ui->addWidget(summon_snowboard_button);
		}
		{
			GLUITextButton::CreateArgs args;
			args.tooltip = "Summon hovercar";
			summon_hovercar_button = new GLUITextButton(*gl_ui, "Summon hovercar", args);
			summon_hovercar_button->setVisible(vehicle_buttons_visible);
			summon_hovercar_button->handler = this;
			gl_ui->addWidget(summon_hovercar_button);
		}

		{
			GLUIButton::CreateArgs args;
			args.tooltip = "Hide vehicles";
			collapse_vehicle_button = new GLUIButton(*gl_ui, gui_client->resources_dir_path + "/buttons/down_tab.png", args);
			collapse_vehicle_button->handler = this;
			collapse_vehicle_button->setVisible(vehicle_buttons_visible);
			gl_ui->addWidget(collapse_vehicle_button);
		}

	}
	
	{
		GLUIButton::CreateArgs args;
		args.tooltip = "Photo mode";
		photo_mode_button = new GLUIButton(*gl_ui, gui_client->resources_dir_path + "/buttons/Selfie.png", args);
		photo_mode_button->toggleable = true;
		photo_mode_button->handler = this;
		gl_ui->addWidget(photo_mode_button);
	}
	
	{	
		GLUIButton::CreateArgs args;
		args.tooltip = "Enable microphone for voice chat";
		microphone_button = new GLUIButton(*gl_ui, gui_client->resources_dir_path + "/buttons/microphone.png", args);
		microphone_button->toggleable = true;
		microphone_button->handler = this;
		gl_ui->addWidget(microphone_button);
	}

	{	
		mic_level_image = new GLUIImage(*gl_ui, ""/*gui_client->base_dir_path + "/resources/buttons/mic_level.png"*/, "Microphone input indicator");
		gl_ui->addWidget(mic_level_image);
	}

	updateWidgetPositions();
}


void GestureUI::destroy()
{
	checkRemoveAndDeleteWidget(gl_ui, edit_gestures_button);
	gesture_manager = NULL;

	checkRemoveAndDeleteWidget(gl_ui, expand_button);
	checkRemoveAndDeleteWidget(gl_ui, collapse_button);
	checkRemoveAndDeleteWidget(gl_ui, vehicle_button);
	checkRemoveAndDeleteWidget(gl_ui, photo_mode_button);
	checkRemoveAndDeleteWidget(gl_ui, microphone_button);
	checkRemoveAndDeleteWidget(gl_ui, mic_level_image);
	checkRemoveAndDeleteWidget(gl_ui, summon_bike_button);
	checkRemoveAndDeleteWidget(gl_ui, summon_car_button);
	checkRemoveAndDeleteWidget(gl_ui, summon_boat_button);
	checkRemoveAndDeleteWidget(gl_ui, summon_jetski_button);
	checkRemoveAndDeleteWidget(gl_ui, summon_snowboard_button);
	checkRemoveAndDeleteWidget(gl_ui, summon_hovercar_button);
	checkRemoveAndDeleteWidget(gl_ui, collapse_vehicle_button);

	for(size_t i=0; i<gesture_buttons.size(); ++i)
		gl_ui->removeWidget(gesture_buttons[i]);
	gesture_buttons.resize(0);

	gl_ui = NULL;
}


void GestureUI::rebuildGestureWidgets()
{
	// Remove existing gesture buttons (if any)
	for(size_t i=0; i<gesture_buttons.size(); ++i)
		gl_ui->removeWidget(gesture_buttons[i]);
	gesture_buttons.resize(0);


	// Add gesture buttons
	for(size_t i=0; i<gesture_settings.gesture_settings.size(); ++i)
	{
		const SingleGestureSettings& setting = gesture_settings.gesture_settings[i];

		const std::string gesture_name = setting.friendly_name;

		const std::string tex_name = GestureSettings::isDefaultGestureName(setting.friendly_name) ? setting.friendly_name : "Waving 1";

		GLUIButton::CreateArgs args;
		args.tooltip = gesture_name;
		GLUIButtonRef button = new GLUIButton(*gl_ui,  gui_client->resources_dir_path + "/buttons/" + tex_name + ".png", args);
		button->toggleable = true;
		button->client_data = gesture_name;
		button->handler = this;
		gl_ui->addWidget(button);

		gesture_buttons.push_back(button);
	}
}


void GestureUI::think()
{
	if(gl_ui.nonNull())
	{
		// Untoggle gesture buttons if we have reached untoggle_button_time.
		if((untoggle_button_time > 0) && (timer.elapsed() >= untoggle_button_time))
		{
			for(size_t i=0; i<gesture_buttons.size(); ++i)
				gesture_buttons[i]->setToggled(false);

			untoggle_button_time = -1;
		}
	}

	if(gesture_manager)
		gesture_manager->think();

	if(close_gesture_manager_soon)
	{
		gesture_manager = nullptr;
		close_gesture_manager_soon = false;
	}
}


void GestureUI::setCurrentGestureSettings(const GestureSettings& gesture_settings_)
{
	gesture_settings = gesture_settings_;

	rebuildGestureWidgets();

	updateWidgetPositions();
}


//bool GestureUI::handleMouseClick(const Vec2f& gl_coords)
//{
//	if(gl_ui.nonNull())
//		return gl_ui->handleMouseClick(gl_coords);
//	else
//		return false;
//}
//
//
//bool GestureUI::handleMouseMoved(const Vec2f& gl_coords)
//{
//	if(gl_ui.nonNull())
//		return gl_ui->handleMouseMoved(gl_coords);
//	else
//		return false;
//}


static const float BUTTON_W_PIXELS = 50;

void GestureUI::updateWidgetPositions()
{
	if(gl_ui.nonNull())
	{
		if(gesture_manager)
			gesture_manager->updateWidgetPositions();

		const float min_max_y = gl_ui->getViewportMinMaxY();

		const float BUTTON_W = gl_ui->getUIWidthForDevIndepPixelWidth(BUTTON_W_PIXELS);

		const float BUTTON_H = BUTTON_W;
		const float SPACING = BUTTON_W * 0.28f;

		const bool touch_layout = gui_client->useTouchLayout();

		// On narrow screens (e.g. phones), the gesture buttons may intefere with other buttons or even go offscreen to the left.  So arrange more vertically, with less per line.
		const int NUM_BUTTONS_PER_ROW = ((BUTTON_W * 7 + SPACING * 7) < 0.8f) ? 7 : 3;
		const float GESTURES_LEFT_X = gestures_visible ? (1 - (BUTTON_W * NUM_BUTTONS_PER_ROW + SPACING * NUM_BUTTONS_PER_ROW)) : 1000;

		float gestures_bottom_margin;
		if(touch_layout)
			gestures_bottom_margin = MiscInfoUI::computeMovementButtonRect(*gl_ui).getMax().y + min_max_y + SPACING; // Above the bottom row of buttons.
		else
			gestures_bottom_margin = (GESTURES_LEFT_X < 0.3f) ? gl_ui->getUIWidthForDevIndepPixelWidth(120) : SPACING; // If gesture buttons would overlap with other buttons (e.g. on narrow screens), move up.
		float max_gesture_buttons_y = -min_max_y + gestures_bottom_margin;
		for(size_t i=0; i<gesture_buttons.size(); ++i)
		{
			const float x = (i % NUM_BUTTONS_PER_ROW) * (BUTTON_W + SPACING) + GESTURES_LEFT_X;
			const float y = (i / NUM_BUTTONS_PER_ROW) * (BUTTON_H + SPACING);
			gesture_buttons[i]->setPosAndDims(Vec2f(x, -min_max_y + y + gestures_bottom_margin), Vec2f(BUTTON_W, BUTTON_H));
			gesture_buttons[i]->setVisible(gestures_visible);
			max_gesture_buttons_y = myMax(max_gesture_buttons_y, gesture_buttons[i]->getRect().getMax().y);
		}

		edit_gestures_button->setPosAndDims(Vec2f(GESTURES_LEFT_X, max_gesture_buttons_y + SPACING), Vec2f(gl_ui->getUIWidthForDevIndepPixelWidth(40)));

		if(collapse_button)
		{
			const float TAB_BUTTON_W = gl_ui->getUIWidthForDevIndepPixelWidth(40/*35*/);

			static const float collapse_button_w_px = 20;
			static const float collapse_button_h_px = 50;
			const float collapse_button_w = gl_ui->getUIWidthForDevIndepPixelWidth(collapse_button_w_px); // for vertical collapse button (left / right)
			const float collapse_button_h = gl_ui->getUIWidthForDevIndepPixelWidth(collapse_button_h_px);

			const float num_gesture_button_rows = (float)Maths::roundedUpDivide((int)gesture_buttons.size(), NUM_BUTTONS_PER_ROW);
			collapse_button->setPosAndDims(Vec2f(GESTURES_LEFT_X - collapse_button_w - SPACING, -min_max_y + num_gesture_button_rows * (BUTTON_H + SPACING) - SPACING - collapse_button_h + gestures_bottom_margin), Vec2f(collapse_button_w, collapse_button_h));

			const Vec2f tab_button_dims(TAB_BUTTON_W, TAB_BUTTON_W);
			const Vec2f button_dims(BUTTON_W, BUTTON_H);

			Vec2f expand_button_pos, vehicle_button_pos, photo_mode_button_pos, mic_button_pos;
			if(touch_layout)
			{
				expand_button_pos     = MiscInfoUI::computeTouchBottomRowButtonBotLeft(*gl_ui, MiscInfoUI::TouchSlot_GesturesExpand, tab_button_dims);
				vehicle_button_pos    = MiscInfoUI::computeTouchBottomRowButtonBotLeft(*gl_ui, MiscInfoUI::TouchSlot_Vehicle,        button_dims);
				photo_mode_button_pos = MiscInfoUI::computeTouchBottomRowButtonBotLeft(*gl_ui, MiscInfoUI::TouchSlot_PhotoMode,      button_dims);
				mic_button_pos        = MiscInfoUI::computeTouchBottomRowButtonBotLeft(*gl_ui, MiscInfoUI::TouchSlot_Microphone,     button_dims);
			}
			else
			{
				expand_button_pos     = Vec2f(1 - TAB_BUTTON_W - SPACING, -min_max_y + SPACING);
				vehicle_button_pos    = Vec2f(-BUTTON_W * 1.5f - SPACING, -min_max_y + SPACING);
				photo_mode_button_pos = vehicle_button_pos    + Vec2f(BUTTON_W + SPACING, 0);
				mic_button_pos        = photo_mode_button_pos + Vec2f(BUTTON_W + SPACING, 0);
			}

			expand_button->setPosAndDims(expand_button_pos, tab_button_dims);
			expand_button->setVisible(!gestures_visible);

			vehicle_button->setPosAndDims(vehicle_button_pos, button_dims);
			photo_mode_button->setPosAndDims(photo_mode_button_pos, button_dims);
			microphone_button->setPosAndDims(mic_button_pos, button_dims);

			mic_level_image->setPosAndDims(mic_button_pos + Vec2f(BUTTON_W * 0.8f, BUTTON_H * 0.2f), Vec2f(BUTTON_H * 0.2f, 0));

			const float vehicle_button_x = vehicle_button_pos.x;
			if(vehicle_buttons_visible)
			{
				summon_snowboard_button->setPos(Vec2f(vehicle_button_x, vehicle_button_pos.y + BUTTON_H + SPACING));
				summon_jetski_button  ->setPos(Vec2f(vehicle_button_x, summon_snowboard_button->rect.getMax().y + SPACING));
				summon_boat_button    ->setPos(Vec2f(vehicle_button_x, summon_jetski_button->rect.getMax().y + SPACING));
				summon_hovercar_button->setPos(Vec2f(vehicle_button_x, summon_boat_button->rect.getMax().y + SPACING));
				summon_car_button     ->setPos(Vec2f(vehicle_button_x, summon_hovercar_button->rect.getMax().y + SPACING));
				summon_bike_button    ->setPos(Vec2f(vehicle_button_x, summon_car_button->rect.getMax().y + SPACING));

				collapse_vehicle_button->setPosAndDims(Vec2f(vehicle_button_x, summon_bike_button->rect.getMax().y + SPACING), Vec2f(collapse_button_h, collapse_button_w));
			}
		}
	}
}


void GestureUI::viewportResized(int w, int h)
{
	if(gl_ui.nonNull())
	{
		updateWidgetPositions();
	}
}


void GestureUI::setVisible(bool visible)
{
	if(gl_ui.nonNull())
	{
		for(size_t i=0; i<gesture_buttons.size(); ++i)
			gesture_buttons[i]->setVisible(visible);

		edit_gestures_button->setVisible(visible);

		collapse_button->setVisible(visible);
		expand_button->setVisible(visible);
		vehicle_button->setVisible(visible);
		photo_mode_button->setVisible(visible);
		microphone_button->setVisible(visible);
		mic_level_image->setVisible(visible);
	}
}


void GestureUI::eventOccurred(GLUICallbackEvent& event)
{
	if(gui_client)
	{
		GLUIButton* button = dynamic_cast<GLUIButton*>(event.widget);
		if(button)
		{
			for(size_t i=0; i<gesture_settings.gesture_settings.size(); ++i)
			{
				const std::string gesture_name = gesture_settings.gesture_settings[i].friendly_name;
				if(gesture_name == event.widget->client_data)
				{
					event.accepted = true;

					const URLString& anim_URL = gesture_settings.gesture_settings[i].anim_URL;
					const uint32 gesture_flags = gesture_settings.gesture_settings[i].flags;

					const bool loop			= BitUtils::isBitSet(gesture_flags, SingleGestureSettings::FLAG_LOOP);

					if(button->toggleable)
					{
						if(button->toggled)
						{
							gui_client->performGestureClicked(gesture_name, anim_URL, gesture_flags);

							if(!loop)
								untoggle_button_time = timer.elapsed() + gesture_settings.gesture_settings[i].anim_duration; // Make button untoggle when gesture has finished.
							else
								untoggle_button_time = -1;
						}
						else
							gui_client->stopGestureClicked(gesture_name);
					}
					else
						gui_client->performGestureClicked(gesture_name, anim_URL, gesture_flags);

					// Untoggle any other toggled buttons.
					for(size_t z=0; z<gesture_buttons.size(); ++z)
						if(gesture_buttons[z] != button && gesture_buttons[z]->toggleable)
							gesture_buttons[z]->setToggled(false);
				}
			}

			if(button == expand_button.ptr())
			{
				event.accepted = true;
				gestures_visible = true;
				updateWidgetPositions();
				gui_client->getSettingsStore()->setBoolValue("GestureUI/gestures_visible", gestures_visible);
			}
			else if(button == collapse_button.ptr())
			{
				event.accepted = true;
				gestures_visible = false;
				updateWidgetPositions();
				gui_client->getSettingsStore()->setBoolValue("GestureUI/gestures_visible", gestures_visible);
			}
			else if(button == vehicle_button.ptr())
			{
				event.accepted = true;
				vehicle_buttons_visible = !vehicle_buttons_visible;
				summon_bike_button->setVisible(vehicle_buttons_visible);
				summon_car_button->setVisible(vehicle_buttons_visible);
				summon_boat_button->setVisible(vehicle_buttons_visible);
				summon_jetski_button->setVisible(vehicle_buttons_visible);
				summon_snowboard_button->setVisible(vehicle_buttons_visible);
				summon_hovercar_button->setVisible(vehicle_buttons_visible);
				collapse_vehicle_button->setVisible(vehicle_buttons_visible);

				updateWidgetPositions();
			}
			else if(button == collapse_vehicle_button.ptr())
			{
				event.accepted = true;
				vehicle_buttons_visible = false;
				summon_bike_button->setVisible(vehicle_buttons_visible);
				summon_car_button->setVisible(vehicle_buttons_visible);
				summon_boat_button->setVisible(vehicle_buttons_visible);
				summon_jetski_button->setVisible(vehicle_buttons_visible);
				summon_snowboard_button->setVisible(vehicle_buttons_visible);
				summon_hovercar_button->setVisible(vehicle_buttons_visible);
				collapse_vehicle_button->setVisible(vehicle_buttons_visible);

				updateWidgetPositions();
			}
			else if(button == photo_mode_button.ptr())
			{
				event.accepted = true;
				//gui_client->setSelfieModeEnabled(photo_mode_button->toggled);
				gui_client->setPhotoModeEnabled(photo_mode_button->toggled);
			}
			else if(button == microphone_button.ptr())
			{
				event.accepted = true;
				gui_client->setMicForVoiceChatEnabled(microphone_button->toggled);

				if(microphone_button->toggled)
					microphone_button->tooltip = "Disable microphone for voice chat";
				else
					microphone_button->tooltip = "Enable microphone for voice chat";
			}
		}

		if(event.widget == edit_gestures_button.ptr())
		{
			// hide gestures
			event.accepted = true;
			gestures_visible = false;
			updateWidgetPositions();
			gui_client->getSettingsStore()->setBoolValue("GestureUI/gestures_visible", gestures_visible);

			if(!gesture_manager)
			{
				gesture_manager = new GestureManagerUI(gui_client, gl_ui, this->gesture_settings);

				updateWidgetPositions();
			}
		}

		bool hide_vehicle_buttons = false;
		if(event.widget == summon_bike_button.ptr())
		{
			event.accepted = true;
			try
			{
				gui_client->summonBike();
			}
			catch(glare::Exception& e)
			{
				gui_client->showErrorNotification(e.what());
			}
			hide_vehicle_buttons = true;
		}
		else if(event.widget == summon_car_button.ptr())
		{
			event.accepted = true;
			try
			{
				gui_client->summonCar();
			}
			catch(glare::Exception& e)
			{
				gui_client->showErrorNotification(e.what());
			}
			hide_vehicle_buttons = true;
		}
		else if(event.widget == summon_boat_button.ptr())
		{
			event.accepted = true;
			try
			{
				gui_client->summonBoat();
			}
			catch(glare::Exception& e)
			{
				gui_client->showErrorNotification(e.what());
			}
			hide_vehicle_buttons = true;
		}
		else if(event.widget == summon_jetski_button.ptr())
		{
			event.accepted = true;
			try
			{
				gui_client->summonJetSki();
			}
			catch(glare::Exception& e)
			{
				gui_client->showErrorNotification(e.what());
			}
			hide_vehicle_buttons = true;
		}
		else if(event.widget == summon_snowboard_button.ptr())
		{
			event.accepted = true;
			try
			{
				gui_client->summonSnowboard();
			}
			catch(glare::Exception& e)
			{
				gui_client->showErrorNotification(e.what());
			}
			hide_vehicle_buttons = true;
		}
		else if(event.widget == summon_hovercar_button.ptr())
		{
			event.accepted = true;
			try
			{
				gui_client->summonHovercar();
			}
			catch(glare::Exception& e)
			{
				gui_client->showErrorNotification(e.what());
			}
			hide_vehicle_buttons = true;
		}

		if(hide_vehicle_buttons)
		{
			vehicle_buttons_visible = false;
			summon_bike_button->setVisible(vehicle_buttons_visible);
			summon_car_button->setVisible(vehicle_buttons_visible);
			summon_boat_button->setVisible(vehicle_buttons_visible);
			summon_jetski_button->setVisible(vehicle_buttons_visible);
			summon_snowboard_button->setVisible(vehicle_buttons_visible);
			summon_hovercar_button->setVisible(vehicle_buttons_visible);
			collapse_vehicle_button->setVisible(vehicle_buttons_visible);
			updateWidgetPositions();
		}
	}
}


void GestureUI::stopAnyGesturePlaying()
{
	// Untoggle any toggled buttons.
	for(size_t z=0; z<gesture_buttons.size(); ++z)
		gesture_buttons[z]->setToggled(false);

	untoggle_button_time = -1;
}


//void GestureUI::turnOffSelfieMode()
//{
//	selfie_button->setToggled(false);
//	gui_client->setSelfieModeEnabled(selfie_button->toggled);
//}


void GestureUI::untoggleMicButton()
{
	if(microphone_button.nonNull())
		microphone_button->setToggled(false);
}


void GestureUI::setCurrentMicLevel(float linear_level, float display_level)
{
	if(mic_level_image.nonNull())
	{
		const float BUTTON_W = gl_ui->getUIWidthForDevIndepPixelWidth(BUTTON_W_PIXELS);
		const float BUTTON_H = BUTTON_W;

		mic_level_image->setDims(Vec2f(BUTTON_W * 0.14f, BUTTON_H * display_level * 0.6f));

		// Show a green bar that changes to red if the amplitude gets too close to 1.
		const Colour3f green = toLinearSRGB(Colour3f(0, 54.5f/100, 8.6f/100));
		const Colour3f red   = toLinearSRGB(Colour3f(78.7f / 100, 0, 0));

		mic_level_image->setColour(Maths::lerp(green, red, Maths::smoothStep(0.9f, 0.95f, linear_level)));
	}
}


void GestureUI::setPhotoModeEnabledUIState(bool enabled)
{
	this->photo_mode_button->setToggled(enabled);
}


void GestureUI::closeGestureManagerSoon()
{
	close_gesture_manager_soon = true;
}


void GestureUI::handleAnimationFilePickedFromEmscripten(const std::string& local_anim_path)
{
	if(gesture_manager)
		gesture_manager->handleAnimationFilePickedFromEmscripten(local_anim_path);
}
