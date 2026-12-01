/*=====================================================================
ClientThread.h
--------------
Copyright Glare Technologies Limited 2024 -
=====================================================================*/
#pragma once


#include "ThreadMessages.h"
#include "../shared/WorldSettings.h"
#include "../shared/UID.h"
#include "../shared/UserID.h"
#include "../shared/Avatar.h"
#include "../shared/WorldDetails.h"
#include "../shared/GestureSettings.h"
#include "../shared/ParticleParams.h"
#include <networking/IPAddress.h>
#include <utils/MessageableThread.h>
#include <utils/Platform.h>
#include <utils/SocketBufferOutStream.h>
#include <utils/EventFD.h>
#include <utils/ThreadManager.h>
#include <utils/Vector.h>
#include <utils/BufferInStream.h>
#include <utils/ArrayRef.h>
#include <string>
class ClientSenderThread;
class WorldState;
class WorldObject;
class SocketInterface;
struct tls_config;
namespace glare { class FastPoolAllocator; }
struct ZSTD_DCtx_s;


class ChatMessage : public ThreadMessage
{
public:
	ChatMessage(const std::string& name_, const std::string& msg_, UID sender_avatar_uid_) : ThreadMessage(Msg_ChatMessage), name(name_), msg(msg_), sender_avatar_uid(sender_avatar_uid_) {}
	std::string name, msg;
	UID sender_avatar_uid;
};


// Sent from ClientThread to the main thread when an ObjectMoveTo or ObjectRotateTo message is received from the server.
// The main thread creates/updates an ObjectMoveToController for the object.  A message carries a single track (position or rotation).
class ScriptedObMoveToMessage : public ThreadMessage
{
public:
	ScriptedObMoveToMessage() : ThreadMessage(Msg_ScriptedObMoveToMessage) {}
	UID ob_uid;
	bool is_rotation; // false: position track (moveTo), true: rotation track (rotateTo).
	double start_time; // Global time at which the move started.
	float duration;
	uint32 easing;
	// Position track:
	Vec3d start_pos, target_pos;
	// Rotation track:
	Vec3f start_axis, target_axis;
	float start_angle, target_angle;
};


// Sent from ClientThread to the main thread when a ScriptPlaySound message is received from the server.
class ScriptPlaySoundMessage : public ThreadMessage
{
public:
	ScriptPlaySoundMessage() : ThreadMessage(Msg_ScriptPlaySoundMessage) {}
	UID ob_uid;
	URLString URL;
	UID calling_avatar_uid; // The avatar that triggered the script event that played the sound.  Invalid if the event wasn't triggered by an avatar (e.g. a timer).
};


// Sent from ClientThread to the main thread when a ScriptEmitParticleBurst message is received from the server.
class ScriptEmitParticleBurstMessage : public ThreadMessage
{
public:
	ScriptEmitParticleBurstMessage() : ThreadMessage(Msg_ScriptEmitParticleBurstMessage) {}
	Vec3d pos; // World-space position of the burst, if attached_ob_uid is invalid.
	Vec3f offset; // Object-space offset from the attached object, if attached_ob_uid is valid.
	UID attached_ob_uid;
	ParticleParams params;
	UID calling_avatar_uid; // The avatar that triggered the script event that emitted the burst.  Invalid if the event wasn't triggered by an avatar (e.g. a timer).
};


// Sent from ClientThread to the main thread when a ServerScriptOutput message is received from the server: output from one of our scripts running on the server.
class ServerScriptOutputMessage : public ThreadMessage
{
public:
	ServerScriptOutputMessage() : ThreadMessage(Msg_ServerScriptOutputMessage) {}
	UID ob_uid; // UID of the script's object.
	uint32 output_type; // One of Protocol::ServerScriptOutput_*
	double age_s; // How long ago the output happened.  0 for output sent as it happens, > 0 for earlier output sent in response to a GetScriptOutputForObject message.
	std::string msg;
};


class AvatarPerformGestureMessage : public ThreadMessage
{
public:
	AvatarPerformGestureMessage(const UID avatar_uid_, const std::string& gesture_name_) : ThreadMessage(Msg_AvatarPerformGestureMessage), avatar_uid(avatar_uid_), gesture_name(gesture_name_) {}
	UID avatar_uid;
	std::string gesture_name;
	URLString gesture_URL;
	uint32 flags;
	double start_global_time;
};


class AvatarStopGestureMessage : public ThreadMessage
{
public:
	AvatarStopGestureMessage(const UID avatar_uid_) : ThreadMessage(Msg_AvatarStopGestureMessage), avatar_uid(avatar_uid_) {}
	UID avatar_uid;
};


// When the server wants a file from the client, it will send the client a GetFile protocol message.  The ClientThread will send this 'GetFileMessage' back to MainWindow.
class GetFileMessage : public ThreadMessage
{
public:
	GetFileMessage(const URLString& URL_) : ThreadMessage(Msg_GetFileMessage), URL(URL_) {}
	URLString URL;
};


// When the server has file uploaded to it, it will send a message to clients, so they can download it.
class NewResourceOnServerMessage : public ThreadMessage
{
public:
	NewResourceOnServerMessage(const URLString& URL_) : ThreadMessage(Msg_NewResourceOnServerMessage), URL(URL_) {}
	URLString URL;
};


// The server is generating the resource, e.g. a LOD or basis version of a texture.  A NewResourceOnServerMessage follows when it is done.
class ResourceBeingProcessedMessage : public ThreadMessage
{
public:
	ResourceBeingProcessedMessage(const URLString& URL_) : ThreadMessage(Msg_ResourceBeingProcessedMessage), URL(URL_) {}
	URLString URL;
};


class AvatarCreatedMessage : public ThreadMessage
{
public:
	AvatarCreatedMessage(const UID& avatar_uid_) : ThreadMessage(Msg_AvatarCreatedMessage), avatar_uid(avatar_uid_) {}
	UID avatar_uid;
};


class AvatarIsHereMessage : public ThreadMessage
{
public:
	AvatarIsHereMessage(const UID& avatar_uid_) : ThreadMessage(Msg_AvatarIsHereMessage), avatar_uid(avatar_uid_) {}
	UID avatar_uid;
};


class RemoteClientAudioStreamToServerStarted : public ThreadMessage
{
public:
	RemoteClientAudioStreamToServerStarted(UID avatar_uid_, const uint32 sampling_rate_, uint32 flags_, uint32 stream_id_) : ThreadMessage(Msg_RemoteClientAudioStreamToServerStarted), avatar_uid(avatar_uid_), sampling_rate(sampling_rate_), flags(flags_), stream_id(stream_id_) {}
	UID avatar_uid;
	uint32 sampling_rate;
	uint32 flags;
	uint32 stream_id;
};


class RemoteClientAudioStreamToServerEnded : public ThreadMessage
{
public:
	RemoteClientAudioStreamToServerEnded(UID avatar_uid_) : ThreadMessage(Msg_RemoteClientAudioStreamToServerEnded), avatar_uid(avatar_uid_) {}
	UID avatar_uid;
};


class UserSelectedObjectMessage : public ThreadMessage
{
public:
	UserSelectedObjectMessage(const UID& avatar_uid_, const UID& object_uid_) : ThreadMessage(Msg_UserSelectedObjectMessage), avatar_uid(avatar_uid_), object_uid(object_uid_) {}
	UID avatar_uid, object_uid;
};


class UserDeselectedObjectMessage : public ThreadMessage
{
public:
	UserDeselectedObjectMessage(const UID& avatar_uid_, const UID& object_uid_) : ThreadMessage(Msg_UserDeselectedObjectMessage), avatar_uid(avatar_uid_), object_uid(object_uid_) {}
	UID avatar_uid, object_uid;
};


// The server's reply to one of our CreateObject messages.  See Protocol::CreateObjectResponse.
class CreateObjectResponseMessage : public ThreadMessage
{
public:
	CreateObjectResponseMessage(uint32 result_, uint64 client_token_, const UID& object_uid_, const std::string& error_msg_)
	:	ThreadMessage(Msg_CreateObjectResponseMessage), result(result_), client_token(client_token_), object_uid(object_uid_), error_msg(error_msg_) {}

	uint32 result; // One of Protocol::CreateObjectResult_*.
	uint64 client_token; // The value we put in the UID field of the CreateObject message.  See GUIClient::registerPendingObjectCreation().
	UID object_uid; // Valid only when result is CreateObjectResult_Success.
	std::string error_msg; // Empty when result is CreateObjectResult_Success.
};


class ClientConnectedToServerMessage : public ThreadMessage
{
public:
	ClientConnectedToServerMessage(const UID client_avatar_uid_, uint32 server_protocol_version_, uint32 server_capabilities_, int server_mesh_optimisation_version_) : 
		ThreadMessage(Msg_ClientConnectedToServerMessage), client_avatar_uid(client_avatar_uid_), server_protocol_version(server_protocol_version_), server_capabilities(server_capabilities_), server_mesh_optimisation_version(server_mesh_optimisation_version_) {}
	UID client_avatar_uid;
	uint32 server_protocol_version;
	uint32 server_capabilities;
	int server_mesh_optimisation_version;
};


class ClientConnectingToServerMessage : public ThreadMessage
{
public:
	ClientConnectingToServerMessage(const IPAddress& server_ip_) : ThreadMessage(Msg_ClientConnectingToServerMessage), server_ip(server_ip_) {}
	IPAddress server_ip;
};


class ClientProtocolTooOldMessage : public ThreadMessage
{
public:
	ClientProtocolTooOldMessage() : ThreadMessage(Msg_ClientProtocolTooOldMessage) {}
};


class ClientDisconnectedFromServerMessage : public ThreadMessage
{
public:
	ClientDisconnectedFromServerMessage() : ThreadMessage(Msg_ClientDisconnectedFromServerMessage), closed_gracefully(true) {}
	ClientDisconnectedFromServerMessage(const std::string& error_message_, bool closed_gracefully_) : ThreadMessage(Msg_ClientDisconnectedFromServerMessage), error_message(error_message_), closed_gracefully(closed_gracefully_) {}
	std::string error_message;
	bool closed_gracefully;
};


class LoggedInMessage : public ThreadMessage
{
public:
	LoggedInMessage(UserID user_id_, const std::string& username_) : ThreadMessage(Msg_LoggedInMessage), user_id(user_id_), username(username_), user_flags(0) {}
	UserID user_id;
	std::string username;
	AvatarSettings avatar_settings;
	uint32 user_flags;
	GestureSettings gesture_settings;
	GearItems equipped_gear;
};


class LoggedOutMessage : public ThreadMessage
{
public:
	LoggedOutMessage() : ThreadMessage(Msg_LoggedOutMessage) {}
};


class UserGearListMessage : public ThreadMessage
{
public:
	UserGearListMessage() : ThreadMessage(Msg_UserGearListMessage) {}
	GearItems all_gear;
};


class SignedUpMessage : public ThreadMessage
{
public:
	SignedUpMessage(UserID user_id_, const std::string& username_) : ThreadMessage(Msg_SignedUpMessage), user_id(user_id_), username(username_) {}
	UserID user_id;
	std::string username;
};


class ServerAdminMessage : public ThreadMessage
{
public:
	ServerAdminMessage(const std::string& msg_) : ThreadMessage(Msg_ServerAdminMessage), msg(msg_) {}
	std::string msg;
};


class WorldSettingsReceivedMessage : public ThreadMessage
{
public:
	WorldSettingsReceivedMessage(bool is_initial_send_) : ThreadMessage(Msg_WorldSettingsReceivedMessage), is_initial_send(is_initial_send_) {}
	WorldSettings world_settings;
	bool is_initial_send;
	UID sender_avatar_UID;
};


class WorldDetailsReceivedMessage : public ThreadMessage
{
public:
	WorldDetailsReceivedMessage() : ThreadMessage(Msg_WorldDetailsReceivedMessage) {}
	WorldDetails world_details;
};


class MapTilesResultReceivedMessage : public ThreadMessage
{
public:
	MapTilesResultReceivedMessage() : ThreadMessage(Msg_MapTilesResultReceivedMessage) {}
	std::vector<Vec3i> tile_indices;
	std::vector<URLString> tile_URLS;
};


/*=====================================================================
ClientThread
------------
Maintains network connection to server.
=====================================================================*/
class ClientThread : public MessageableThread
{
public:
	ClientThread(ThreadSafeQueue<Reference<ThreadMessage> >* out_msg_queue, const std::string& hostname, int port,
		const std::string& initial_world_name, struct tls_config* config, const Reference<glare::FastPoolAllocator>& world_ob_pool_allocator, Reference<WorldState> world_state);
	virtual ~ClientThread();

	virtual void doRun() override;

	void enqueueDataToSend(const ArrayRef<uint8> data); // threadsafe

	virtual void kill() override;

	void killConnection();
private:
	void readAndHandleMessage(uint32 peer_protocol_version);
	void handleObjectInitialSend(RandomAccessInStream& msg_stream);

	Reference<WorldState> world_state;

	UID client_avatar_uid;

	Reference<WorldObject> allocWorldObject();

	glare::AtomicInt should_die;
	ThreadSafeQueue<Reference<ThreadMessage> >* out_msg_queue;
	EventFD event_fd;
	std::string hostname;
	int port;
public:
	Reference<SocketInterface> socket;
private:
	std::string initial_world_name;
	struct tls_config* config;

	Mutex data_to_send_mutex;
	js::Vector<uint8, 16> data_to_send						GUARDED_BY(data_to_send_mutex);
	bool send_data_to_socket;

	BufferInStream msg_buffer;

	Reference<glare::FastPoolAllocator> world_ob_pool_allocator;

	ThreadManager client_sender_thread_manager;
	Reference<ClientSenderThread> client_sender_thread		GUARDED_BY(data_to_send_mutex);

	ZSTD_DCtx_s* dstream;
};
