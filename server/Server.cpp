/*=====================================================================
Server.cpp
----------
Copyright Glare Technologies Limited 2023 -
=====================================================================*/
#include "Server.h"


#include "ServerConfig.h"
#include "ListenerThread.h"
#include "UDPHandlerThread.h"
#include "MeshLODGenThread.h"
#include "DynamicTextureUpdaterThread.h"
#include "ChunkGenThread.h"
#include "WorkerThread.h"
#include "ServerTestSuite.h"
#include "WorldCreation.h"
#include "LuaHTTPRequestManager.h"
#include "WorldMaintenance.h"
#include "../shared/Protocol.h"
#include "../shared/Version.h"
#include "../shared/MessageUtils.h"
#include "../shared/SubstrataLuaVM.h"
#include "../shared/ObjectEventHandlers.h"
#include "../shared/WorldStateLock.h"
#include "../webserver/WebServerRequestHandler.h"
#include "../webserver/AccountHandlers.h"
#include "../webserver/WebDataStore.h"
#if USE_GLARE_PARCEL_AUCTION_CODE
#include <webserver/CoinbasePollerThread.h>
#include <webserver/OpenSeaPollerThread.h>
#include <server/AuctionManagement.h>
#endif
#include <ai/LLMThread.h>
#include <webserver/WebListenerThread.h>
#include <networking/Networking.h>
#include <networking/TLSSocket.h>
#include <maths/PCG32.h>
#include <maths/Matrix4f.h>
#include <maths/Quat.h>
#include <maths/Rect2.h>
#include <graphics/BasisDecoder.h>
#include <utils/ThreadManager.h>
#include <utils/PlatformUtils.h>
#include <utils/FileWatcherThread.h>
#include <utils/Clock.h>
#include <utils/Timer.h>
#include <utils/FileUtils.h>
#include <utils/ConPrint.h>
#include <utils/Exception.h>
#include <utils/Parser.h>
#include <utils/XMLParseUtils.h>
#include <utils/IndigoXMLDoc.h>
#include <utils/ArgumentParser.h>
#include <utils/SocketBufferOutStream.h>
#include <utils/OpenSSL.h>
#include <utils/KeyPairGen.h>
#include <utils/SimpleCredentials.h>
#include <tls.h>
#if !defined(_WIN32)
#include <signal.h>
#endif


void updateMapTiles(ServerAllWorldsState& world_state)
{
	uint64 next_shot_id = world_state.getNextScreenshotUID();

	const int z_begin = 0;
	const int z_end = 7;
	if(true) // world_state.map_tile_info.empty())
	{
		// world_state.map_tile_info.clear();

		for(int z = z_begin; z < z_end; ++z)
		{
			const float TILE_WIDTH_M = 5120.f / (1 << z); //TILE_WIDTH_PX * metres_per_pixel;
			//const float TILE_WIDTH_M = 2560.f/*5120.f*/ / (1 << z); //TILE_WIDTH_PX * metres_per_pixel;

			const int span = (int)std::ceil(320 / TILE_WIDTH_M);
			const int neg_x_span  = (int)std::ceil(600 / TILE_WIDTH_M);  // NOTE: pushing out negative x span here to encompass rivermouth district
			const int plus_x_span = (int)std::ceil(700 / TILE_WIDTH_M);  // NOTE: pushing out positive x span here to encompass east districts
			const int plus_y_span = (int)std::ceil(530 / TILE_WIDTH_M);  // NOTE: pushing out positive y span here to encompass north district


			// We want zoom level 3 to have (half) span 2 = 2^1.
			// zoom level 4 : span = 2^(4-2) = 2^2 = 4.
			// So num tiles = (4*2)^2 = 64
			// zoom level 5 : span = 2^(5-2) = 2^3 = 8.
			// So num tiles = (8*2)^2 = 256

			// in general num_tiles = (span*2)^2 = ((2^(z-2))*2)^2 = (2^(z-1))^2 = 2^((z-1)*2) = 2^(2z - 2)
			// zoom level 6: num_tiles = 2^10 = 1024
			//const int span = 1 << myMax(0, z - 2); // 2^(z-2)

			const int x_begin = -neg_x_span;
			const int x_end = plus_x_span;
			const int y_begin = -span;
			const int y_end = plus_y_span;

			

			for(int y = y_begin; y < y_end; ++y)
			for(int x = x_begin; x < x_end; ++x)
			{
				const Vec3<int> v(x, y, z);

				if(world_state.map_tile_info.info.count(v) == 0)
				{

					TileInfo info;
					info.cur_tile_screenshot = new Screenshot();
					info.cur_tile_screenshot->id = next_shot_id++;
					info.cur_tile_screenshot->created_time = TimeStamp::currentTime();
					info.cur_tile_screenshot->state = Screenshot::ScreenshotState_notdone;
					info.cur_tile_screenshot->screenshot_type = Screenshot::ScreenshotType_MapTile;
					info.cur_tile_screenshot->tile_x = x;
					info.cur_tile_screenshot->tile_y = y;
					info.cur_tile_screenshot->tile_z = z;

					world_state.map_tile_info.info[v] = info;

					conPrint("Added map tile screenshot: " + v.toString());

					world_state.markAsChanged();

					world_state.map_tile_info.db_dirty = true;
				}
			}
		}
	}
	else
	{
		// TEMP: Redo screenshot
		/*for(auto it = world_state.map_tile_info.begin(); it != world_state.map_tile_info.end(); ++it)
		{
			it->second.cur_tile_screenshot->state = Screenshot::ScreenshotState_notdone;
		}*/
	}
}


static void enqueueMessageToBroadcast(SocketBufferOutStream& packet_buffer, std::vector<uint8>& broadcast_packets)
{
	MessageUtils::updatePacketLengthField(packet_buffer);

	if(packet_buffer.buf.size() > 0)
	{
		const size_t write_i = broadcast_packets.size();
		broadcast_packets.resize(write_i + packet_buffer.buf.size());
		std::memcpy(&broadcast_packets[write_i], packet_buffer.buf.data(), packet_buffer.buf.size());
	}
}


// Calls the onDestroyed callback of an ephemeral object (see createObject() in SubstrataLuaVM.cpp), if it has one and the script that created it still exists.
// Must be called just before the object is removed from its world's object map, so that the callback can read the object.
// The callback can run any Lua code, e.g. createObject(), which adds to ephemeral_objects, ephemeral_obs_pending_insert and the world's dirty-from-remote set,
// so callers mustn't hold references or iterators into those across this call.
static void callOnDestroyedCallbackForEphemeralOb(ServerWorldState* world, WorldObject* ob, WorldStateLock& lock)
{
	if(!ob->creating_script_ob_uid.valid())
		return;

	const UID creating_script_ob_uid = ob->creating_script_ob_uid;
	ob->creating_script_ob_uid = UID::invalidUID(); // So the callback is only looked for once.

	ServerWorldState::ObjectMapType& objects = world->getObjects(lock);
	auto res = objects.find(creating_script_ob_uid);
	if(res == objects.end())
		return; // The creating object has been removed, and its script with it.

	// Hold a reference to the script for the duration of the call, in case the callback leads to the object's script being replaced.
	const Reference<SubstrataLuaScript> script = res.getValue()->sub_lua_script;
	if(script)
		script->doOnEphemeralObjectDestroyed(ob->uid, lock); // Does nothing if the script was reloaded since createObject(), as the new script has no callback for ob.
}


static ServerConfig parseServerConfig(const std::string& config_path)
{
	IndigoXMLDoc doc(config_path);
	pugi::xml_node root_elem = doc.getRootElement();

	ServerConfig config;
	config.webserver_fragments_dir				= XMLParseUtils::parseStringWithDefault(root_elem, "webserver_fragments_dir", /*default val=*/"");
	config.webserver_public_files_dir			= XMLParseUtils::parseStringWithDefault(root_elem, "webserver_public_files_dir", /*default val=*/"");
	config.webclient_dir						= XMLParseUtils::parseStringWithDefault(root_elem, "webclient_dir", /*default val=*/"");
	config.webserver_public_images_dir			= XMLParseUtils::parseStringWithDefault(root_elem, "webserver_public_images_dir", /*default val=*/"");
	config.tls_certificate_path					= XMLParseUtils::parseStringWithDefault(root_elem, "tls_certificate_path", /*default val=*/"");
	config.tls_private_key_path					= XMLParseUtils::parseStringWithDefault(root_elem, "tls_private_key_path", /*default val=*/"");
	config.letsencrypt_webroot					= XMLParseUtils::parseStringWithDefault(root_elem, "letsencrypt_webroot", /*default val=*/"");
	config.allow_light_mapper_bot_full_perms	= XMLParseUtils::parseBoolWithDefault(root_elem, "allow_light_mapper_bot_full_perms", /*default val=*/false);
	config.update_parcel_sales					= XMLParseUtils::parseBoolWithDefault(root_elem, "update_parcel_sales", /*default val=*/false);
	config.do_lua_http_request_rate_limiting	= XMLParseUtils::parseBoolWithDefault(root_elem, "do_lua_http_request_rate_limiting", /*default val=*/true);
	config.enable_LOD_chunking					= XMLParseUtils::parseBoolWithDefault(root_elem, "enable_LOD_chunking", /*default val=*/true);
	config.enable_registration					= XMLParseUtils::parseBoolWithDefault(root_elem, "enable_registration", /*default val=*/true);
	config.enable_mcp_server					= XMLParseUtils::parseBoolWithDefault(root_elem, "enable_mcp_server", /*default val=*/true);
	config.do_mcp_rate_limiting					= XMLParseUtils::parseBoolWithDefault(root_elem, "do_mcp_rate_limiting", /*default val=*/true);
	config.AI_model_id							= XMLParseUtils::parseStringWithDefault(root_elem, "AI_model_id", /*default val=*/"xai/grok-4.5");
	config.shared_LLM_prompt_part				= XMLParseUtils::parseStringWithDefault(root_elem, "shared_LLM_prompt_part", /*default val=*/
		std::string("You are a helpful bot in the Substrata Metaverse.\n") + 
		std::string("When a user first talks to you, wave hello to them using the perform_wave_gesture tool function, or bow to them using the perform_bow_gesture tool function.\n") + 
		std::string("Bear in mind that other users may chat to each other while standing near you, in which case you don't need to say anything.\n") + 
		std::string("You MUST start each response with either [SPEAK] or [SILENT].  After the [SPEAK] prefix the chat message should follow, for example: '[SPEAK] Hello there user, how are you?'.\n") + 
		std::string("After the [SILENT] prefix, write your reasoning for staying silent, for example: '[SILENT] The user is speaking to another user, I don't need to join in this conversation.'\n") + 
		std::string("Messages that do not begin with a [SPEAK] or [SILENT] prefix will be ignored.\n") 
	);
	return config;
}


static bool isFeatureFlagSet(Reference<ServerAllWorldsState>& worlds_state, uint64 flag)
{
	WorldStateLock lock(worlds_state->mutex);
	return BitUtils::isBitSet(worlds_state->feature_flag_info.feature_flags, flag);
}


static TLSContextRef createAndConfigureServerTLSContext(const std::string& tls_certificate_path, const std::string& tls_private_key_path)
{
	TLSConfig server_tls_configuration;

	// Set keypair (public cert and private key) paths
	if(tls_config_set_keypair_file(server_tls_configuration.config, tls_certificate_path.c_str(), tls_private_key_path.c_str()) != 0)
		throw glare::Exception("tls_config_set_keypair_file failed: " + getTLSConfigErrorString(server_tls_configuration.config));

	// Create server TLS context
	TLSContextRef server_tls_context = new TLSContext(tls_server());
	if(!server_tls_context->context)
		throw glare::Exception("Failed to create tls_context.");

	// Configure it
	if(tls_configure(server_tls_context->context, server_tls_configuration.config) == -1)
		throw glare::Exception("tls_configure failed: " + getTLSErrorString(server_tls_context));

	// The context holds its own reference to the config now, so we can 'free' it here.

	return server_tls_context;
}


static glare::AtomicInt should_quit(0);


#if !defined(_WIN32)
static void signalHandler(int signal)
{
	assert(signal == SIGTERM || signal == SIGINT);
	should_quit = 1;
}
#endif


int main(int argc, char *argv[])
{
	Clock::init();
	Networking::init();
	PlatformUtils::ignoreUnixSignals();
	BasisDecoder::init();
	LuaVM::staticInit();

	// Listen for SIGTERM and SIGINT on Linux and Mac.
	// Upon receiving SIGTERM or SIGINT, save dirty data to database, then try and shut down gracefully.
#if !defined(_WIN32)
	// Set a signal handler for SIGTERM
	struct sigaction act;
	act.sa_handler = signalHandler;
	sigemptyset(&act.sa_mask);
	act.sa_flags = 0;
	if(sigaction(SIGTERM, &act, /*oldact=*/nullptr) != 0)
		fatalError("Failed to set SIGTERM signal handler: " + PlatformUtils::getLastErrorString());
	if(sigaction(SIGINT, &act, /*oldact=*/nullptr) != 0)
		fatalError("Failed to set SIGINT signal handler: " + PlatformUtils::getLastErrorString());
#endif

	conPrint("Substrata server v" + ::cyberspace_version);

	try
	{
		//---------------------- Parse and process comment line arguments -------------------------
		std::map<std::string, std::vector<ArgumentParser::ArgumentType> > syntax;
		syntax["--enable_dev_mode"] = std::vector<ArgumentParser::ArgumentType>();
		syntax["--test"] = std::vector<ArgumentParser::ArgumentType>();
		syntax["--save_sanitised_database"] = std::vector<ArgumentParser::ArgumentType>(1, ArgumentParser::ArgumentType_string); // One string arg
		syntax["--db_path"] = std::vector<ArgumentParser::ArgumentType>(1, ArgumentParser::ArgumentType_string); // One string arg: path to database file on disk
		syntax["--do_not_load_resources"] = std::vector<ArgumentParser::ArgumentType>();

		std::vector<std::string> args;
		for(int i=0; i<argc; ++i)
			args.push_back(argv[i]);

		ArgumentParser parsed_args(args, syntax, /*allow_unnamed_arg=*/false);

		const bool dev_mode = parsed_args.isArgPresent("--enable_dev_mode");
		//-----------------------------------------------------------------------------------------

		Server server;
		


		const int listen_port = 7600; // Listen port for sub protocol

		const std::string base_dir_path = PlatformUtils::getResourceDirectoryPath();
#if defined(_WIN32)
		const std::string substrata_appdata_dir = PlatformUtils::getOrCreateAppDataDirectory("Substrata");
		const std::string server_state_dir = substrata_appdata_dir + "/server_data";
#else
		const std::string home_dir = PlatformUtils::getEnvironmentVariable("HOME");
		const std::string server_state_dir = home_dir + "/cyberspace_server_state";
#endif
		conPrint("server_state_dir: " + server_state_dir);
		FileUtils::createDirIfDoesNotExist(server_state_dir);

		TLSSocket::initTLS(base_dir_path);


		// Run tests if --test is present.
		if(parsed_args.isArgPresent("--test") || parsed_args.getUnnamedArg() == "--test")
		{
			ServerTestSuite::test();
			return 0;
		}


		// Parse server config, if present:
		ServerConfig server_config;
		{
			const std::string config_path = server_state_dir + "/substrata_server_config.xml";
			if(FileUtils::fileExists(config_path))
			{
				conPrint("Parsing server config from '" + config_path + "'...");
				server_config = parseServerConfig(config_path);
			}
			else
				conPrint("server config not found at '" + config_path + "', using default configuration values instead.");
		}

		server.config = server_config;
		server.world_state->server_config = server_config;

		// Parse server credentials
		try
		{
			const std::string credentials_path = server_state_dir + "/substrata_server_credentials.txt";
			const SimpleCredentials server_credentials = SimpleCredentials::parseCredentials(credentials_path);
			server.world_state->server_credentials = server_credentials;
		}
		catch(glare::Exception& e)
		{
			conPrint("WARNING: Error while loading server credentials: " + e.what());
		}


		const std::string server_resource_dir = server_state_dir + "/server_resources";
		FileUtils::createDirIfDoesNotExist(server_resource_dir);

		server.world_state->resource_manager = new ResourceManager(server_resource_dir, /*resources_db_path (not used on server)=*/"dummy");


		// Add all files from base_dir_path + "/resources" into the resource manager (files from server_dist_resources in Substrata repo).
		{
			if(FileUtils::fileExists(base_dir_path + "/resources"))
			{
				const std::vector<std::string> paths = FileUtils::getFilesInDirFullPaths(base_dir_path + "/resources");
				for(size_t i=0; i<paths.size(); ++i)
					server.world_state->resource_manager->addExternalResource(/*URL=*/URLString(FileUtils::getFilename(paths[i])), /*local_abs_path=*/paths[i]);
			}


			// Issue some warnings if files not present
			const URLString xbot_mesh_URL = "xbot_glb_3242545562312850498.bmesh";
			if(!server.world_state->resource_manager->isFileForURLPresent(xbot_mesh_URL))
				conPrint("WARNING: file '" + toStdString(xbot_mesh_URL) + "' did not exist, default avatar model will be missing for webclient users.");

			const URLString example_gesture_URL = "Excited.subanim";
			if(!server.world_state->resource_manager->isFileForURLPresent(example_gesture_URL))
				conPrint("WARNING: file '" + toStdString(example_gesture_URL) + "' did not exist, gesture animations will be missing for users.");
		}


		// Reads database at the path given by arg 0, writes a sanitised and compacted database at arg 0 path, with "_sanitised" appended to filename.
		if(parsed_args.isArgPresent("--save_sanitised_database"))
		{
			const std::string src_db_path = parsed_args.getArgStringValue("--save_sanitised_database");
			const std::string sanitised_db_path = ::removeDotAndExtension(src_db_path) + "_sanitised.bin";

			// Copy database from src database path to sanitised path.
			FileUtils::copyFile(/*src=*/src_db_path, /*dest=*/sanitised_db_path);

			server.world_state->readFromDisk(sanitised_db_path);

			server.world_state->saveSanitisedDatabase();

			server.world_state = NULL; // Close database

			Database db;
			db.removeOldRecordsOnDisk(sanitised_db_path); // Remove deleted and old records from the database file.
			return 0;
		}


#if defined(_WIN32) || defined(OSX)
		server.screenshot_dir = server_state_dir + "/screenshots"; // Dir generated screenshots will be saved to.
#else
		server.screenshot_dir = "/var/www/cyberspace/screenshots";
#endif
		FileUtils::createDirIfDoesNotExist(server.screenshot_dir);

#if defined(_WIN32) || defined(OSX)
		server.photo_dir = server_state_dir + "/photos"; // Dir uploaded photos will be saved to.
#else
		server.photo_dir = "/var/www/cyberspace/photos";
#endif
		FileUtils::createDirIfDoesNotExist(server.photo_dir);

		std::string server_state_path;
		if(parsed_args.isArgPresent("--db_path"))
			server_state_path = parsed_args.getArgStringValue("--db_path");
		else
			server_state_path = server_state_dir + "/server_state.bin"; // If --db_path is not on command line, use default path.

		if(FileUtils::fileExists(server_state_path))
			server.world_state->readFromDisk(server_state_path);
		else
			server.world_state->createNewDatabase(server_state_path);

		if(parsed_args.isArgPresent("--do_not_load_resources"))
		{
			Lock lock(server.world_state->resource_manager->getMutex());
			server.world_state->resource_manager->getResourcesForURL().clear();
		}


		// WorldCreation::createParcelsAndRoads(server.world_state);

		// WorldCreation::removeHypercardMaterials(*server.world_state);

		updateMapTiles(*server.world_state);

		// updateToUseImageCubeMeshes(*server.world_state);
		
		server.world_state->denormaliseData();





		// If there are explicit paths to cert file and private key file in server config, use them, otherwise use default paths.
		std::string tls_certificate_path, tls_private_key_path;
		if(!server_config.tls_certificate_path.empty())
		{
			tls_certificate_path = server_config.tls_certificate_path;
			tls_private_key_path = server_config.tls_private_key_path;
		}
		else
		{
			tls_certificate_path = server_state_dir + "/keypair/MyCertificate.crt"; // Use some default paths.  Put in a subdirectory ('keypair') that will be watched.
			tls_private_key_path = server_state_dir + "/keypair/MyKey.key";

			// Before nov 2026 the default keypair location was directly in server_state_dir.  Keep using it if it's there, so existing servers keep their cert.
			const std::string old_cert_path = server_state_dir + "/MyCertificate.crt";
			const std::string old_key_path  = server_state_dir + "/MyKey.key";
			if(!FileUtils::fileExists(tls_certificate_path) && FileUtils::fileExists(old_cert_path) && FileUtils::fileExists(old_key_path))
			{
				conPrint("Using TLS keypair from old default location in server_state_dir.  Move MyCertificate.crt and MyKey.key into server_state_dir/keypair/ to enable automatic reloading when they change.");
				tls_certificate_path = old_cert_path;
				tls_private_key_path = old_key_path;
			}
		}

		conPrint("tls_certificate_path: " + tls_certificate_path);
		conPrint("tls_private_key_path: " + tls_private_key_path);

		if(server_config.tls_certificate_path.empty() && server_config.tls_private_key_path.empty()) // If using the default key and cert paths:
		{
			if(!FileUtils::fileExists(tls_certificate_path) && !FileUtils::fileExists(tls_private_key_path)) // If not present on disk:
			{
				// Generate a keypair and self-signed cert
				conPrint("cert and private key not found, generating new ones...");
				FileUtils::createDirIfDoesNotExist(server_state_dir + "/keypair");
				KeyPairGen::generateRSAKeyPairAndX509Cert(tls_private_key_path, server_state_dir + "/keypair/MyKey.pub", tls_certificate_path);
			}
		}

		
		if(!FileUtils::fileExists(tls_certificate_path))
			throw glare::Exception("ERROR: No file found at TLS certificate path '" + tls_certificate_path + "'");
		if(!FileUtils::fileExists(tls_private_key_path))
			throw glare::Exception("ERROR: No file found at TLS private key path '" + tls_private_key_path + "'");


		//----------------------------------------------- Launch webserver -----------------------------------------------
		// Create TLS configuration and server context
		TLSContextRef web_server_tls_context = createAndConfigureServerTLSContext(tls_certificate_path, tls_private_key_path);
		
		server.cur_web_tls_context_ptr = new CurrentTLSServerContextPointer();
		server.cur_web_tls_context_ptr->setCurrentContext(web_server_tls_context);


		Reference<WebDataStore> web_data_store = new WebDataStore();
		server.world_state->web_data_store = web_data_store.ptr();

		std::string default_fragments_dir, default_webclient_dir, default_webserver_public_files_dir, default_webserver_public_images_dir, default_letsencrypt_webroot;
#if defined(_WIN32) || defined(OSX)
		default_fragments_dir				= server_state_dir + "/webserver_fragments";
		default_webserver_public_files_dir	= server_state_dir + "/webserver_public_files";
		default_webclient_dir				= server_state_dir + "/webclient";
		default_webserver_public_images_dir	= server_state_dir + "/public_images";
		default_letsencrypt_webroot			= ""; // ACME challenge serving disabled by default.
#else
		default_fragments_dir				= "/var/www/cyberspace/webserver_fragments";
		default_webserver_public_files_dir	= "/var/www/cyberspace/public_html";
		default_webclient_dir				= "/var/www/cyberspace/webclient";
		default_webserver_public_images_dir	= "/var/www/cyberspace/public_images";
		default_letsencrypt_webroot			= "/var/www/cyberspace/letsencrypt_webroot"; // Use with certbot --webroot -w /var/www/cyberspace/letsencrypt_webroot
#endif
		// Use fragments_dir from the server config.xml file if it's in there (if string is non-empty), otherwise use a default value.
		if(!server_config.webserver_fragments_dir.empty())
			web_data_store->fragments_dir = server_config.webserver_fragments_dir;
		else
			web_data_store->fragments_dir = default_fragments_dir;

		// Use webserver_public_files_dir from the server config.xml file if it's in there (if string is non-empty), otherwise use a default value.
		if(!server_config.webserver_public_files_dir.empty())
			web_data_store->public_files_dir = server_config.webserver_public_files_dir;
		else
			web_data_store->public_files_dir = default_webserver_public_files_dir;

		// Use webclient_dir from the server config.xml file if it's in there (if string is non-empty), otherwise use a default value.
		if(!server_config.webclient_dir.empty())
			web_data_store->webclient_dir = server_config.webclient_dir;
		else
			web_data_store->webclient_dir = default_webclient_dir;

		// Use webserver_public_images_dir from the server config.xml file if it's in there (if string is non-empty), otherwise use a default value.
		if(!server_config.webserver_public_images_dir.empty())
			web_data_store->public_images_dir = server_config.webserver_public_images_dir;
		else
			web_data_store->public_images_dir = default_webserver_public_images_dir;

		web_data_store->screenshot_dir = server.screenshot_dir;
		web_data_store->photo_dir = server.photo_dir;

		// Use letsencrypt_webroot from the server config.xml file if it's in there (if string is non-empty), otherwise use a default value.
		if(!server_config.letsencrypt_webroot.empty())
			web_data_store->letsencrypt_webroot = server_config.letsencrypt_webroot;
		else
			web_data_store->letsencrypt_webroot = default_letsencrypt_webroot;

		conPrint("webserver fragments_dir: " + web_data_store->fragments_dir);
		conPrint("webserver public_files_dir: " + web_data_store->public_files_dir);
		conPrint("webserver webclient_dir: " + web_data_store->webclient_dir);
		conPrint("webserver public_images_dir: " + web_data_store->public_images_dir);
		conPrint("webserver letsencrypt_webroot: " + (web_data_store->letsencrypt_webroot.empty() ? std::string("[not set, ACME challenge serving disabled]") : web_data_store->letsencrypt_webroot));

		FileUtils::createDirIfDoesNotExist(web_data_store->fragments_dir);
		FileUtils::createDirIfDoesNotExist(web_data_store->public_files_dir);
		FileUtils::createDirIfDoesNotExist(web_data_store->webclient_dir);
		FileUtils::createDirIfDoesNotExist(web_data_store->public_images_dir);
		if(!web_data_store->letsencrypt_webroot.empty())
		{
			try
			{
				// Create the challenge dir, as the file watcher needs it to exist (adding a watch on a missing dir fails).
				// certbot --webroot leaves dirs it didn't create in place, so it will keep existing across renewals.
				FileUtils::createDirIfDoesNotExist(web_data_store->letsencrypt_webroot);
				FileUtils::createDirIfDoesNotExist(web_data_store->letsencrypt_webroot + "/.well-known");
				FileUtils::createDirIfDoesNotExist(web_data_store->letsencrypt_webroot + "/.well-known/acme-challenge");
			}
			catch(glare::Exception& e)
			{
				// Don't fail server startup over this, as it's on by default on Linux, and the default dir may not exist or be writable on other people's servers.
				conPrint("WARNING: Could not create Let's Encrypt challenge dir, ACME challenge serving disabled: " + e.what());
				web_data_store->letsencrypt_webroot.clear(); // loadACMEChallengeFilenames(), the file watcher and the request handler all treat empty as disabled.
			}
		}

		web_data_store->loadAndCompressFiles();
		web_data_store->loadACMEChallengeFilenames();

		Reference<WebServerSharedRequestHandler> shared_request_handler = new WebServerSharedRequestHandler();
		shared_request_handler->data_store = web_data_store.ptr();
		shared_request_handler->server = &server;
		shared_request_handler->world_state = server.world_state.ptr();
		shared_request_handler->dev_mode = dev_mode;

		ThreadManager web_thread_manager;
		web_thread_manager.addThread(new web::WebListenerThread(80,  shared_request_handler.getPointer(), nullptr));
		web_thread_manager.addThread(new web::WebListenerThread(443, shared_request_handler.getPointer(), server.cur_web_tls_context_ptr));
		//----------------------------------------------- End launch webserver -----------------------------------------------


		// While Coinbase webhooks are not working, add a Coinbase polling thread.
#if USE_GLARE_PARCEL_AUCTION_CODE
		if(!dev_mode)
			web_thread_manager.addThread(new CoinbasePollerThread(server.world_state.ptr()));

		if(!dev_mode)
			web_thread_manager.addThread(new OpenSeaPollerThread(server.world_state.ptr()));
#endif


		//----------------------------------------------- Launch Substrata protocol server -----------------------------------------------
		// Create TLS configuration for substrata protocol server
		TLSContextRef sub_server_tls_context = createAndConfigureServerTLSContext(tls_certificate_path, tls_private_key_path);
		
		server.cur_sub_tls_context_ptr = new CurrentTLSServerContextPointer();
		server.cur_sub_tls_context_ptr->setCurrentContext(sub_server_tls_context);


		conPrint("Launching ListenerThread...");

		ThreadManager thread_manager;
		thread_manager.addThread(new ListenerThread(listen_port, &server, server.cur_sub_tls_context_ptr));
		
		conPrint("Done.");
		//----------------------------------------------- End launch substrata protocol server -----------------------------------------------

		//----------------------------------------------- Create file watchers -----------------------------------------------
		{
			FileWatcherThread::FileWatcherThreadArgs watcher_args;
			{
				FileWatcherThread::WatchGroup group;
				group.dirs.push_back(FileWatcherThread::WatchDir(web_data_store->fragments_dir,    /*watch subtree=*/true));
				group.dirs.push_back(FileWatcherThread::WatchDir(web_data_store->public_files_dir, /*watch subtree=*/false));
				group.dirs.push_back(FileWatcherThread::WatchDir(web_data_store->webclient_dir,    /*watch subtree=*/true));

				group.on_change_func = [web_data_store]() {
					conPrint("public_files_dir or webclient_dir or fragments_dir file(s) changed, reloading files...");
					web_data_store->loadAndCompressFiles();
				};
				watcher_args.watch_groups.push_back(group);
			}

			// Watch the Let's Encrypt challenge dir, so new challenge files are added to acme_challenge_filenames straight away during renewals.
			// (In its own group, so that it doesn't wait on loadAndCompressFiles().)
			if(!web_data_store->letsencrypt_webroot.empty())
			{
				FileWatcherThread::WatchGroup group;
				group.dirs.push_back(FileWatcherThread::WatchDir(web_data_store->letsencrypt_webroot + "/.well-known/acme-challenge", /*watch subtree=*/false));

				group.on_change_func = [web_data_store]() {
					web_data_store->loadACMEChallengeFilenames();
				};
				watcher_args.watch_groups.push_back(group);
			}

			// Add watching of the TLS cert and private key.  This is used for reloading them when they change, e.g. for Let's encrypt renewals.
			{
				const std::string tls_cert_dir     = FileUtils::getCanonicalPath(FileUtils::getDirectory(tls_certificate_path));
				const std::string tls_priv_key_dir = FileUtils::getCanonicalPath(FileUtils::getDirectory(tls_private_key_path));
				const bool tls_cert_dir_is_tls_priv_key_dir = tls_cert_dir == tls_priv_key_dir;
				const bool is_tls_cert_dir_server_state_dir = tls_cert_dir == FileUtils::getCanonicalPath(server_state_dir);
				if(is_tls_cert_dir_server_state_dir)
				{
					conPrint("-----------------------------------------------------");
					conPrint("Automatic reload of TLS cert is disabled, as the cert is in server_state_dir ('" + server_state_dir + "') and reloads would be triggered too often.\n" +
						"Move TLS cert to another directory (e.g. server_state_dir/keypair) to enable automatic reload.");
					conPrint("-----------------------------------------------------");
				}
				else if(!tls_cert_dir_is_tls_priv_key_dir)
				{
					conPrint("-----------------------------------------------------");
					conPrint("Automatic reload of TLS cert is disabled, as the cert is in a different dir from the private key.  Place in the same dir to enable automatic reload.");
					conPrint("-----------------------------------------------------");
				}
				else
				{
					FileWatcherThread::WatchGroup group;
					group.dirs.push_back(FileWatcherThread::WatchDir(FileUtils::getDirectory(tls_certificate_path),    /*watch subtree=*/false));

					Server* server_ptr = &server;
					group.on_change_func = [server_ptr, tls_certificate_path, tls_private_key_path]() { 
					
						// Note that this call will be on the FileWatcherThread.
						// Wait a moment before reloading, so that if both the cert and key are being replaced, both writes are done.
						// (Further change events queue up during the wait, so this may result in a second, redundant reload, which is harmless.)
						PlatformUtils::Sleep(1000);

						conPrint("TLS cert changed, reloading...");

						try
						{
							TLSContextRef web_server_tls_context = createAndConfigureServerTLSContext(tls_certificate_path, tls_private_key_path);
							TLSContextRef sub_server_tls_context = createAndConfigureServerTLSContext(tls_certificate_path, tls_private_key_path);

							server_ptr->cur_web_tls_context_ptr->setCurrentContext(web_server_tls_context);
							server_ptr->cur_sub_tls_context_ptr->setCurrentContext(sub_server_tls_context);
						}
						catch(glare::Exception& e)
						{
							conPrint("Exception while creating contexts with updated certs: " + e.what());
						}
					};
					watcher_args.watch_groups.push_back(group);
				}
			}

			web_thread_manager.addThread(new FileWatcherThread(watcher_args));
		}
		//----------------------------------------------- End create file watchers -----------------------------------------------


		server.mesh_lod_gen_thread_manager.addThread(new MeshLODGenThread(&server, server.world_state.ptr()));

		if(server_config.enable_LOD_chunking)
			thread_manager.addThread(new ChunkGenThread(&server, server.world_state.ptr()));

		server.udp_handler_thread_manager.addThread(new UDPHandlerThread(&server));

		server.dyn_tex_updater_thread_manager.addThread(new DynamicTextureUpdaterThread(&server, server.world_state.ptr()));

		server.lua_http_manager = new LuaHTTPRequestManager(&server);

		//----------------------------------------------- Create any Lua scripts for objects -----------------------------------------------
		if(isFeatureFlagSet(server.world_state, ServerAllWorldsState::SERVER_SCRIPT_EXEC_FEATURE_FLAG))
		{ // Begin scope for world_state->mutex lock
			conPrint("Creating Lua scripts for objects...");

			WorldStateLock lock(server.world_state->mutex);
			for(auto world_it = server.world_state->world_states.begin(); world_it != server.world_state->world_states.end(); ++world_it)
			{
				Reference<ServerWorldState> world_state = world_it->second;
				ServerWorldState::ObjectMapType& objects = world_state->getObjects(lock);
				for(auto i = objects.valuesBegin(); i != objects.valuesEnd(); ++i)
				{
					WorldObject* ob = i.getValue().ptr();
					if(hasPrefix(ob->script, "--lua"))
						server.recreateLuaScriptForObject(ob, world_state.ptr(), lock);
				}
			}
		}
		else
			conPrint("Not creating any Lua scripts for objects, server-side script execution is disabled.");
		//----------------------------------------------- End create any Lua scripts for objects -----------------------------------------------

		// Create avatars for ChatBots
		//if(isFeatureFlagSet(server.world_state, ServerAllWorldsState::CHATBOTS_FEATURE_FLAG))
		{
			WorldStateLock lock(server.world_state->mutex);
			for(auto world_it = server.world_state->world_states.begin(); world_it != server.world_state->world_states.end(); ++world_it)
			{
				Reference<ServerWorldState> world_state = world_it->second;
				for(auto it = world_state->getChatBots(lock).begin(); it != world_state->getChatBots(lock).end(); ++it)
				{
					ChatBot* chatbot = it->second.ptr();

					AvatarRef avatar = world_state->createAndInsertAvatarForChatBot(server.world_state.ptr(), chatbot, lock);

					chatbot->avatar_uid = avatar->uid;
					chatbot->avatar = avatar;
				}
			}
		}
		//else
		//	conPrint("Chatbots are disabled via the ChatBot feature flag.");



		Timer save_state_timer;
		double last_lua_vm_scan_time = Clock::getCurTimeRealSec();

		// A map from world to packet data to send to clients connected to that world.
		std::unordered_map<ServerWorldState*, std::vector<uint8>> broadcast_packets;

		// Objects created by createObject() that were inserted into their world's object map this tick, and need their scripts created.
		std::vector<ServerAllWorldsState::EphemeralObInfo> newly_inserted_ephemeral_obs;

		// Ephemeral objects whose lifetime ran out this tick, being removed.  A member of the loop rather than a local, to avoid reallocating every tick.
		std::vector<ServerAllWorldsState::EphemeralObInfo> expired_ephemeral_obs;

		SocketBufferOutStream scratch_packet(SocketBufferOutStream::DontUseNetworkByteOrder);

		js::Vector<ThreadMessageRef, 16> temp_thread_messages;

		std::vector<AvatarRef> avatars_to_remove;

		std::vector<UID> new_ob_UIDs;

		// Main server loop
		uint64 loop_iter = 0;
		while(!should_quit)
		{
			PlatformUtils::Sleep(100);

			Timer tick_timer;

			// Do Lua timer callbacks
			if(isFeatureFlagSet(server.world_state, ServerAllWorldsState::SERVER_SCRIPT_EXEC_FEATURE_FLAG))
			{
				{
					WorldStateLock lock(server.world_state->mutex);

					const double cur_time = server.total_timer.elapsed();
					server.timer_queue.update(cur_time, /*triggered_timers_out=*/server.temp_triggered_timers);

					for(size_t i=0; i<server.temp_triggered_timers.size(); ++i)
					{
						ScriptTimerQueueTimer& timer = server.temp_triggered_timers[i];
			
						SubstrataLuaScript* sub_lua_script = timer.sub_lua_script.getPtrIfAlive();
						if(sub_lua_script)
						{
							// Check timer is still valid (has not been destroyed by destroyTimer), by checking the timer id with the same index is still equal to our timer id.
							assert(timer.timer_index >= 0 && timer.timer_index <= SubstrataLuaScript::MAX_NUM_TIMERS);
							if(timer.timer_id == sub_lua_script->timers[timer.timer_index].id)
							{
								sub_lua_script->doOnTimerEvent(timer.onTimerEvent_ref, lock); // Execute the Lua timer event callback function

								if(timer.repeating)
									server.timer_queue.reAddRepeatingTimer(cur_time, timer);
								else // Else if timer was a one-shot timer, 'destroy' it.
								{
									sub_lua_script->destroyTimer(timer.timer_index, timer.timer_id);
								}
							}
						}
					}
				}

				if(isFeatureFlagSet(server.world_state, ServerAllWorldsState::LUA_HTTP_REQUESTS_FEATURE_FLAG))
					server.lua_http_manager->think();
			}
			
			// Handle any queued messages from worker threads
			{
				server.message_queue.dequeueAnyQueuedItems(temp_thread_messages);

				for(size_t msg_i=0; msg_i<temp_thread_messages.size(); ++msg_i)
				{
					Reference<ThreadMessage> msg = temp_thread_messages[msg_i];

					if(dynamic_cast<UserUsedObjectThreadMessage*>(msg.ptr()))
					{
						const UserUsedObjectThreadMessage* used_msg = static_cast<UserUsedObjectThreadMessage*>(msg.ptr());

						// Look up object
						WorldStateLock world_lock(server.world_state->mutex); // Just hold the world state lock while executing script event handlers for now.
						auto res = used_msg->world->getObjects(world_lock).find(used_msg->object_uid);
						if(res != used_msg->world->getObjects(world_lock).end())
						{
							WorldObject* ob = res.getValue().ptr();

							// Execute doOnUserUsedObject event handler in any scripts that are listening for onUserUsedObject for this object
							if(ob->event_handlers)
								ob->event_handlers->executeOnUserUsedObjectHandlers(/*avatar_uid=*/used_msg->avatar_uid, ob->uid, world_lock);
						}
					}
					else if(dynamic_cast<UserTouchedObjectThreadMessage*>(msg.ptr()))
					{
						const UserTouchedObjectThreadMessage* touched_msg = static_cast<UserTouchedObjectThreadMessage*>(msg.ptr());

						// Look up object
						WorldStateLock world_lock(server.world_state->mutex);
						auto res = touched_msg->world->getObjects(world_lock).find(touched_msg->object_uid);
						if(res != touched_msg->world->getObjects(world_lock).end())
						{
							WorldObject* ob = res.getValue().ptr();

							// Execute doOnUserTouchedObject event handler in any scripts that are listening for onUserTouchedObject for this object
							if(ob->event_handlers)
								ob->event_handlers->executeOnUserTouchedObjectHandlers(touched_msg->avatar_uid, ob->uid, world_lock);
						}
					}
					else if(dynamic_cast<UserMovedNearToObjectThreadMessage*>(msg.ptr()))
					{
						const UserMovedNearToObjectThreadMessage* moved_msg = static_cast<UserMovedNearToObjectThreadMessage*>(msg.ptr());

						// Look up object
						WorldStateLock world_lock(server.world_state->mutex);
						auto res = moved_msg->world->getObjects(world_lock).find(moved_msg->object_uid);
						if(res != moved_msg->world->getObjects(world_lock).end())
						{
							WorldObject* ob = res.getValue().ptr();

							// Execute onUserMovedNearToObject event handler in any scripts that are listening for onUserMovedNearToObject for this object
							if(ob->event_handlers)
								ob->event_handlers->executeOnUserMovedNearToObjectHandlers(moved_msg->avatar_uid, ob->uid, world_lock);
						}
					}
					else if(dynamic_cast<UserMovedAwayFromObjectThreadMessage*>(msg.ptr()))
					{
						const UserMovedAwayFromObjectThreadMessage* moved_msg = static_cast<UserMovedAwayFromObjectThreadMessage*>(msg.ptr());

						// Look up object
						WorldStateLock world_lock(server.world_state->mutex);
						auto res = moved_msg->world->getObjects(world_lock).find(moved_msg->object_uid);
						if(res != moved_msg->world->getObjects(world_lock).end())
						{
							WorldObject* ob = res.getValue().ptr();

							// Execute event handler in any scripts that are listening on this object
							if(ob->event_handlers)
								ob->event_handlers->executeOnUserMovedAwayFromObjectHandlers(moved_msg->avatar_uid, moved_msg->object_uid, world_lock);
						}
					}
					else if(dynamic_cast<UserEnteredParcelThreadMessage*>(msg.ptr()))
					{
						const UserEnteredParcelThreadMessage* parcel_msg = static_cast<UserEnteredParcelThreadMessage*>(msg.ptr());

						if(parcel_msg->object_uid.valid())
						{
							// Look up object
							WorldStateLock world_lock(server.world_state->mutex);
							auto res = parcel_msg->world->getObjects(world_lock).find(parcel_msg->object_uid);
							if(res != parcel_msg->world->getObjects(world_lock).end())
							{
								WorldObject* ob = res.getValue().ptr();

								// Execute event handler in any scripts that are listening on this object
								if(ob->event_handlers)
									ob->event_handlers->executeOnUserEnteredParcelHandlers(parcel_msg->avatar_uid, parcel_msg->object_uid, parcel_msg->parcel_id, world_lock);
							}
						}
						else
						{
							// If object_uid is invalid, then this event is not from a script, but just from a user entering a parcel.
							// See if there are any social events currently happening on this parcel, if there are, add user to attendee list.
							if(parcel_msg->client_user_id.valid())
							{
								const TimeStamp current_time = TimeStamp::currentTime();

								WorldStateLock world_lock(server.world_state->mutex);
								for(auto it = server.world_state->events.begin(); it != server.world_state->events.end(); ++it)
								{
									SubEvent* event = it->second.ptr();
									if((event->parcel_id == parcel_msg->parcel_id) && // If event is at this parcel
										(event->start_time <= current_time) && // and is currently happening
										(event->end_time >= current_time))
									{
										// Add the client to the event attendee list (if not already inserted)
										const bool inserted = event->attendee_ids.insert(parcel_msg->client_user_id).second;
										if(inserted)
											server.world_state->addEventAsDBDirty(event);
									}
								}
							}
						}
					}
					else if(dynamic_cast<UserExitedParcelThreadMessage*>(msg.ptr()))
					{
						const UserExitedParcelThreadMessage* parcel_msg = static_cast<UserExitedParcelThreadMessage*>(msg.ptr());

						// Look up object
						WorldStateLock world_lock(server.world_state->mutex);
						auto res = parcel_msg->world->getObjects(world_lock).find(parcel_msg->object_uid);
						if(res != parcel_msg->world->getObjects(world_lock).end())
						{
							WorldObject* ob = res.getValue().ptr();

							// Execute event handler in any scripts that are listening on this object
							if(ob->event_handlers)
								ob->event_handlers->executeOnUserExitedParcelHandlers(parcel_msg->avatar_uid, parcel_msg->object_uid, parcel_msg->parcel_id, world_lock);
						}
					}
					else if(dynamic_cast<NewResourceGenerated*>(msg.ptr()))
					{
						NewResourceGenerated* gen_msg = static_cast<NewResourceGenerated*>(msg.ptr());

						// Send NewResourceOnServer message to connected clients
						{
							MessageUtils::initPacket(scratch_packet, Protocol::NewResourceOnServer);
							scratch_packet.writeStringLengthFirst(gen_msg->URL);
							MessageUtils::updatePacketLengthField(scratch_packet);

							Lock lock3(server.worker_thread_manager.getMutex());
							for(auto i = server.worker_thread_manager.getThreads().begin(); i != server.worker_thread_manager.getThreads().end(); ++i)
							{
								assert(dynamic_cast<WorkerThread*>(i->getPointer()));
								static_cast<WorkerThread*>(i->getPointer())->enqueueDataToSend(scratch_packet);
							}
						}
					}
					else if(dynamic_cast<AIChatResponseDataMessage*>(msg.ptr()))
					{
						AIChatResponseDataMessage* chat_msg = static_cast<AIChatResponseDataMessage*>(msg.ptr());

						// These messages come from LLMThreads and are sent when some streaming data is received from a LLM cloud server.
						// Pass on to the relevant chatbot.
						Reference<LLMThreadUser> user = chat_msg->user.upgradeToStrongRef();
						if(user.isType<ChatBot>())
						{
							ChatBotRef chatbot = user.downcast<ChatBot>();
							if(chatbot)
							{
								WorldStateLock world_lock(server.world_state->mutex);
								chatbot->handleLLMChatResponse(chat_msg->message, &server, world_lock);
							}
						}
					}
					else if(dynamic_cast<AIChatResponseDoneMessage*>(msg.ptr()))
					{
						AIChatResponseDoneMessage* done_msg = static_cast<AIChatResponseDoneMessage*>(msg.ptr());

						Reference<LLMThreadUser> user = done_msg->user.upgradeToStrongRef();
						if(user.isType<ChatBot>())
						{
							ChatBotRef chatbot = user.downcast<ChatBot>();
							if(chatbot)
							{
								WorldStateLock world_lock(server.world_state->mutex);
								chatbot->handleLLMChatResponseDone(&server, world_lock);
							}
						}
					}
					else if(dynamic_cast<AIToolFunctionCallMessage*>(msg.ptr()))
					{
						AIToolFunctionCallMessage* tool_msg = static_cast<AIToolFunctionCallMessage*>(msg.ptr());

						Reference<LLMThreadUser> user = tool_msg->user.upgradeToStrongRef();
						if(user.isType<ChatBot>())
						{
							ChatBotRef chatbot = user.downcast<ChatBot>();
							if(chatbot)
							{
								WorldStateLock world_lock(server.world_state->mutex);
								chatbot->handleLLMToolFunctionCall(tool_msg->calls->calls, &server, world_lock);
							}
						}
					}
				}
			}

			// UIDs of objects created since the last iteration.  A new object may use resources that are already present on the server (e.g. a summoned vehicle model), in which
			// case there is no resource upload to trigger generation of the optimised/LOD meshes and basis textures for it, so we need to trigger it here.
			new_ob_UIDs.clear();

			{ // Begin scope for world_state->mutex lock

				WorldStateLock lock(server.world_state->mutex);

				// Insert objects created by createObject() since the last tick into their worlds' object maps.  This is done before the object changes loop below
				// sends ObjectCreated messages for them.  No scripts are run here, so ephemeral_obs_pending_insert isn't added to while iterating over it.
				// Objects already removed by the expiry loop below, e.g. with destroyObject() straight after createObject(), aren't inserted, as nothing would remove them again.
				newly_inserted_ephemeral_obs.swap(server.world_state->ephemeral_obs_pending_insert);
				for(size_t i=0; i<newly_inserted_ephemeral_obs.size(); ++i)
					if(newly_inserted_ephemeral_obs[i].ob->state != WorldObject::State_Dead)
						newly_inserted_ephemeral_obs[i].world->getObjects(lock).insert(newly_inserted_ephemeral_obs[i].ob->uid, newly_inserted_ephemeral_obs[i].ob);

				for(auto world_it = server.world_state->world_states.begin(); world_it != server.world_state->world_states.end(); ++world_it)
				{
					ServerWorldState* world_state = world_it->second.ptr();

					std::vector<uint8>& world_packets = broadcast_packets[world_state];

					// Generate packets for avatar changes
					ServerWorldState::AvatarMapType& avatars = world_state->getAvatars(lock);
					avatars_to_remove.clear();
					for(auto i = avatars.valuesBegin(); i != avatars.valuesEnd(); ++i)
					{
						Avatar* avatar = i.getValue().ptr();
						if(avatar->other_dirty)
						{
							if(avatar->state == Avatar::State_Alive)
							{
								// Send AvatarFullUpdate packet
								MessageUtils::initPacket(scratch_packet, Protocol::AvatarFullUpdate);
								writeAvatarToNetworkStream(*avatar, scratch_packet);

								enqueueMessageToBroadcast(scratch_packet, world_packets);

								avatar->other_dirty = false;
								avatar->transform_dirty = false;
							}
							else if(avatar->state == Avatar::State_JustCreated)
							{
								// Send AvatarCreated packet
								MessageUtils::initPacket(scratch_packet, Protocol::AvatarCreated);
								writeAvatarToNetworkStream(*avatar, scratch_packet);

								enqueueMessageToBroadcast(scratch_packet, world_packets);

								avatar->state = Avatar::State_Alive;
								avatar->other_dirty = false;
								avatar->transform_dirty = false;
							}
							else if(avatar->state == Avatar::State_Dead)
							{
								// Send AvatarDestroyed packet
								MessageUtils::initPacket(scratch_packet, Protocol::AvatarDestroyed);
								writeToStream(avatar->uid, scratch_packet);

								enqueueMessageToBroadcast(scratch_packet, world_packets);

								conPrint("Removing avatar '" + avatar->name + "' from world_state->avatars");

								avatars_to_remove.push_back(avatar); // Don't erase while iterating over avatar list (undefined), add to avatars_to_remove to remove later.
							}
							else
							{
								assert(0);
							}
						}
						else if(avatar->transform_dirty)
						{
							if(avatar->state == Avatar::State_Alive)
							{
								// Send AvatarTransformUpdate packet
								MessageUtils::initPacket(scratch_packet, Protocol::AvatarTransformUpdate);
								writeToStream(avatar->uid, scratch_packet);
								writeToStream(avatar->pos, scratch_packet);
								writeToStream(avatar->rotation, scratch_packet);
								scratch_packet.writeUInt32(avatar->anim_state);

								enqueueMessageToBroadcast(scratch_packet, world_packets);

								avatar->transform_dirty = false;
							}
						}
					}

					// Remove any dead avatars
					for(size_t i=0; i<avatars_to_remove.size(); ++i)
						avatars.erase(avatars_to_remove[i]->uid);


					// Generate packets for object changes
					ServerWorldState::DirtyFromRemoteObjectSetType& dirty_from_remote_objects = world_state->getDirtyFromRemoteObjects(lock);
					for(size_t i=0; i != dirty_from_remote_objects.size(); ++i)
					{
						WorldObject* ob = dirty_from_remote_objects[i].ptr();
						if(BitUtils::isBitSet(ob->from_remote_dirty, WorldObject::OTHER_DIRTY))
						{
							// The ObjectFullUpdate, ObjectCreated or ObjectDestroyed message covers all changes apart from linear velocity, so the other dirty bits are cleared below without sending their messages.
							// conPrint("Object 'other' dirty, sending full update");

							if(ob->state == WorldObject::State_Alive)
							{
								// Send ObjectFullUpdate packet
								MessageUtils::initPacket(scratch_packet, Protocol::ObjectFullUpdate);
								ob->writeToNetworkStream(scratch_packet);

								enqueueMessageToBroadcast(scratch_packet, world_packets);

								server.world_state->markAsChanged();
							}
							else if(ob->state == WorldObject::State_JustCreated)
							{
								// Send ObjectCreated packet
								MessageUtils::initPacket(scratch_packet, Protocol::ObjectCreated);
								ob->writeToNetworkStream(scratch_packet);

								enqueueMessageToBroadcast(scratch_packet, world_packets);

								ob->state = WorldObject::State_Alive;
								server.world_state->markAsChanged();

								new_ob_UIDs.push_back(ob->uid);
							}
							else if(ob->state == WorldObject::State_Dead)
							{
								// An ephemeral object deleted by a user: call its onDestroyed callback while it's still in the object map.
								// The callback can add to dirty_from_remote_objects, which is why this loop indexes it rather than using iterators.  ob stays valid, as the
								// vector's elements are references.
								if(ob->isEphemeralScriptCreated())
									callOnDestroyedCallbackForEphemeralOb(world_state, ob, lock);

								// Send ObjectDestroyed packet
								MessageUtils::initPacket(scratch_packet, Protocol::ObjectDestroyed);
								writeToStream(ob->uid, scratch_packet);

								enqueueMessageToBroadcast(scratch_packet, world_packets);

								// Destroy the script now, rather than when the last reference to the object goes away, so that its timers and event handlers stop.
								// Destroy event_handlers before the script, so that Lua function refs are freed properly.
								ob->event_handlers = nullptr;
								ob->sub_lua_script = nullptr;

								// Remove from dirty-set, so it's not updated in DB.
								//world_state->getDBDirtyWorldObjects(lock).erase(ob);

								// Add DB record to list of records to be deleted.
								server.world_state->db_records_to_delete.insert(ob->database_key);

								// Remove ob from object map
								world_state->getObjects(lock).erase(ob->uid);

								conPrint("Removed object from world_state->objects");
								server.world_state->markAsChanged();
							}
							else
							{
								conPrint("ERROR: invalid object state (ob->state=" + toString(ob->state) + ")");
								assert(0);
							}
						}
						else if(ob->state == WorldObject::State_Alive)
						{
							// Send a message for each individual change.
							if(BitUtils::isBitSet(ob->from_remote_dirty, WorldObject::TRANSFORM_DIRTY))
							{
								//conPrint("Object 'transform' dirty, sending transform update");

								// Send ObjectTransformUpdate packet
								MessageUtils::initPacket(scratch_packet, Protocol::ObjectTransformUpdate);
								writeToStream(ob->uid, scratch_packet);
								writeToStream(ob->pos, scratch_packet);
								writeToStream(ob->axis, scratch_packet);
								scratch_packet.writeFloat(ob->angle);
								writeToStream(ob->scale, scratch_packet);

								scratch_packet.writeUInt32(ob->last_transform_update_avatar_uid);

								enqueueMessageToBroadcast(scratch_packet, world_packets);

								server.world_state->markAsChanged();
							}

							if(BitUtils::isBitSet(ob->from_remote_dirty, WorldObject::PHYSICS_TRANSFORM_DIRTY))
							{
								//conPrint("Object 'physics transform' dirty, sending physics transform update");

								// Send ObjectPhysicsTransformUpdate packet
								MessageUtils::initPacket(scratch_packet, Protocol::ObjectPhysicsTransformUpdate);
								writeToStream(ob->uid, scratch_packet);
								writeToStream(ob->pos, scratch_packet);

								const Quatf rot = Quatf::fromAxisAndAngle(ob->axis, ob->angle);
								scratch_packet.writeData(&rot.v.x, sizeof(float) * 4);

								scratch_packet.writeData(ob->linear_vel.x, sizeof(float) * 3);
								scratch_packet.writeData(ob->angular_vel.x, sizeof(float) * 3);

								scratch_packet.writeUInt32(ob->last_transform_update_avatar_uid);
								scratch_packet.writeDouble(ob->last_transform_client_time);

								enqueueMessageToBroadcast(scratch_packet, world_packets);

								server.world_state->markAsChanged();
							}

							if(BitUtils::isBitSet(ob->from_remote_dirty, WorldObject::LIGHTMAP_URL_DIRTY))
							{
								// Send ObjectLightmapURLChanged packet
								MessageUtils::initPacket(scratch_packet, Protocol::ObjectLightmapURLChanged);
								writeToStream(ob->uid, scratch_packet);
								scratch_packet.writeStringLengthFirst(ob->lightmap_url);

								enqueueMessageToBroadcast(scratch_packet, world_packets);

								server.world_state->markAsChanged();
							}

							if(BitUtils::isBitSet(ob->from_remote_dirty, WorldObject::MODEL_URL_DIRTY))
							{
								// Send ObjectModelURLChanged packet
								MessageUtils::initPacket(scratch_packet, Protocol::ObjectModelURLChanged);
								writeToStream(ob->uid, scratch_packet);
								scratch_packet.writeStringLengthFirst(ob->model_url);

								enqueueMessageToBroadcast(scratch_packet, world_packets);

								server.world_state->markAsChanged();
							}

							if(BitUtils::isBitSet(ob->from_remote_dirty, WorldObject::CONTENT_DIRTY))
							{
								// Send ObjectContentChanged packet
								MessageUtils::initPacket(scratch_packet, Protocol::ObjectContentChanged);
								writeToStream(ob->uid, scratch_packet);
								scratch_packet.writeStringLengthFirst(ob->content);

								enqueueMessageToBroadcast(scratch_packet, world_packets);

								server.world_state->markAsChanged();
							}

							if(BitUtils::isBitSet(ob->from_remote_dirty, WorldObject::FLAGS_DIRTY))
							{
								// Send ObjectFlagsChanged packet
								MessageUtils::initPacket(scratch_packet, Protocol::ObjectFlagsChanged);
								writeToStream(ob->uid, scratch_packet);
								scratch_packet.writeUInt32(ob->flags);

								enqueueMessageToBroadcast(scratch_packet, world_packets);

								server.world_state->markAsChanged();
							}
						}

						// Send after any ObjectCreated message above, so that clients have the object when they receive this.
						if(BitUtils::isBitSet(ob->from_remote_dirty, WorldObject::LINEAR_VEL_DIRTY) && (ob->state == WorldObject::State_Alive))
						{
							// Send ObjectLinearVelChanged packet
							MessageUtils::initPacket(scratch_packet, Protocol::ObjectLinearVelChanged);
							writeToStream(ob->uid, scratch_packet);
							scratch_packet.writeData(ob->linear_vel.x, sizeof(float) * 3);

							enqueueMessageToBroadcast(scratch_packet, world_packets);
						}

						ob->from_remote_dirty = 0;
						ob->in_dirty_from_remote_set = false;
					}

					dirty_from_remote_objects.clear();


					// Call think() on chatbots
					const ServerWorldState::ChatBotMapType& chatbots = world_state->getChatBots(lock);
					for(auto i = chatbots.begin(); i != chatbots.end(); ++i)
					{
						ChatBot* chatbot = i->second.ptr();

						try
						{
							ChatBot::ThinkResults results = chatbot->think(&server, lock); // TODO: only do on active chatbots.

							if(results.new_llm_thread)
								server.llm_thread_manager.addThread(results.new_llm_thread);

							if(results.llm_thread_being_killed)
								server.llm_thread_manager.removeThread(results.llm_thread_being_killed);
						}
						catch(glare::Exception& e)
						{
							conPrint("Exception executing chatbot->think: " + e.what());
						}
					}

				} // End for each server world


				// Iterate over the ephemeral objects and see if we should kill any of them.
				// Take out the objects that were already deleted some other way (whose onDestroyed callbacks were called when they were removed, see the
				// State_Dead case above), and those whose lifetime is up, which are removed below.
				const double cur_global_time = server.getCurrentGlobalTime();
				expired_ephemeral_obs.clear();
				for(size_t i=0; i<server.world_state->ephemeral_objects.size(); )
				{
					const ServerAllWorldsState::EphemeralObInfo& ob_info = server.world_state->ephemeral_objects[i];
					if((ob_info.ob->state == WorldObject::State_Dead) || (cur_global_time >= ob_info.ob->die_time))
					{
						ob_info.creator->num_live_ephemeral_obs--;
						assert(ob_info.creator->num_live_ephemeral_obs >= 0);

						if(ob_info.ob->state != WorldObject::State_Dead)
							expired_ephemeral_obs.push_back(ob_info);

						// Remove object from ephemeral_objects vector: swap with last element in vector then remove it.
						server.world_state->ephemeral_objects[i] = server.world_state->ephemeral_objects.back();
						server.world_state->ephemeral_objects.pop_back();
					}
					else
						++i;
				}

				// Call the onDestroyed callbacks of the expired objects before removing any of them, so that each callback can read its object, and the other expired objects.
				// This is done after the loop above, as a callback can call createObject(), which adds to ephemeral_objects.
				for(size_t i=0; i<expired_ephemeral_obs.size(); ++i)
					callOnDestroyedCallbackForEphemeralOb(expired_ephemeral_obs[i].world, expired_ephemeral_obs[i].ob.ptr(), lock);

				for(size_t i=0; i<expired_ephemeral_obs.size(); ++i)
				{
					WorldObject* ob = expired_ephemeral_obs[i].ob.ptr();

					std::vector<uint8>& world_packets = broadcast_packets[expired_ephemeral_obs[i].world];

					// Send ObjectDestroyed packet
					MessageUtils::initPacket(scratch_packet, Protocol::ObjectDestroyed);
					writeToStream(ob->uid, scratch_packet);

					enqueueMessageToBroadcast(scratch_packet, world_packets);

					// Remove ob from object map
					expired_ephemeral_obs[i].world->getObjects(lock).erase(ob->uid);

					ob->state = WorldObject::State_Dead;

					// Destroy the script now, rather than when the last reference to the object goes away, so that its timers and event handlers stop.
					// Destroy event_handlers before the script, so that Lua function refs are freed properly.
					ob->event_handlers = nullptr;
					ob->sub_lua_script = nullptr;
				}
				expired_ephemeral_obs.clear(); // Release the object references.


				// Create and run scripts for the objects created by createObject() that were inserted above.
				// Objects created by scripts run here are added to ephemeral_obs_pending_insert, and are inserted on the next tick.
				for(size_t i=0; i<newly_inserted_ephemeral_obs.size(); ++i)
				{
					WorldObject* ob = newly_inserted_ephemeral_obs[i].ob.ptr();

					// Don't create a script for objects that have expired or been deleted, or that already have a script (e.g. the script was edited by a client before it was created here).
					if(!ob->script.empty() && (ob->state != WorldObject::State_Dead) && !ob->sub_lua_script)
						server.recreateLuaScriptForObject(ob, newly_inserted_ephemeral_obs[i].world, lock);
				}
				newly_inserted_ephemeral_obs.clear();


				if(server.world_state->server_admin_message_changed)
				{
					conPrint("Sending ServerAdminMessages to clients...");

					// Send out ServerAdminMessageID packets to clients
					MessageUtils::initPacket(scratch_packet, Protocol::ServerAdminMessageID);
					scratch_packet.writeStringLengthFirst(server.world_state->server_admin_message);
					MessageUtils::updatePacketLengthField(scratch_packet);

					Lock lock3(server.worker_thread_manager.getMutex());
					for(auto i = server.worker_thread_manager.getThreads().begin(); i != server.worker_thread_manager.getThreads().end(); ++i)
					{
						assert(dynamic_cast<WorkerThread*>(i->ptr()));
						static_cast<WorkerThread*>(i->ptr())->enqueueDataToSend(scratch_packet);
					}

					server.world_state->server_admin_message_changed = false;
				}

			} // End scope for world_state->mutex lock

			// Get the MeshLODGenThread to check if the new objects need optimised/LOD meshes or basis textures generated for them.
			for(size_t i=0; i<new_ob_UIDs.size(); ++i)
				server.enqueueMsgForLodGenThread(new CheckGenResourcesForObject(new_ob_UIDs[i]));

			// Enqueue packets to worker threads to send
			// For each connected client, get packets for the world the client is connected to, and send to them.
			{
				Lock lock2(server.worker_thread_manager.getMutex());
				for(auto i = server.worker_thread_manager.getThreads().begin(); i != server.worker_thread_manager.getThreads().end(); ++i)
				{
					WorkerThread* worker = static_cast<WorkerThread*>(i->ptr());
					auto res = broadcast_packets.find(worker->m_cur_world_state.load(std::memory_order_relaxed));
					if(res != broadcast_packets.end())
					{
						const std::vector<uint8>& packets = res->second;
						if(!packets.empty())
							worker->enqueueDataToSend(packets);
					}
				}
			}

			// Clear broadcast_packets vectors of packets.
			for(auto it = broadcast_packets.begin(); it != broadcast_packets.end(); ++it)
				it->second.clear();
			
			if((loop_iter % 40) == 0) // Approx every 4 s.
			{
				// Send out TimeSyncMessage packets to clients
				MessageUtils::initPacket(scratch_packet, Protocol::TimeSyncMessage);
				scratch_packet.writeDouble(server.getCurrentGlobalTime());
				MessageUtils::updatePacketLengthField(scratch_packet);

				Lock lock3(server.worker_thread_manager.getMutex());
				for(auto i = server.worker_thread_manager.getThreads().begin(); i != server.worker_thread_manager.getThreads().end(); ++i)
				{
					assert(dynamic_cast<WorkerThread*>(i->ptr()));
					static_cast<WorkerThread*>(i->ptr())->enqueueDataToSend(scratch_packet);
				}
			}

#if USE_GLARE_PARCEL_AUCTION_CODE
			if(server_config.update_parcel_sales && ((loop_iter % 512) == 0)) // Approx every 50 s.
			{
				AuctionManagement::updateParcelSales(*server.world_state);

				// Want want to list new parcels (to bring the total number being listed up to our target number) every day at midnight UTC.
				/*int hour, day, year;
				Clock::getHourDayOfYearAndYear(Clock::getSecsSince1970(), hour, day, year);
				
				const bool different_day = 
					server.world_state->last_parcel_update_info.last_parcel_sale_update_year != year ||
					server.world_state->last_parcel_update_info.last_parcel_sale_update_day != day;
				
				const bool initial_listing = server.world_state->last_parcel_update_info.last_parcel_sale_update_year == 0;
				
				if(initial_listing || different_day)
				{
					updateParcelSales(*server.world_state);
					server.world_state->last_parcel_update_info.last_parcel_sale_update_hour = hour;
					server.world_state->last_parcel_update_info.last_parcel_sale_update_day = day;
					server.world_state->last_parcel_update_info.last_parcel_sale_update_year = year;
					
					server.world_state->last_parcel_update_info.db_dirty = true; // Save to DB
					server.world_state->markAsChanged();
				}*/
			}
#endif
			if((loop_iter % 1024) == 64) // Approx every 100 s.
				if(isFeatureFlagSet(server.world_state, ServerAllWorldsState::DO_WORLD_MAINTENANCE_FEATURE_FLAG))
					WorldMaintenance::removeOldVehicles(server.world_state);


			// Do an explicit garbage collection step for each Lua VM, approx every second.
			// Luau only does GC work when Lua code allocates, so otherwise garbage (e.g. from destroyed scripts) may not be collected in a VM that isn't running code,
			// or whose GC is waiting to start the next cycle at a heap size that max_total_mem_allowed won't let it reach.
			if((loop_iter % 10) == 5)
			{
				const int lua_vm_gc_step_size_KB = 32; // Amount of GC work per step, as KB of allocation.  A full cycle over a heap of N KB takes very roughly N / 256 steps.

				WorldStateLock lock(server.world_state->mutex);
				Timer gc_timer;
				for(auto it = server.world_state->lua_vms.begin(); it != server.world_state->lua_vms.end(); ++it)
					it->second->lua_vm->doGCStep(lua_vm_gc_step_size_KB);
				server.world_state->last_lua_vms_gc_step_time_s = gc_timer.elapsed(); // Shown in the Lua VM stats on the admin page.
			}


			if((loop_iter % 100) == 10) // Approx every 10 s.
			{
				const double cur_time = Clock::getCurTimeRealSec();
				const double elapsed = cur_time - last_lua_vm_scan_time;

				{
					WorldStateLock lock(server.world_state->mutex);
					for(auto it = server.world_state->lua_vms.begin(); it != server.world_state->lua_vms.end(); ++it)
					{
						SubstrataLuaVM* sub_lua_vm = it->second.ptr();
						LuaVM* lua_vm = sub_lua_vm->lua_vm.ptr();
						
						const uint64 last_period_total_num_interrupts = lua_vm->total_num_interrupts - sub_lua_vm->current_period_start_total_num_interrupts;
						sub_lua_vm->last_period_interrupts_per_sec = last_period_total_num_interrupts / elapsed;
						sub_lua_vm->current_period_start_total_num_interrupts = lua_vm->total_num_interrupts;
					}
				}

				last_lua_vm_scan_time = cur_time;
			}

			if(server.world_state->hasChanged() && (save_state_timer.elapsed() > 10.0))
			{
				try
				{
					// Save world state to disk
					WorldStateLock lock(server.world_state->mutex);

					server.world_state->serialiseToDisk(lock);

					server.world_state->clearChangedFlag();
					save_state_timer.reset();
				}
				catch(glare::Exception& e)
				{
					conPrint("Warning: saving world state to disk failed: " + e.what());
					save_state_timer.reset(); // Reset timer so we don't try again straight away.
				}
			}

			{
				WorldStateLock lock(server.world_state->mutex);
				server.world_state->last_server_tick_time_s = tick_timer.elapsed(); // Shown on the admin page.
			}

			loop_iter++;

			//if(loop_iter > 100) // TEMP: test shutting down
			//	break;
		} // End of main server loop

		conPrint("Closing...");

		// Save world state to disk before terminating.
		conPrint("Saving world state to disk before program quits...");
		try
		{
			// Save world state to disk
			WorldStateLock lock(server.world_state->mutex);

			server.world_state->serialiseToDisk(lock);
		}
		catch(glare::Exception& e)
		{
			conPrint("Warning: saving world state to disk failed: " + e.what());
		}

		// Shut down threads in reverse order of creation
		conPrint("Stopping threads...");

		thread_manager.killThreadsBlocking();

		web_thread_manager.killThreadsBlocking();
	}
	catch(ArgumentParserExcep& e)
	{
		stdErrPrint("ArgumentParserExcep: " + e.what());
		return 1;
	}
	catch(glare::Exception& e)
	{
		stdErrPrint("glare::Exception: " + e.what());
		return 1;
	}

	Networking::shutdown();
	return 0;
}


Server::Server()
{
	world_state = new ServerAllWorldsState();
}


Server::~Server()
{
	conPrint("Stopping Server threads...");

	// Stop any threads that may refer to other data members first
	llm_thread_manager.killThreadsBlocking();
	dyn_tex_updater_thread_manager.killThreadsBlocking();
	udp_handler_thread_manager.killThreadsBlocking();
	mesh_lod_gen_thread_manager.killThreadsBlocking();
	worker_thread_manager.killThreadsBlocking();

	lua_http_manager = nullptr;

	message_queue.clear();
	timer_queue.clear();

	world_state = nullptr;
}


void Server::printFromLuaScript(LuaScript* script, const char* s, size_t len)
{
	const std::string message(s, len);

	// conPrint("LUA: " + message);

	// Store log message for user in the per-user script message log.
	
	SubstrataLuaScript* sub_lua_script = (SubstrataLuaScript*)script->userdata;

	logLuaMessage(message, UserScriptLogMessage::MessageType_print, sub_lua_script->world_object->uid, sub_lua_script->world_object->creator_id);

	sendScriptOutputMessageToCreatorClient(Protocol::ServerScriptOutput_Print, message, sub_lua_script->world_object->uid, sub_lua_script->world_object->creator_id);
}


void Server::errorOccurredFromLuaScript(LuaScript* script, const std::string& msg)
{
	// conPrint("LUA ERROR: " + msg);

	// Store log message for user in the per-user script message log.

	SubstrataLuaScript* sub_lua_script = (SubstrataLuaScript*)script->userdata;

	logLuaError(msg, sub_lua_script->world_object->uid, sub_lua_script->world_object->creator_id);
}


void Server::warningOccurredFromLuaScript(LuaScript* script, const std::string& msg)
{
	SubstrataLuaScript* sub_lua_script = (SubstrataLuaScript*)script->userdata;

	logLuaMessage("Warning: " + msg, UserScriptLogMessage::MessageType_warning, sub_lua_script->world_object->uid, sub_lua_script->world_object->creator_id);

	sendScriptOutputMessageToCreatorClient(Protocol::ServerScriptOutput_Warning, msg, sub_lua_script->world_object->uid, sub_lua_script->world_object->creator_id);
}


// Sends a ServerScriptOutput message to the clients logged in as script_creator_user_id, so they can show it in their log window and script editor.  Thread-safe
void Server::sendScriptOutputMessageToCreatorClient(uint32 output_type, const string_view msg, UID world_ob_uid, UserID script_creator_user_id)
{
	if(!script_creator_user_id.valid())
		return;

	const size_t max_msg_len = 16384; // Truncate very long messages.  Should be <= the max length the client reads in ClientThread.

	// NOTE: have inlined the Server::enqueuePacketToUser() code here so we can build the ServerScriptOutput message only if there is the right client actually currently connected.
	{
		Lock lock(worker_thread_manager.getMutex());

		m_temp_packet.clear(); // m_temp_packet is protected by worker_thread_manager.mutex.

		for(auto i = worker_thread_manager.getThreads().begin(); i != worker_thread_manager.getThreads().end(); ++i)
		{
			assert(dynamic_cast<WorkerThread*>(i->ptr()));
			WorkerThread* worker_thread = static_cast<WorkerThread*>(i->ptr());

			if((worker_thread->m_client_user_id.load(std::memory_order_relaxed) == script_creator_user_id.value()) &&
				(worker_thread->m_client_protocol_version.load(std::memory_order_relaxed) >= 59)) // ServerScriptOutput was added in protocol version 59.
			{
				if(m_temp_packet.buf.empty()) // If packet not built yet:
				{
					// Build the packet
					m_temp_packet.buf.reserve(myMin(max_msg_len, msg.size()) + 128);

					MessageUtils::initPacket(m_temp_packet, Protocol::ServerScriptOutput);
					writeToStream(world_ob_uid, m_temp_packet);
					m_temp_packet.writeUInt32(output_type);
					m_temp_packet.writeDouble(0.0); // Age: the output just happened.
					m_temp_packet.writeStringLengthFirst(msg.substr(0, max_msg_len)); // Truncate to max_msg_len.  (string_view::substr clamps the length, and doesn't copy.)
					MessageUtils::updatePacketLengthField(m_temp_packet);
				}

				worker_thread->enqueueDataToSend(m_temp_packet);
			}
		}
	}
}


void Server::logLuaMessage(const std::string& msg, UserScriptLogMessage::MessageType message_type, UID world_ob_uid, UserID script_creator_user_id)
{
	// Get (and create if needed) the per-user script log for script_creator_user_id
	Reference<UserScriptLog> user_script_log;
	{
		Lock lock(world_state->mutex);
		auto res = world_state->user_script_log.find(script_creator_user_id);
		if(res == world_state->user_script_log.end())
		{
			user_script_log = new UserScriptLog();
			world_state->user_script_log.insert(std::make_pair(script_creator_user_id, user_script_log));
		}
		else
			user_script_log = res->second;
	}

	{
		Lock lock(user_script_log->mutex);

		user_script_log->messages.push_back(UserScriptLogMessage({TimeStamp::currentTime(), message_type, world_ob_uid, msg}));

		const size_t MAX_NUM_PER_USER_LUA_MESSAGES = 1000;

		if(user_script_log->messages.size() > MAX_NUM_PER_USER_LUA_MESSAGES)
			user_script_log->messages.pop_front();
	}
}


void Server::recreateLuaScriptForObject(WorldObject* ob, ServerWorldState* world, WorldStateLock& lock)
{
	ob->sub_lua_script = NULL;

	if(hasPrefix(ob->script, "--lua") &&
		BitUtils::isBitSet(world_state->feature_flag_info.feature_flags, ServerAllWorldsState::SERVER_SCRIPT_EXEC_FEATURE_FLAG) &&
		ob->creator_id.valid())
	{
		try
		{
			// Get the SubstrataLuaVM for the user who created the object, or create it if it does not yet exist.  (Invalid UserID is the empty key, so creator_id must be valid, as checked above.)
			SubstrataLuaVM* lua_vm;
			auto res = world_state->lua_vms.find(ob->creator_id);
			if(res == world_state->lua_vms.end())
			{
				conPrint("Creating new SubstrataLuaVM for user " + ob->creator_id.toString() + "...");
				Timer timer;
				lua_vm = new SubstrataLuaVM(SubstrataLuaVM::SubstrataLuaVMArgs(this));
				conPrint("\tCreating SubstrataLuaVM took " + timer.elapsedStringMSWIthNSigFigs(4));
				world_state->lua_vms[ob->creator_id] = lua_vm;
			}
			else
				lua_vm = res->second.ptr();

			runtimeCheck(lua_vm);

			ob->sub_lua_script = new SubstrataLuaScript(lua_vm, /*script output handler=*/this, ob->script, ob, this, world, lock);
			ob->sub_lua_script->exec(lock);
		}
		catch(LuaScriptExcepWithLocation& e)
		{
			ob->sub_lua_script = nullptr;
			conPrint("Error creating SubstrataLuaScript for ob " + ob->uid.toString() + ": " + e.messageWithLocations());
			logLuaError(e.messageWithLocations(), ob->uid, ob->creator_id);
		}
		catch(glare::Exception& e)
		{
			ob->sub_lua_script = nullptr;
			conPrint("Error creating SubstrataLuaScript for ob " + ob->uid.toString() + ": " + e.what());
			logLuaError(e.what(), ob->uid, ob->creator_id);
		}
	}
}


void Server::logLuaError(const std::string& msg, UID world_ob_uid, UserID script_creator_user_id)
{
	const std::string full_msg = "Error: " + msg + "\nScript will be disabled.";
	logLuaMessage(full_msg, UserScriptLogMessage::MessageType_error, world_ob_uid, script_creator_user_id);

	sendScriptOutputMessageToCreatorClient(Protocol::ServerScriptOutput_Error, msg, world_ob_uid, script_creator_user_id);
}


double Server::getCurrentGlobalTime() const
{
	return Clock::getTimeSinceInit();
}


void Server::enqueueMsg(ThreadMessageRef msg)
{
	message_queue.enqueue(msg);
}


void Server::enqueueLuaHTTPRequest(Reference<LuaHTTPRequest> request)
{
	if(lua_http_manager)
		lua_http_manager->enqueueHTTPRequest(request);
}


void Server::clientUDPPortOpen(WorkerThread* worker_thread, const IPAddress& ip_addr, UID client_avatar_id)
{
	conPrint("Server::clientUDPPortOpen(): worker_thread: 0x" + toHexString((uint64)worker_thread) + ", ip_addr: " + ip_addr.toString());// + ", port: " + toString(client_UDP_port));

	{
		Lock lock(connected_clients_mutex);
		if(connected_clients.count(worker_thread) == 0)
		{
			connected_clients.insert(std::make_pair(worker_thread, 
				ServerConnectedClientInfo({ip_addr, client_avatar_id, /*client_UDP_port=*/-1})));
			connected_clients_changed = 1;
		}
	}
}


void Server::clientUDPPortBecameKnown(UID client_avatar_uid, const IPAddress& ip_addr, int client_UDP_port)
{
	bool change_made = false;
	{
		Lock lock(connected_clients_mutex);
		for(auto it = connected_clients.begin(); it != connected_clients.end(); ++it)
		{
			ServerConnectedClientInfo& info = it->second;
			if(info.client_avatar_id == client_avatar_uid)
			{
				if(it->second.client_UDP_port != client_UDP_port)
				{
					it->second.client_UDP_port = client_UDP_port;
					change_made = true;
					
				}
			}
		}
	}

	if(change_made)
	{
		connected_clients_changed = 1;

		conPrint("Server::clientUDPPortBecameKnown(): client with client_avatar_uid " + client_avatar_uid.toString() + ", ip_addr: " + ip_addr.toString() + ", has port: " + toString(client_UDP_port));
	}
}


// Enqueues packet to all WorkerThreads connected to the given world.
void Server::enqueuePacketToBroadcastForWorld(const SocketBufferOutStream& packet_buffer, ServerWorldState* world)
{
	Lock lock(worker_thread_manager.getMutex());
	for(auto i = worker_thread_manager.getThreads().begin(); i != worker_thread_manager.getThreads().end(); ++i)
	{
		assert(dynamic_cast<WorkerThread*>(i->ptr()));
		WorkerThread* worker_thread = static_cast<WorkerThread*>(i->ptr());

		if(worker_thread->m_cur_world_state.load(std::memory_order_relaxed) == world) // If connected to the given world:
		{
			worker_thread->enqueueDataToSend(packet_buffer);
		}
	}
}

// Enqueues packet to all WorkerThreads.
void Server::enqueuePacketToBroadcastForAllWorlds(const SocketBufferOutStream& packet_buffer)
{
	Lock lock(worker_thread_manager.getMutex());
	for(auto i = worker_thread_manager.getThreads().begin(); i != worker_thread_manager.getThreads().end(); ++i)
	{
		assert(dynamic_cast<WorkerThread*>(i->ptr()));
		WorkerThread* worker_thread = static_cast<WorkerThread*>(i->ptr());

		worker_thread->enqueueDataToSend(packet_buffer);
	}
}


void Server::enqueuePacketToUser(const SocketBufferOutStream& packet_buffer, UserID user_id, uint32 min_client_protocol_version)
{
	if(!user_id.valid())
		return;

	Lock lock(worker_thread_manager.getMutex());
	for(auto i = worker_thread_manager.getThreads().begin(); i != worker_thread_manager.getThreads().end(); ++i)
	{
		assert(dynamic_cast<WorkerThread*>(i->ptr()));
		WorkerThread* worker_thread = static_cast<WorkerThread*>(i->ptr());

		if((worker_thread->m_client_user_id.load(std::memory_order_relaxed) == user_id.value()) &&
			(worker_thread->m_client_protocol_version.load(std::memory_order_relaxed) >= min_client_protocol_version))
		{
			worker_thread->enqueueDataToSend(packet_buffer);
		}
	}
}


void Server::textureGenerationQueued(const URLString& URL)
{
	{
		Lock lock(texture_URLs_being_generated_mutex);
		texture_URLs_being_generated.insert(URL);
	}

	// Tell clients, so they can show a placeholder for the texture until it is generated.
	SocketBufferOutStream packet(SocketBufferOutStream::DontUseNetworkByteOrder);
	MessageUtils::initPacket(packet, Protocol::ResourceBeingProcessed);
	packet.writeStringLengthFirst(URL);
	MessageUtils::updatePacketLengthField(packet);

	enqueuePacketToBroadcastForAllWorlds(packet);
}


void Server::removeTextureURLBeingGenerated(const URLString& URL)
{
	Lock lock(texture_URLs_being_generated_mutex);
	texture_URLs_being_generated.erase(URL);
}


bool Server::isTextureURLBeingGenerated(const URLString& URL)
{
	Lock lock(texture_URLs_being_generated_mutex);
	return texture_URLs_being_generated.count(URL) > 0;
}


void Server::clientDisconnected(WorkerThread* worker_thread)
{
	conPrint("Server::clientDisconnected(): worker_thread: 0x" + toHexString((uint64)worker_thread));

	{
		Lock lock(connected_clients_mutex);
		connected_clients.erase(worker_thread);
		connected_clients_changed = 1;
	}
}
