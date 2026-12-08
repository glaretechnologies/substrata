/*=====================================================================
ChatUI.h
--------
Copyright Glare Technologies Limited 2024 -
=====================================================================*/
#pragma once


#include <opengl/ui/GLUI.h>
#include <opengl/ui/GLUIButton.h>
#include <opengl/ui/GLUICallbackHandler.h>
#include <opengl/ui/GLUITextView.h>
#include <opengl/ui/GLUIImage.h>
#include <opengl/ui/GLUILineEdit.h>
#include <opengl/ui/GLUIGridContainer.h>
#include "ClientThread.h"
#include <list>


class GUIClient;
class Avatar;


/*=====================================================================
ChatUI
------

=====================================================================*/
class ChatUI : public GLUICallbackHandler
{
public:
	ChatUI();
	~ChatUI();

	void create(GUIClient* gui_client_, GLUIRef gl_ui_);
	void destroy();

	void setVisible(bool visible);

	void appendMessage(const std::string& avatar_name, const Colour3f& avatar_colour, const std::string& msg);

	void viewportResized(int w, int h);

	void setDrawAreaBottomLeftY(float draw_area_bottom_left_y);

	void handleMouseMoved(MouseEvent& mouse_event);

	virtual void eventOccurred(GLUICallbackEvent& event);
private:
	bool isInitialisedFully();
	float computeWidgetWidth();
	float computeWidgetHeight();

	struct ChatMessage
	{
		Colour3f avatar_colour;
		std::string avatar_name, msg;

		//GLUITextViewRef name_text;
		GLUITextViewRef msg_text;
	};

	void setWidgetVisibilityForExpanded();
	void updateWidgetTransforms();
	void recreateMessageTextViews();
	void recreateTextViewsForMessage(ChatMessage& msg, int row_index);
	void removeOldestMessage();
	void removeMessagesThatDontFitOnScreen();


	std::list<ChatMessage> messages;

	bool expanded;
	bool visible;
	GLUIGridContainerRef grid_container;
	GLUIButtonRef collapse_button;
	GLUIButtonRef expand_button;
	Vec2i last_viewport_dims;
	GUIClient* gui_client;
	GLUIRef gl_ui;
	
	float draw_area_bottom_left_y;

	GLUILineEditRef chat_line_edit;
};
