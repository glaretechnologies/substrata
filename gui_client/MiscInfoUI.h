/*=====================================================================
MiscInfoUI.h
------------
Copyright Glare Technologies Limited 2022 -
=====================================================================*/
#pragma once


#include <opengl/ui/GLUI.h>
#include <opengl/ui/GLUIButton.h>
#include <opengl/ui/GLUITextButton.h>
#include <opengl/ui/GLUICallbackHandler.h>
#include <opengl/ui/GLUITextView.h>


class GUIClient;


/*=====================================================================
MiscInfoUI
----------
For showing admin messages from server etc.
=====================================================================*/
class MiscInfoUI : public GLUICallbackHandler
{
public:
	MiscInfoUI();
	~MiscInfoUI();

	void create(GUIClient* gui_client_, GLUIRef gl_ui_);
	void destroy();

	void setVisible(bool visible);

	void createMovementButtonIfNotCreated(); // Creates the on-screen movement (direction pad) button.  Called on touch input.

	// Touch layout (see GUIClient::useTouchLayout()): the movement button is in the bottom left corner, and these buttons are along the bottom
	// of the screen.  See computeTouchBottomRowButtonBotLeft().
	enum TouchBottomRowSlot
	{
		TouchSlot_Vehicle,
		TouchSlot_PhotoMode,
		TouchSlot_Microphone,
		TouchSlot_GesturesExpand,
		TouchSlot_NumSlots
	};

	static Rect2f computeMovementButtonRect(GLUI& gl_ui);
	static float computeTouchBottomRowCentreY(GLUI& gl_ui);
	static Vec2f computeTouchBottomRowButtonBotLeft(GLUI& gl_ui, TouchBottomRowSlot slot, const Vec2f& button_dims);

	void showLogInAndSignUpButtons();
	void showLoggedInButton(const std::string& username);

	void think();

	void showServerAdminMessage(const std::string& msg);

	void showVehicleSpeed(float speed_km_per_h);
	void showVehicleInfo(const std::string& info);
	void hideVehicleSpeed();

	void viewportResized(int w, int h);

	virtual void eventOccurred(GLUICallbackEvent& event) override; // From GLUICallbackHandler

private:
	void updateWidgetPositions();

	GUIClient* gui_client;

	GLUITextButtonRef login_button;
	GLUITextButtonRef signup_button;
	GLUITextButtonRef logged_in_button; // shows 'logged in as USERNAME'
	GLUIButtonRef avatar_button;

public:
	GLUIButtonRef movement_button;
private:
	GLUITextViewRef admin_msg_text_view;

	std::vector<GLUITextViewRef> prebuilt_digits;

	GLUITextViewRef unit_string_view; // e.g. km/h

	GLUIRef gl_ui;

	bool visible;
};
