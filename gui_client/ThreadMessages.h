/*=====================================================================
ThreadMessages.h
----------------
Copyright Glare Technologies Limited 2025 -
=====================================================================*/
#pragma once


#include <ThreadMessage.h>
#include <string>


enum GuiClientThreadMessages
{
	Msg_ModelLoadedThreadMessage,
	Msg_TextureLoadedThreadMessage,
	Msg_AudioLoadedThreadMessage,
	Msg_ScriptLoadedThreadMessage,
	Msg_ClientConnectingToServerMessage,
	Msg_ClientConnectedToServerMessage,
	Msg_AudioStreamToServerStartedMessage,
	Msg_AudioStreamToServerEndedMessage,
	Msg_RemoteClientAudioStreamToServerStarted,
	Msg_RemoteClientAudioStreamToServerEnded,
	Msg_ClientProtocolTooOldMessage,
	Msg_ClientDisconnectedFromServerMessage,
	Msg_AvatarIsHereMessage,
	Msg_AvatarCreatedMessage,
	Msg_AvatarPerformGestureMessage,
	Msg_AvatarStopGestureMessage,
	Msg_ChatMessage,
	Msg_ScriptedObMoveToMessage,
	Msg_ScriptPlaySoundMessage,
	Msg_ScriptEmitParticleBurstMessage,
	Msg_ServerScriptOutputMessage,
	Msg_InfoMessage,
	Msg_ErrorMessage,
	Msg_LogMessage,
	Msg_LoggedInMessage,
	Msg_LoggedOutMessage,
	Msg_SignedUpMessage,
	Msg_ServerAdminMessage,
	Msg_WorldSettingsReceivedMessage,
	Msg_WorldDetailsReceivedMessage,
	Msg_MapTilesResultReceivedMessage,
	Msg_UserSelectedObjectMessage,
	Msg_UserDeselectedObjectMessage,
	Msg_CreateObjectResponseMessage,
	Msg_GetFileMessage,
	Msg_NewResourceOnServerMessage,
	Msg_ResourceDownloadedMessage,
	Msg_TerrainChunkGeneratedMsg,
	Msg_WindNoiseLoaded,
	Msg_UserGearListMessage,
	Msg_BuilderAITextDeltaMessage,
	Msg_BuilderAIToolActivityMessage,
	Msg_BuilderAITurnCompleteMessage,
	Msg_BuilderAIErrorMessage,
	Msg_TerrainQueriesToProcessMessage,
	Msg_ModelLoadFailedThreadMessage,
	Msg_VideoSavedMessage,
	Msg_ResourceDownloadFailedMessage,
	Msg_ResourceBeingProcessedMessage,
	Msg_TextureUploadedMessage = 1000, // Should match the values from <opengl/OpenGLUploadThread.h>
	Msg_AnimatedTextureUpdated = 1001,
	Msg_GeometryUploadedMessage = 1002,
	Msg_OpenGLUploadErrorMessage = 1003,
};


class LogMessage : public ThreadMessage
{
public:
	LogMessage(const std::string& msg_) : ThreadMessage(Msg_LogMessage), msg(msg_) {}
	std::string msg;
};


class InfoMessage : public ThreadMessage
{
public:
	InfoMessage(const std::string& msg_) : ThreadMessage(Msg_InfoMessage), msg(msg_) {}
	std::string msg;
};


class ErrorMessage : public ThreadMessage
{
public:
	ErrorMessage(const std::string& msg_) : ThreadMessage(Msg_ErrorMessage), msg(msg_) {}
	std::string msg;
};


// Posted by the video encoding thread when it has finished, successfully or not.
class VideoSavedMessage : public ThreadMessage
{
public:
	VideoSavedMessage() : ThreadMessage(Msg_VideoSavedMessage), succeeded(false) {}
	bool succeeded;
	std::string video_path;
	std::string poster_path;
	std::string error_msg; // Set if !succeeded
};


//---------------- Builder AI messages, posted by ClientThread to the GUIClient ----------------

class BuilderAITextDeltaMessage : public ThreadMessage
{
public:
	BuilderAITextDeltaMessage(const std::string& text_) : ThreadMessage(Msg_BuilderAITextDeltaMessage), text(text_) {}
	std::string text;
};


class BuilderAIToolActivityMessage : public ThreadMessage
{
public:
	BuilderAIToolActivityMessage(const std::string& tool_name_) : ThreadMessage(Msg_BuilderAIToolActivityMessage), tool_name(tool_name_) {}
	std::string tool_name;
};


class BuilderAITurnCompleteMessage : public ThreadMessage
{
public:
	BuilderAITurnCompleteMessage() : ThreadMessage(Msg_BuilderAITurnCompleteMessage) {}
};


class BuilderAIErrorMessage : public ThreadMessage
{
public:
	BuilderAIErrorMessage(const std::string& msg_) : ThreadMessage(Msg_BuilderAIErrorMessage), msg(msg_) {}
	std::string msg;
};
