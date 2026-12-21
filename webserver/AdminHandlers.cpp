/*=====================================================================
AdminHandlers.cpp
-----------------
Copyright Glare Technologies Limited 2021 -
=====================================================================*/
#include "AdminHandlers.h"


#include "RequestInfo.h"
#include "Response.h"
#include "Escaping.h"
#include "RuntimeCheck.h"
#include "ResponseUtils.h"
#include "WebServerResponseUtils.h"
#include "LoginHandlers.h"
#include "WorldHandlers.h"
#include "../server/ServerWorldState.h"
#include "../shared/URLUtils.h"
#include <graphics/BatchedMesh.h>
#include <ConPrint.h>
#include <Exception.h>
#include <Lock.h>
#include <Parser.h>
#include <Escaping.h>
#include <FileUtils.h>
#include <StringUtils.h>
#include <Timer.h>
#include <algorithm>
#include <map>
#include <set>


namespace AdminHandlers
{


std::string sharedAdminHeader(ServerAllWorldsState& world_state, const web::RequestInfo& request_info)
{
	std::string page_out = WebServerResponseUtils::standardHeader(world_state, request_info, /*page title=*/"Admin");

	page_out += "<p><a href=\"/admin\">Main admin page</a> | <a href=\"/admin_users\">Users</a> | <a href=\"/admin_parcels\">Parcels</a> | ";
	page_out += "<a href=\"/admin_parcel_auctions\">Parcel Auctions</a> | <a href=\"/admin_orders\">Orders</a> | <a href=\"/admin_sub_eth_transactions\">Eth Transactions</a> | <a href=\"/admin_map\">Map</a> | ";
	page_out += "<a href=\"/admin_news_posts\">News Posts</a> | <a href=\"/admin_lod_chunks\">LOD Chunks</a> | <a href=\"/admin_worlds\">Worlds</a> | <a href=\"/admin_world_stats\">World Stats</a> | <a href=\"/admin_gear\">Gear</a> </p>";

	return page_out;
}


void renderMainAdminPage(ServerAllWorldsState& world_state, const web::RequestInfo& request_info, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request_info))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	std::string page_out = sharedAdminHeader(world_state, request_info);

	page_out += "<p>Welcome!</p><br/><br/>";

	{ // Lock scope
		Lock lock(world_state.mutex);
		if(world_state.server_admin_message.empty())
		{
			page_out += "<p>No server admin message set.</p>";
		}
		else
		{
			page_out += "<p>Current server admin message: '"+ web::Escaping::HTMLEscape(world_state.server_admin_message) + "'.</p>";
		}
	} // End Lock scope

	page_out += "<form action=\"/admin_set_server_admin_message_post\" method=\"post\">";
	page_out += "<input type=\"text\" name=\"msg\" value=\"\">";
	page_out += "<input type=\"submit\" value=\"Set server admin message\" onclick=\"return confirm('Are you sure you want set the server admin message?');\" >";
	page_out += "</form>";

	{ // Lock scope
		Lock lock(world_state.mutex);

		if(world_state.read_only_mode)
			page_out += "<p>Server is in read-only mode!</p>";
		else
			page_out += "<p>Server is not in read-only mode.</p>";

		page_out += "<form action=\"/admin_set_read_only_mode_post\" method=\"post\">";
		page_out += "<input type=\"number\" name=\"read_only_mode\" value=\"" + toString(world_state.read_only_mode ? 1 : 0) + "\">";
		page_out += "<input type=\"submit\" value=\"Set server read-only mode (1 / 0)\" onclick=\"return confirm('Are you sure you want set the server read-only mode?');\" >";
		page_out += "</form>";
	} // End Lock scope

	page_out += "<br/><br/>";
	page_out += "<form action=\"/admin_force_dyn_tex_update_post\" method=\"post\">";
	page_out += "<input type=\"submit\" value=\"Force dynamic texture update checker to run\" onclick=\"return confirm('Are you sure you want to force the dynamic texture update checker to run?');\" >";
	page_out += "</form>";

	page_out += "<br/><br/>";

	{ // Lock scope
		Lock lock(world_state.mutex);

		const bool script_exec_enabled = BitUtils::isBitSet(world_state.feature_flag_info.feature_flags, ServerAllWorldsState::SERVER_SCRIPT_EXEC_FEATURE_FLAG);

		page_out += "<p>Server-side script execution: " + (script_exec_enabled ? 
			std::string("<span class=\"feature-enabled\">enabled</span>") : std::string("<span class=\"feature-disabled\">disabled</span>")) + 
			"</p>";

		page_out += "<form action=\"/admin_set_feature_flag_post\" method=\"post\">\n";
		page_out += "<input type=\"hidden\" name=\"flag_bit_index\" value=\"" + toString(BitUtils::highestSetBitIndex(ServerAllWorldsState::SERVER_SCRIPT_EXEC_FEATURE_FLAG)) + "\">\n";
		page_out += "<input type=\"number\" name=\"new_value\" value=\"" + toString(script_exec_enabled ? 1 : 0) + "\">\n";
		page_out += "<input type=\"submit\" value=\"Set server-side script execution enabled (1 / 0)\">\n";
		page_out += "</form>";


		const bool lua_http_enabled = BitUtils::isBitSet(world_state.feature_flag_info.feature_flags, ServerAllWorldsState::LUA_HTTP_REQUESTS_FEATURE_FLAG);

		page_out += "<p>Lua HTTP requests: " + (lua_http_enabled ? 
			std::string("<span class=\"feature-enabled\">enabled</span>") : std::string("<span class=\"feature-disabled\">disabled</span>")) + 
			"</p>";

		page_out += "<form action=\"/admin_set_feature_flag_post\" method=\"post\">";
		page_out += "<input type=\"hidden\" name=\"flag_bit_index\" value=\"" + toString(BitUtils::highestSetBitIndex(ServerAllWorldsState::LUA_HTTP_REQUESTS_FEATURE_FLAG)) + "\">";
		page_out += "<input type=\"number\" name=\"new_value\" value=\"" + toString(lua_http_enabled ? 1 : 0) + "\">";
		page_out += "<input type=\"submit\" value=\"Set Lua HTTP requests enabled (1 / 0)\" onclick=\"return confirm('Are you sure you want to change Lua HTTP requests?');\" >";
		page_out += "</form>";


		const bool do_world_maintenance_enabled = BitUtils::isBitSet(world_state.feature_flag_info.feature_flags, ServerAllWorldsState::DO_WORLD_MAINTENANCE_FEATURE_FLAG);

		page_out += "<p>Do world maintenance: " + (do_world_maintenance_enabled ? 
			std::string("<span class=\"feature-enabled\">enabled</span>") : std::string("<span class=\"feature-disabled\">disabled</span>")) + 
			"</p>";

		page_out += "<form action=\"/admin_set_feature_flag_post\" method=\"post\">";
		page_out += "<input type=\"hidden\" name=\"flag_bit_index\" value=\"" + toString(BitUtils::highestSetBitIndex(ServerAllWorldsState::DO_WORLD_MAINTENANCE_FEATURE_FLAG)) + "\">";
		page_out += "<input type=\"number\" name=\"new_value\" value=\"" + toString(do_world_maintenance_enabled ? 1 : 0) + "\">";
		page_out += "<input type=\"submit\" value=\"Do world maintenance (e.g. remove old bikes) (1 / 0)\" onclick=\"return confirm('Are you sure you want to change world maintenance?');\" >";
		page_out += "</form>";


		const bool chatbots_enabled = BitUtils::isBitSet(world_state.feature_flag_info.feature_flags, ServerAllWorldsState::CHATBOTS_FEATURE_FLAG);

		page_out += "<p>Run chatbots: " + (chatbots_enabled ? 
			std::string("<span class=\"feature-enabled\">enabled</span>") : std::string("<span class=\"feature-disabled\">disabled</span>")) + 
			"</p>";

		page_out += "<form action=\"/admin_set_feature_flag_post\" method=\"post\">";
		page_out += "<input type=\"hidden\" name=\"flag_bit_index\" value=\"" + toString(BitUtils::highestSetBitIndex(ServerAllWorldsState::CHATBOTS_FEATURE_FLAG)) + "\">";
		page_out += "<input type=\"number\" name=\"new_value\" value=\"" + toString(chatbots_enabled ? 1 : 0) + "\">";
		page_out += "<input type=\"submit\" value=\"Run chatbots\" onclick=\"return confirm('Are you sure you want to change chatbots?');\" >";
		page_out += "</form>";


		// Show some server stats
		page_out += "<h2>Server stats</h2>\n";
		page_out += "<table class=\"stats-table\">\n";
		page_out += "<tr><td>last server tick time: </td><td>" + doubleToStringMaxNDecimalPlaces(world_state.last_server_tick_time_s * 1000, 3) + " ms</td></tr>\n";
		page_out += "<tr><td>num worlds:            </td><td>" + toString(world_state.world_states.size()) + "</td></tr>\n";
		page_out += "</table>\n";


		// Show some Lua VM stats
		page_out += "<h2>LuaVM stats</h2>\n";

		uint64 sum_total_allocated = 0;
		uint64 sum_total_allocated_high_water_mark = 0;
		uint64 sum_max_total_mem_allowed = 0;
		uint64 sum_num_mem_allocation_failures = 0;
		uint64 sum_num_refs = 0;
		uint64 sum_total_num_interrupts = 0;
		int64 sum_num_scripts = 0;
		int64 sum_num_threads = 0;
		double sum_last_period_interrupts_per_sec = 0;

		for(auto it = world_state.lua_vms.begin(); it != world_state.lua_vms.end(); ++it)
		{
			const UserID user_id = it->first;
			page_out += "<p>User: <b>";
			// Look up user
			auto res = world_state.user_id_to_users.find(user_id);
			if(res == world_state.user_id_to_users.end())
			{
				page_out += "[User not found (id " + toString(user_id.value()) + ")]";
			}
			else
			{
				const User* user = res->second.ptr();
				page_out += web::Escaping::HTMLEscape(user->name);
			}
			page_out += "</b></p>";
			const SubstrataLuaVM* sub_lua_vm = it->second.ptr();
			const LuaVM* lua_vm = sub_lua_vm->lua_vm.ptr();

			sum_total_allocated += lua_vm->total_allocated;
			sum_total_allocated_high_water_mark += lua_vm->total_allocated_high_water_mark;
			sum_max_total_mem_allowed += lua_vm->options.max_total_mem_allowed;
			sum_num_mem_allocation_failures += lua_vm->num_mem_allocation_failures;
			sum_num_refs += lua_vm->getNumLuaValueReferences();
			sum_total_num_interrupts += lua_vm->total_num_interrupts;
			sum_last_period_interrupts_per_sec += sub_lua_vm->last_period_interrupts_per_sec;
			sum_num_scripts += lua_vm->num_scripts;
			sum_num_threads += lua_vm->num_threads;
			
			page_out += "<table class=\"stats-table\">\n";
			page_out += "<tr><td>total_allocated:                 </td><td>" + uInt64ToStringCommaSeparated(lua_vm->total_allocated) + " B </td></tr>\n";
			page_out += "<tr><td>total_allocated_high_water_mark: </td><td>" + uInt64ToStringCommaSeparated(lua_vm->total_allocated_high_water_mark) + " B </td></tr>\n";
			page_out += "<tr><td>max_total_mem_allowed:           </td><td>" + uInt64ToStringCommaSeparated(lua_vm->options.max_total_mem_allowed) + " B </td></tr>\n";
			page_out += "<tr><td>num_mem_allocation_failures:     </td><td>" + uInt64ToStringCommaSeparated(lua_vm->num_mem_allocation_failures) + "</td></tr>\n";
			page_out += "<tr><td>num lua value references:        </td><td>" + uInt64ToStringCommaSeparated(lua_vm->getNumLuaValueReferences()) + " refs</td></tr>\n";
			page_out += "<tr><td>total_num_interrupts:            </td><td>" + uInt64ToStringCommaSeparated(lua_vm->total_num_interrupts) + " interrupts</td></tr>\n";
			page_out += "<tr><td>last_interrupts_per_sec:         </td><td>" + doubleToStringMaxNDecimalPlaces(sub_lua_vm->last_period_interrupts_per_sec, 2) + " interrupts/s</td></tr>\n";
			page_out += "<tr><td>num_scripts:                     </td><td>" + toString(lua_vm->num_scripts) + "</td></tr>\n";
			page_out += "<tr><td>num_threads:                     </td><td>" + toString(lua_vm->num_threads) + "</td></tr>\n";
			page_out += "</table>\n";
		}

		page_out += "<h3>Totals</h3>";
		page_out += "<table class=\"stats-table\">\n";
		page_out += "<tr><td>total_allocated:                    </td><td>" + uInt64ToStringCommaSeparated(sum_total_allocated) + " B </td></tr>\n";
		page_out += "<tr><td>total_allocated_high_water_mark:    </td><td>" + uInt64ToStringCommaSeparated(sum_total_allocated_high_water_mark) + " B </td></tr>\n";
		page_out += "<tr><td>max_total_mem_allowed:              </td><td>" + uInt64ToStringCommaSeparated(sum_max_total_mem_allowed) + " B </td></tr>\n";
		page_out += "<tr><td>num_mem_allocation_failures:        </td><td>" + uInt64ToStringCommaSeparated(sum_num_mem_allocation_failures) + "</td></tr>\n";
		page_out += "<tr><td>num lua value references:           </td><td>" + uInt64ToStringCommaSeparated(sum_num_refs) + " refs</td></tr>\n";
		page_out += "<tr><td>total_num_interrupts:               </td><td>" + uInt64ToStringCommaSeparated(sum_total_num_interrupts) + " interrupts</td></tr>\n";
		page_out += "<tr><td>last_interrupts_per_sec:            </td><td>" + doubleToStringMaxNDecimalPlaces(sum_last_period_interrupts_per_sec, 2) + " interrupts/s</td></tr>\n";
		page_out += "<tr><td>total num scripts:                  </td><td>" + toString(sum_num_scripts) + "</td></tr>\n";
		page_out += "<tr><td>total num threads:                  </td><td>" + toString(sum_num_threads) + "</td></tr>\n";
		page_out += "<tr><td>last GC step time (all VMs):        </td><td>" + doubleToStringMaxNDecimalPlaces(world_state.last_lua_vms_gc_step_time_s * 1000, 3) + " ms</td></tr>\n";
		page_out += "</table>\n";
	} // End lock scope

	web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, page_out);
}


void renderUsersPage(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	std::string page_out = sharedAdminHeader(world_state, request);

	{ // Lock scope
		Lock lock(world_state.mutex);

		// Print out users
		page_out += "<h2>Users</h2>\n";

		for(auto it = world_state.user_id_to_users.begin(); it != world_state.user_id_to_users.end(); ++it)
		{
			const User* user = it->second.ptr();
			page_out += "<div>\n";
			page_out += "<a href=\"/admin_user/" + user->id.toString() + "\">id: " + user->id.toString() + "</a>,       username: " + web::Escaping::HTMLEscape(user->name) + ",       email: " + web::Escaping::HTMLEscape(user->email_address) + ",      joined " + user->created_time.timeAgoDescription() +
				"  linked eth address: <span class=\"eth-address\">" + user->controlled_eth_address + "</span>";
			page_out += "</div>\n";
		}

		/*page_out += "<table>";
		for(auto it = world_state.user_id_to_users.begin(); it != world_state.user_id_to_users.end(); ++it)
		{
		const User* user = it->second.ptr();
		page_out += "<tr>\n";
		page_out += "<td>" + user->id.toString() + "</td><td>" + web::Escaping::HTMLEscape(user->name) + "</td><td>" + web::Escaping::HTMLEscape(user->email_address) + "</td><td>" + user->created_time.timeAgoDescription() + "</td>";
		page_out += "</tr>\n";
		}
		page_out += "</table>";*/
	} // End Lock scope

	web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, page_out);
}


void renderAdminUserPage(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	// Parse user id from request path
	Parser parser(request.path);
	if(!parser.parseString("/admin_user/"))
		throw glare::Exception("Failed to parse /admin_user/");

	uint32 user_id;
	if(!parser.parseUnsignedInt(user_id))
		throw glare::Exception("Failed to parse user id");


	std::string page_out = sharedAdminHeader(world_state, request);

	{ // Lock scope
		Lock lock(world_state.mutex);

		page_out += "<h2>User " + toString(user_id) + "</h2>\n";

		auto res = world_state.user_id_to_users.find(UserID(user_id));
		if(res == world_state.user_id_to_users.end())
		{
			page_out += "No user with that id found.";
		}
		else
		{
			const User* user = res->second.ptr();

			page_out += "<p>\n";
			page_out += 
				"created_time: " + user->created_time.RFC822FormatedString() + "(" + user->created_time.timeAgoDescription() + ")<br/>" +
				"name: " + web::Escaping::HTMLEscape(user->name) + "<br/>" +
				"email_address: " + web::Escaping::HTMLEscape(user->email_address) + "<br/>" +
				"controlled_eth_address: " + web::Escaping::HTMLEscape(user->controlled_eth_address) + "<br/>" +
				"avatar model_url: " + web::Escaping::HTMLEscape(toStdString(user->avatar_settings.model_url)) + "<br/>" +
				"flags: " + toString(user->flags) + "<br/>";

			for(size_t i=0; i<user->password_resets.size(); ++i)
			{
				page_out += "Password reset " + toString(i) + ": created_time: " + 
					user->password_resets[i].created_time.timeAgoDescription() + "<br/>";
			}

			page_out += "</p>    \n";

			page_out += "<form action=\"/admin_set_user_as_world_gardener_post\" method=\"post\">";
			page_out += "<input type=\"hidden\" name=\"user_id\" value=\"" + toString(user_id) + "\">";
			page_out += "<input type=\"number\" name=\"gardener\" value=\"" + toString(BitUtils::isBitSet(user->flags, User::WORLD_GARDENER_FLAG) ? 1 : 0) + "\">";
			page_out += "<input type=\"submit\" value=\"Set as world gardener (1 / 0)\" onclick=\"return confirm('Are you sure you want set as world gardener?');\" >";
			page_out += "</form>";

			page_out += "</p>    \n";

			page_out += "<form action=\"/admin_set_user_allow_dyn_tex_update_post\" method=\"post\">";
			page_out += "<input type=\"hidden\" name=\"user_id\" value=\"" + toString(user_id) + "\">";
			page_out += "<input type=\"number\" name=\"allow\" value=\"" + toString(BitUtils::isBitSet(user->flags, User::ALLOW_DYN_TEX_UPDATE_CHECKING) ? 1 : 0) + "\">";
			page_out += "<input type=\"submit\" value=\"Allow user to do dynamic texture update checking (1 / 0)\" onclick=\"return confirm('Are you sure you want to allow user to do dynamic texture update checking?');\" >";
			page_out += "</form>";
		}
	} // End Lock scope

	web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, page_out);
}


void renderParcelsPage(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	std::string page_out = sharedAdminHeader(world_state, request);

	{ // Lock scope
		Lock lock(world_state.mutex);

		page_out += "<h2>Root world Parcels</h2>\n";

		//-----------------------
		page_out += "<hr/>";
		page_out += "<form action=\"/admin_regenerate_multiple_parcel_screenshots\" method=\"post\">";
		page_out += "start parcel id: <input type=\"number\" name=\"start_parcel_id\" value=\"" + toString(0) + "\"><br/>";
		page_out += "end parcel id: <input type=\"number\" name=\"end_parcel_id\" value=\"" + toString(10) + "\"><br/>";
		page_out += "<input type=\"submit\" value=\"Regenerate/recreate parcel screenshots\" onclick=\"return confirm('Are you sure you want to recreate parcel screenshots?');\" >";
		page_out += "</form>";
		page_out += "<hr/>";
		//-----------------------

		//-----------------------
		page_out += "<hr/>";
		page_out += "<form action=\"/admin_create_parcel\" method=\"post\">";
		page_out += "<input type=\"submit\" value=\"Create new parcel\" onclick=\"return confirm('Are you sure you want to create a parcel?');\" >";
		page_out += "</form>";
		page_out += "<hr/>";
		//-----------------------



		Reference<ServerWorldState> root_world = world_state.getRootWorldState();

		// Get parcels sorted by ID
		std::vector<const Parcel*> sorted_parcels;
		sorted_parcels.reserve(root_world->parcels.size());
		for(auto it = root_world->parcels.valuesBegin(); it != root_world->parcels.valuesEnd(); ++it)
			sorted_parcels.push_back(it.getValue().ptr());
		std::sort(sorted_parcels.begin(), sorted_parcels.end(), [](const Parcel* a, const Parcel* b) { return a->id < b->id; });

		for(size_t p=0; p<sorted_parcels.size(); ++p)
		{
			const Parcel* parcel = sorted_parcels[p];

			// Look up owner
			std::string owner_username;
			auto user_res = world_state.user_id_to_users.find(parcel->owner_id);
			if(user_res == world_state.user_id_to_users.end())
				owner_username = "[No user found]";
			else
				owner_username = user_res->second->name;

			page_out += "<p>\n";
			page_out += "<a href=\"/parcel/" + parcel->id.toString() + "\">Parcel " + parcel->id.toString() + "</a><br/>" +
				"owner: " + web::Escaping::HTMLEscape(owner_username) + "<br/>" +
				"description: " + web::Escaping::HTMLEscape(parcel->description) + "<br/>" +
				"created " + parcel->created_time.timeAgoDescription();

			// Get any auctions for parcel
			page_out += "<div>    \n";
			for(size_t i=0; i<parcel->parcel_auction_ids.size(); ++i)
			{
				const uint32 auction_id = parcel->parcel_auction_ids[i];
				auto auction_res = world_state.parcel_auctions.find(auction_id);
				if(auction_res != world_state.parcel_auctions.end())
				{
					const ParcelAuction* auction = auction_res->second.ptr();
					if(auction->auction_state == ParcelAuction::AuctionState_ForSale)
						page_out += " <a href=\"/parcel_auction/" + toString(auction->id) + "\">Auction " + toString(auction->id) + ": For sale</a><br/>";
					else if(auction->auction_state == ParcelAuction::AuctionState_Sold)
						page_out += " <a href=\"/parcel_auction/" + toString(auction->id) + "\">Auction " + toString(auction->id) + ": Parcel sold.</a><br/>";
				}
			}
			page_out += "</div>    \n";

			page_out += " <a href=\"/admin_create_parcel_auction/" + parcel->id.toString() + "\">Create auction</a>";

			page_out += "</p>\n";
			page_out += "<br/>  \n";
		}
	} // End Lock scope

	web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, page_out);
}


void renderParcelAuctionsPage(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	std::string page_out = sharedAdminHeader(world_state, request);

	{ // Lock scope
		Lock lock(world_state.mutex);

		page_out += "<h2>Parcel auctions</h2>\n";

		for(auto it = world_state.parcel_auctions.begin(); it != world_state.parcel_auctions.end(); ++it)
		{
			const ParcelAuction* auction = it->second.ptr();

			page_out += "<p>\n";
			page_out += "<a href=\"/admin_parcel_auction/" + toString(auction->id) + "\">Parcel Auction " + toString(auction->id) + "</a><br/>" +
				"parcel: <a href=\"/parcel/" + auction->parcel_id.toString() + "\">" + auction->parcel_id.toString() + "</a><br/>" + 
				"state: ";

			if(auction->auction_state == ParcelAuction::AuctionState_ForSale)
			{
				page_out += "for-sale";
				if(!auction->currentlyForSale())
					page_out += " [Expired]";
			}
			else if(auction->auction_state == ParcelAuction::AuctionState_Sold)
				page_out += "sold";
			//else if(auction->auction_state == ParcelAuction::AuctionState_NotSold)
			//	page_out += "not-sold";
			page_out += "<br/>";

			const bool order_id_valid = auction->order_id != std::numeric_limits<uint64>::max();

			page_out += 
				"start time: " + auction->auction_start_time.RFC822FormatedString() + "(" + auction->auction_start_time.timeDescription() + ")<br/>" + 
				"end time: " + auction->auction_end_time.RFC822FormatedString() + "(" + auction->auction_end_time.timeDescription() + ")<br/>" +
				"start price: " + toString(auction->auction_start_price) + ", end price: " + toString(auction->auction_end_price) + "<br/>" +
				"sold_price: " + toString(auction->sold_price) + "<br/>" +
				"sold time: " + auction->auction_sold_time.RFC822FormatedString() + "(" + auction->auction_sold_time.timeDescription() + ")<br/>" +
				(order_id_valid ? "order#: <a href=\"/admin_order/" + toString(auction->order_id) + "\">" + toString(auction->order_id) + "</a>" : "order: invalid (not set)") + "<br/>" + 
				"num locks: " + toString(auction->auction_locks.size());

			page_out += "</p>\n";
		}
	} // End Lock scope

	web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, page_out);
}


void renderAdminParcelAuctionPage(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	// Parse parcel auction id from request path
	Parser parser(request.path);
	if(!parser.parseString("/admin_parcel_auction/"))
		throw glare::Exception("Failed to parse /admin_parcel_auction/");

	uint32 auction_id;
	if(!parser.parseUnsignedInt(auction_id))
		throw glare::Exception("Failed to parse auction id");

	std::string page_out = sharedAdminHeader(world_state, request);

	{ // Lock scope
		Lock lock(world_state.mutex);

		auto res = world_state.parcel_auctions.find(auction_id);
		if(res != world_state.parcel_auctions.end())
		{
			const ParcelAuction* auction = res->second.ptr();

			page_out += "<h2>Parcel Auction " + toString(auction_id) + "</h2>\n";

			page_out += "<p>\n";
			page_out += "<a href=\"/parcel_auction/" + toString(auction->id) + "\">Parcel Auction " + toString(auction->id) + "</a><br/>" +
				"parcel: <a href=\"/parcel/" + auction->parcel_id.toString() + "\">" + auction->parcel_id.toString() + "</a><br/>" + 
				"state: ";

			if(auction->auction_state == ParcelAuction::AuctionState_ForSale)
			{
				page_out += "for-sale";
				if(!auction->currentlyForSale())
					page_out += " [Expired]";
			}
			else if(auction->auction_state == ParcelAuction::AuctionState_Sold)
				page_out += "sold";
			//else if(auction->auction_state == ParcelAuction::AuctionState_NotSold)
			//	page_out += "not-sold";
			page_out += "<br/>";

			page_out += 
				"start time: " + auction->auction_start_time.RFC822FormatedString() + "(" + auction->auction_start_time.timeDescription() + ")<br/>" + 
				"end time: " + auction->auction_end_time.RFC822FormatedString() + "(" + auction->auction_end_time.timeDescription() + ")<br/>" +
				"start price: " + toString(auction->auction_start_price) + ", end price: " + toString(auction->auction_end_price) + "<br/>" +
				"sold_price: " + toString(auction->sold_price) + "<br/>" +
				"sold time: " + auction->auction_sold_time.RFC822FormatedString() + "(" + auction->auction_sold_time.timeDescription() + ")<br/>" +
				"order#: <a href=\"/admin_order/" + toString(auction->order_id) + "\">" + toString(auction->order_id) + "</a><br/>";

			if(auction->isLocked())
			{
				page_out += "Locked<br/>";
			}
			else
			{
				page_out += "Not locked<br/>";
			}

			page_out += "<h3>Locks</h3>";

			for(size_t i=0; i<auction->auction_locks.size(); ++i)
			{
				const AuctionLock& auction_lock = auction->auction_locks[i];
				page_out += "<p>";

				// Look up user.
				std::string locker_username;
				auto user_res = world_state.user_id_to_users.find(auction_lock.locking_user_id);
				if(user_res == world_state.user_id_to_users.end())
					locker_username = "[No user found]";
				else
					locker_username = user_res->second->name;


				page_out += "created_time: " + auction_lock.created_time.timeAgoDescription() + "</br>";
				page_out += "lock_duration: " + toString(auction_lock.lock_duration) + " s</br>";
				page_out += "locking_user_id: " + auction_lock.locking_user_id.toString() + " (" + locker_username + ")</br>";

				page_out += "</p>";
			}


			page_out += "</p>\n";
		}
	} // End Lock scope

	web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, page_out);
}


void renderOrdersPage(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	std::string page_out = sharedAdminHeader(world_state, request);

	{ // Lock scope
		Lock lock(world_state.mutex);

		page_out += "<h2>Orders</h2>\n";

		for(auto it = world_state.orders.begin(); it != world_state.orders.end(); ++it)
		{
			const Order* order = it->second.ptr();

			// Look up user who made the order
			std::string orderer_username;
			auto user_res = world_state.user_id_to_users.find(order->user_id);
			if(user_res == world_state.user_id_to_users.end())
				orderer_username = "[No user found]";
			else
				orderer_username = user_res->second->name;


			page_out += "<p>\n";
			page_out += "<a href=\"/admin_order/" + toString(order->id) + "\">Order " + toString(order->id) + "</a>, " +
				"orderer: " + web::Escaping::HTMLEscape(orderer_username) + "<br/>" +
				"parcel: <a href=\"/parcel/" + order->parcel_id.toString() + "\">" + order->parcel_id.toString() + "</a>, " + "<br/>" +
				"created_time: " + order->created_time.RFC822FormatedString() + "(" + order->created_time.timeAgoDescription() + ")<br/>" +
				"payer_email: " + web::Escaping::HTMLEscape(order->payer_email) + "<br/>" +
				"gross_payment: " + ::toString(order->gross_payment) + "<br/>" +
				"paypal_data: " + web::Escaping::HTMLEscape(order->paypal_data.substr(0, 60)) + "...</br>" +
				"coinbase charge code: " + order->coinbase_charge_code + "</br>" +
				"coinbase charge status: " + order->coinbase_status + "</br>" +
				"confirmed: " + boolToString(order->confirmed);

			page_out += "</p>    \n";
		}
	} // End Lock scope

	web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, page_out);
}


void renderSubEthTransactionsPage(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	std::string page_out = sharedAdminHeader(world_state, request);

	{ // Lock scope
		Lock lock(world_state.mutex);


		page_out += "<form action=\"/admin_set_min_next_nonce_post\" method=\"post\">";
		page_out += "<input type=\"number\" name=\"min_next_nonce\" value=\"" + toString(world_state.eth_info.min_next_nonce) + "\">";
		page_out += "<input type=\"submit\" value=\"Set min next nonce\" onclick=\"return confirm('Are you sure you want set the min next nonce?');\" >";
		page_out += "</form>";


		page_out += "<h2>Substrata Ethereum Transactions</h2>\n";

		for(auto it = world_state.sub_eth_transactions.begin(); it != world_state.sub_eth_transactions.end(); ++it)
		{
			const SubEthTransaction* trans = it->second.ptr();

			// Look up user who initiated the transaction
			std::string username;
			auto user_res = world_state.user_id_to_users.find(trans->initiating_user_id);
			if(user_res == world_state.user_id_to_users.end())
				username = "[No user found]";
			else
				username = user_res->second->name;

			page_out += "<h3><a href=\"/admin_sub_eth_transaction/" + toString(trans->id) + "\">Transaction " + toString(trans->id) + "</a></h3>";
			page_out += "<p>\n";
			page_out += 
				"initiating user: " + web::Escaping::HTMLEscape(username) + "<br/>" +
				"user_eth_address: <a href=\"https://etherscan.io/address/" + web::Escaping::HTMLEscape(trans->user_eth_address) + "\">" + web::Escaping::HTMLEscape(trans->user_eth_address) + "</a><br/>" +
				"parcel: <a href=\"/parcel/" + trans->parcel_id.toString() + "\">" + trans->parcel_id.toString() + "</a>, " + "<br/>" +
				"created_time: " + trans->created_time.RFC822FormatedString() + "(" + trans->created_time.timeAgoDescription() + ")<br/>" +
				"state: " + web::Escaping::HTMLEscape(SubEthTransaction::statestring(trans->state)) + "<br/>";
			if(trans->state != SubEthTransaction::State_New)
			{
				page_out += "submitted_time: " + trans->submitted_time.RFC822FormatedString() + "(" + trans->submitted_time.timeAgoDescription() + ")<br/>";
				page_out += "txn hash: <a href=\"https://etherscan.io/tx/0x" + trans->transaction_hash.toHexString() + "\">" + web::Escaping::HTMLEscape(trans->transaction_hash.toHexString()) + "</a><br/>";
				page_out += "error msg: " + web::Escaping::HTMLEscape(trans->submission_error_message) + "<br/>";
			}

			page_out +=
				"nonce: " + toString(trans->nonce) + "<br/>";

			page_out += "</p>    \n";

			page_out += "<br/>";
		}
	} // End Lock scope

	web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, page_out);
}


void renderAdminSubEthTransactionPage(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	// Parse order id from request path
	Parser parser(request.path);
	if(!parser.parseString("/admin_sub_eth_transaction/"))
		throw glare::Exception("Failed to parse /admin_sub_eth_transactions/");

	uint32 transaction_id;
	if(!parser.parseUnsignedInt(transaction_id))
		throw glare::Exception("Failed to parse transaction_id");


	std::string page_out = sharedAdminHeader(world_state, request);

	{ // Lock scope
		Lock lock(world_state.mutex);

		page_out += "<h2>Eth transaction " + toString(transaction_id) + "</h2>\n";

		auto res = world_state.sub_eth_transactions.find(transaction_id);
		if(res == world_state.sub_eth_transactions.end())
		{
			page_out += "No transaction with that id found.";
		}
		else
		{
			const SubEthTransaction* trans = res->second.ptr();

			// Look up user who initiated the transaction
			std::string username;
			auto user_res = world_state.user_id_to_users.find(trans->initiating_user_id);
			if(user_res == world_state.user_id_to_users.end())
				username = "[No user found]";
			else
				username = user_res->second->name;

			page_out += "<h3>Transaction " + toString(trans->id) + "</h3>";
			page_out += "<p>\n";
			page_out += 
				"initiating user: " + web::Escaping::HTMLEscape(username) + "<br/>" +
				"user_eth_address: <a href=\"https://etherscan.io/address/" + web::Escaping::HTMLEscape(trans->user_eth_address) + "\">" + web::Escaping::HTMLEscape(trans->user_eth_address) + "</a><br/>" +
				"parcel: <a href=\"/parcel/" + trans->parcel_id.toString() + "\">" + trans->parcel_id.toString() + "</a>, " + "<br/>" +
				"created_time: " + trans->created_time.RFC822FormatedString() + "(" + trans->created_time.timeAgoDescription() + ")<br/>" +
				"state: " + web::Escaping::HTMLEscape(SubEthTransaction::statestring(trans->state)) + "<br/>";
			if(trans->state != SubEthTransaction::State_New)
			{
				page_out += "submitted_time: " + trans->submitted_time.RFC822FormatedString() + "(" + trans->created_time.timeAgoDescription() + ")<br/>";
				page_out += "txn hash: <a href=\"https://etherscan.io/tx/0x" + trans->transaction_hash.toHexString() + "\">" + web::Escaping::HTMLEscape(trans->transaction_hash.toHexString()) + "</a><br/>";
				page_out += "error msg: " + web::Escaping::HTMLEscape(trans->submission_error_message) + "<br/>";
			}

			page_out +=
				"nonce: " + toString(trans->nonce) + "<br/>";

			page_out += "</p>    \n";

			if(trans->state == SubEthTransaction::State_New)
			{
				page_out += "<form action=\"/admin_delete_transaction_post\" method=\"post\">";
				page_out += "<input type=\"hidden\" name=\"transaction_id\" value=\"" + toString(trans->id) + "\">";
				page_out += "<input type=\"submit\" value=\"Delete transaction\" onclick=\"return confirm('Are you sure you want to delete the transaction?');\" >";
				page_out += "</form>";
			}

			if(trans->state != SubEthTransaction::State_New)
			{
				page_out += "<form action=\"/admin_set_transaction_state_to_new_post\" method=\"post\">";
				page_out += "<input type=\"hidden\" name=\"transaction_id\" value=\"" + toString(trans->id) + "\">";
				page_out += "<input type=\"submit\" value=\"Set transaction state to new\" onclick=\"return confirm('Are you sure you want to set the transaction state to new?');\" >";
				page_out += "</form>";
			}

			if(trans->state != SubEthTransaction::State_Completed)
			{
				page_out += "<form action=\"/admin_set_transaction_state_to_completed_post\" method=\"post\">";
				page_out += "<input type=\"hidden\" name=\"transaction_id\" value=\"" + toString(trans->id) + "\">";
				page_out += "<input type=\"submit\" value=\"Set transaction state to completed\" onclick=\"return confirm('Are you sure you want to set the transaction state to completed?');\" >";
				page_out += "</form>";
			}

			page_out += "<br/>";

			page_out += "<form action=\"/admin_set_transaction_state_hash\" method=\"post\">";
			page_out += "<input type=\"hidden\" name=\"transaction_id\" value=\"" + toString(trans->id) + "\">";
			page_out += "<input type=\"text\" name=\"hash\" value=\"" + trans->transaction_hash.toHexString() + "\">";
			page_out += "<input type=\"submit\" value=\"Set hash\" onclick=\"return confirm('Are you sure you want to update the transaction hash?');\" >";
			page_out += "</form>";

			page_out += "<br/>";

			page_out += "<form action=\"/admin_set_transaction_nonce\" method=\"post\">";
			page_out += "<input type=\"hidden\" name=\"transaction_id\" value=\"" + toString(trans->id) + "\">";
			page_out += "<input type=\"number\" name=\"nonce\" value=\"" + toString(trans->nonce) + "\">";
			page_out += "<input type=\"submit\" value=\"Set nonce\" onclick=\"return confirm('Are you sure you want to update the transaction nonce?');\" >";
			page_out += "</form>";

			page_out += "<br/>";
		}
	} // End Lock scope

	web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, page_out);
}


void renderMapPage(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	std::string page_out = sharedAdminHeader(world_state, request);

	page_out += "<form action=\"/admin_regen_map_tiles_post\" method=\"post\">";
	page_out += "<input type=\"submit\" value=\"Regen map tiles (mark as not done)\">";
	page_out += "</form>";

	page_out += "<form action=\"/admin_recreate_map_tiles_post\" method=\"post\">";
	page_out += "<input type=\"submit\" value=\"Recreate map tiles\">";
	page_out += "</form>";

	{ // Lock scope
		Lock lock(world_state.mutex);

		page_out += "<h2>Map Info</h2>\n";

		for(auto it = world_state.map_tile_info.info.begin(); it != world_state.map_tile_info.info.end(); ++it)
		{
			Vec3<int> v = it->first;
			const TileInfo& info = it->second;

			page_out += "Tile Coords: " + v.toString();
			if(info.cur_tile_screenshot.nonNull())
				page_out += std::string("  ID: ") + toString(info.cur_tile_screenshot->id) + ", state: " + ((info.cur_tile_screenshot->state == Screenshot::ScreenshotState_notdone) ? "Not done" : "Done");

			page_out += "<br/>";
		}
	} // End Lock scope

	web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, page_out);
}


void renderAdminOrderPage(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	// Parse order id from request path
	Parser parser(request.path);
	if(!parser.parseString("/admin_order/"))
		throw glare::Exception("Failed to parse /admin_order/");

	uint32 order_id;
	if(!parser.parseUnsignedInt(order_id))
		throw glare::Exception("Failed to parse order id");


	std::string page_out = sharedAdminHeader(world_state, request);

	{ // Lock scope
		Lock lock(world_state.mutex);

		page_out += "<h2>Order " + toString(order_id) + "</h2>\n";

		auto res = world_state.orders.find(order_id);
		if(res == world_state.orders.end())
		{
			page_out += "No order with that id found.";
		}
		else
		{
			const Order* order = res->second.ptr();

			// Look up user who made the order
			std::string orderer_username;
			auto user_res = world_state.user_id_to_users.find(order->user_id);
			if(user_res == world_state.user_id_to_users.end())
				orderer_username = "[No user found]";
			else
				orderer_username = user_res->second->name;


			page_out += "<p>\n";
			page_out += "<a href=\"/admin_order/" + toString(order->id) + "\">Order " + toString(order->id) + "</a>, " +
				"orderer: " + web::Escaping::HTMLEscape(orderer_username) + "<br/>" +
				"parcel: <a href=\"/parcel/" + order->parcel_id.toString() + "\">" + order->parcel_id.toString() + "</a>, " + "<br/>" +
				"created_time: " + order->created_time.RFC822FormatedString() + "(" + order->created_time.timeAgoDescription() + ")<br/>" +
				"payer_email: " + web::Escaping::HTMLEscape(order->payer_email) + "<br/>" +
				"gross_payment: " + ::toString(order->gross_payment) + "<br/>" +
				"currency: " + web::Escaping::HTMLEscape(order->currency) + "<br/>" +
				"paypal/coinbase data: " + web::Escaping::HTMLEscape(order->paypal_data) + "</br>" +
				"coinbase charge code: " + order->coinbase_charge_code + "</br>" +
				"coinbase charge status: " + order->coinbase_status + "</br>" +
				"confirmed: " + boolToString(order->confirmed);

			page_out += "</p>    \n";
		}
	} // End Lock scope

	web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, page_out);
}


void renderAdminNewsPostsPage(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	std::string page_out = sharedAdminHeader(world_state, request);

	{ // Lock scope
		Lock lock(world_state.mutex);

		page_out += "<h2>News Posts</h2>\n";

		//-----------------------
		page_out += "<hr/>";
		page_out += "<form action=\"/admin_new_news_post\" method=\"post\">";
		page_out += "<input type=\"submit\" value=\"New news post\">";
		page_out += "</form>";
		page_out += "<hr/>";
		//-----------------------

		for(auto it = world_state.news_posts.begin(); it != world_state.news_posts.end(); ++it)
		{
			const NewsPost* news_post = it->second.ptr();

			// Look up owner
			std::string creator_username;
			auto user_res = world_state.user_id_to_users.find(news_post->creator_id);
			if(user_res == world_state.user_id_to_users.end())
				creator_username = "[No user found]";
			else
				creator_username = user_res->second->name;

			page_out += "<p>\n";
			page_out += "<a href=\"/news_post/" + toString(news_post->id) + "\">News Post " + toString(news_post->id) + "</a><br/>" +
				"creator: " + web::Escaping::HTMLEscape(creator_username) + "<br/>" +
				"content: " + web::Escaping::HTMLEscape(news_post->content) + "<br/>" +
				"created " + news_post->created_time.timeAgoDescription() + "<br/>" +
				"last modified " + news_post->last_modified_time.timeAgoDescription() + "<br/>" + 
				"State: " + NewsPost::stateString(news_post->state) + "<br/>";

			page_out += "</p>\n";
			page_out += "<br/>  \n";
		}
	} // End Lock scope

	web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, page_out);
}


void renderAdminLODChunksPage(ServerAllWorldsState& all_worlds_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(all_worlds_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	std::string page_out = sharedAdminHeader(all_worlds_state, request);

	{ // Lock scope
		WorldStateLock lock(all_worlds_state.mutex);

		page_out += "<h2>LOD Chunks</h2>\n";

		//-----------------------
		page_out += "<hr/>";
		page_out += "<form action=\"/admin_rebuild_world_lod_chunks\" method=\"post\">";
		page_out += "world name: (Enter 'ALL' to rebuild chunks in all worlds) <input type=\"text\" name=\"world_name\"><br>";
		page_out += "<input type=\"submit\" value=\"Rebuild world LOD chunks\">";
		page_out += "</form>";
		page_out += "<hr/>";
		//-----------------------

		for(auto it = all_worlds_state.world_states.begin(); it != all_worlds_state.world_states.end(); ++it)
		{
			ServerWorldState* world_state = it->second.ptr();

			ServerWorldState::LODChunkMapType& lod_chunks = world_state->getLODChunks(lock);

			if(!lod_chunks.empty())
			{
				page_out += "<h3>World: '" + web::Escaping::HTMLEscape(it->first) + "'</h3>";

				for(auto lod_it = lod_chunks.begin(); lod_it != lod_chunks.end(); ++lod_it)
				{
					const LODChunk* chunk = lod_it->second.ptr();

					page_out += "<div>Coords: " + chunk->coords.toString() + ", <br/> mesh_url: " + web::Escaping::HTMLEscape(toStdString(chunk->getMeshURL())) + ", <br/> combined_array_texture_url: " + web::Escaping::HTMLEscape(toStdString(chunk->combined_array_texture_url)) + 
						"<br/> compressed_mat_info: " + toString(chunk->compressed_mat_info.size()) + " B, <br/> needs_rebuild: " + boolToString(chunk->needs_rebuild) + "</div><br/>";
				}
			}
		}
	} // End Lock scope

	web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, page_out);
}


void renderAdminWorldsPage(ServerAllWorldsState& all_worlds_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(all_worlds_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	std::string page_out = sharedAdminHeader(all_worlds_state, request);

	{ // Lock scope
		WorldStateLock lock(all_worlds_state.mutex);

		page_out += "<h2>Worlds</h2>\n";

		for(auto it = all_worlds_state.world_states.begin(); it != all_worlds_state.world_states.end(); ++it)
		{
			ServerWorldState* world_state = it->second.ptr();

			page_out += "<div><a href=\"/world/" + URLUtils::URLEscapeWorldName(world_state->details.name) + "\">" + web::Escaping::HTMLEscape(world_state->details.name) + "</a>";
			page_out += " (<a href=\"/admin_world_stats?world=" + web::Escaping::URLEscape(world_state->details.name) + "\">stats</a>)";
			page_out += " &nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp; Created: " + world_state->details.created_time.dayAndTimeStringUTC();
			if(!world_state->details.description.empty())
				page_out += " &nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;  description: <i>" + web::Escaping::HTMLEscape(world_state->details.description.substr(0, 200)) + "</i>";
			page_out += "</div>\n";
		}
	} // End Lock scope

	web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, page_out);
}


// Returns false if the resource for the URL is not present on disk.
static bool getResourceFileInfo(ResourceManager& resource_manager, const std::string& URL, std::string& local_path_out, uint64& file_size_B_out)
{
	ResourceRef resource = resource_manager.getExistingResourceForURL(toURLString(URL));
	if(resource.isNull() || !resource->isPresent())
		return false;

	local_path_out = resource_manager.getLocalAbsPathForResource(*resource);
	try
	{
		file_size_B_out = FileUtils::getFileSize(local_path_out);
		return true;
	}
	catch(glare::Exception&)
	{
		return false;
	}
}


struct WorldStatsFileTotals
{
	WorldStatsFileTotals() : num_files(0), num_missing(0), total_size_B(0) {}

	// Returns true if the resource file is present, in which case local_path_out is set to its path.
	bool addFile(ResourceManager& resource_manager, const std::string& URL, std::string& local_path_out)
	{
		uint64 size_B;
		if(getResourceFileInfo(resource_manager, URL, local_path_out, size_B))
		{
			num_files++;
			total_size_B += size_B;
			return true;
		}
		else
		{
			num_missing++;
			return false;
		}
	}

	void addFile(ResourceManager& resource_manager, const std::string& URL)
	{
		std::string local_path;
		addFile(resource_manager, URL, local_path);
	}

	std::string toHTML() const
	{
		return toString(num_files) + " files, " + getNiceByteSize(total_size_B) + (num_missing > 0 ? (" (" + toString(num_missing) + " not present on server)") : std::string());
	}

	size_t num_files;
	size_t num_missing;
	uint64 total_size_B;
};


struct WorldStatsModelInfo
{
	std::string URL;
	size_t num_obs_using;
	size_t num_tris;
};


void renderAdminWorldStatsPage(ServerAllWorldsState& all_worlds_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(all_worlds_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	const std::string world_name = request.getURLParam("world").str(); // Empty string = root world.

	Timer timer;

	std::map<WorldObject::ObjectType, size_t> num_obs_per_type;
	size_t num_obs = 0;
	size_t num_ephemeral_obs = 0;
	size_t num_materials = 0;
	size_t num_texture_refs = 0;
	uint64 compressed_voxels_size_B = 0;
	std::map<std::string, size_t> model_url_num_obs; // Number of objects using each model URL.
	std::set<std::string> texture_urls;
	std::set<std::string> lightmap_urls;
	std::set<std::string> audio_urls;
	bool world_found = false;

	{ // Lock scope
		WorldStateLock lock(all_worlds_state.mutex);

		auto world_res = all_worlds_state.world_states.find(world_name);
		if(world_res != all_worlds_state.world_states.end())
		{
			world_found = true;
			ServerWorldState* world_state = world_res->second.ptr();

			ServerWorldState::ObjectMapType& objects = world_state->getObjects(lock);
			for(auto it = objects.valuesBegin(); it != objects.valuesEnd(); ++it)
			{
				const WorldObject* ob = it.getValue().ptr();

				if(ob->isEphemeralScriptCreated())
				{
					num_ephemeral_obs++;
					continue;
				}

				num_obs++;
				num_obs_per_type[ob->object_type]++;

				if(!ob->model_url.empty())
					model_url_num_obs[toStdString(ob->model_url)]++;

				if(!ob->lightmap_url.empty())
					lightmap_urls.insert(toStdString(ob->lightmap_url));

				if(!ob->audio_source_url.empty())
					audio_urls.insert(toStdString(ob->audio_source_url));

				if(ob->getCompressedVoxels().nonNull())
					compressed_voxels_size_B += ob->getCompressedVoxels()->size();

				for(size_t i=0; i<ob->materials.size(); ++i)
				{
					const WorldMaterial* mat = ob->materials[i].ptr();
					if(!mat)
						continue;
					num_materials++;

					const URLString* mat_tex_urls[] = { &mat->colour_texture_url, &mat->emission_texture_url, &mat->normal_map_url, &mat->roughness.texture_url, &mat->metallic_fraction.texture_url, &mat->opacity.texture_url };
					for(size_t z=0; z<staticArrayNumElems(mat_tex_urls); ++z)
						if(!mat_tex_urls[z]->empty())
						{
							num_texture_refs++;
							texture_urls.insert(toStdString(*mat_tex_urls[z]));
						}
				}
			}
		}
	} // End Lock scope

	const double lock_held_time = timer.elapsed();

	std::string page_out = sharedAdminHeader(all_worlds_state, request);
	page_out += "<h2>World stats: " + (world_name.empty() ? std::string("root world") : ("'" + web::Escaping::HTMLEscape(world_name) + "'")) + "</h2>\n";

	if(!world_found)
	{
		page_out += "<p>No such world.</p>";
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, page_out);
		return;
	}

	// Read file sizes and mesh headers, without holding the world state lock.
	ResourceManager& resource_manager = *all_worlds_state.resource_manager;

	WorldStatsFileTotals mesh_totals, other_model_totals, texture_totals, lightmap_totals, audio_totals;
	uint64 uncompressed_mesh_data_B = 0;
	size_t unique_tris = 0;
	size_t instanced_tris = 0;
	size_t num_mesh_read_failures = 0;
	std::vector<WorldStatsModelInfo> model_infos;
	model_infos.reserve(model_url_num_obs.size());

	for(auto it = model_url_num_obs.begin(); it != model_url_num_obs.end(); ++it)
	{
		const std::string& URL = it->first;
		if(::hasExtension(URL, "bmesh"))
		{
			std::string local_path;
			if(mesh_totals.addFile(resource_manager, URL, local_path))
			{
				try
				{
					const BatchedMesh::HeaderInfo info = BatchedMesh::readHeaderFromFile(local_path);
					const size_t num_tris = info.num_indices / 3;
					unique_tris += num_tris;
					instanced_tris += num_tris * it->second;
					uncompressed_mesh_data_B += info.index_data_size_B + info.vertex_data_size_B;

					WorldStatsModelInfo model_info;
					model_info.URL = URL;
					model_info.num_obs_using = it->second;
					model_info.num_tris = num_tris;
					model_infos.push_back(model_info);
				}
				catch(glare::Exception&)
				{
					num_mesh_read_failures++;
				}
			}
		}
		else
			other_model_totals.addFile(resource_manager, URL); // e.g. Gaussian splat .sog files
	}

	for(auto it = texture_urls.begin(); it != texture_urls.end(); ++it)
		texture_totals.addFile(resource_manager, *it);
	for(auto it = lightmap_urls.begin(); it != lightmap_urls.end(); ++it)
		lightmap_totals.addFile(resource_manager, *it);
	for(auto it = audio_urls.begin(); it != audio_urls.end(); ++it)
		audio_totals.addFile(resource_manager, *it);

	page_out += "<h3>Objects</h3>\n";
	page_out += "<p>" + toString(num_obs) + " objects" + (num_ephemeral_obs > 0 ? (" (plus " + toString(num_ephemeral_obs) + " ephemeral script-created objects, not counted below)") : std::string()) + "</p>\n";
	page_out += "<ul>\n";
	for(auto it = num_obs_per_type.begin(); it != num_obs_per_type.end(); ++it)
		page_out += "<li>" + web::Escaping::HTMLEscape(WorldObject::objectTypeString(it->first)) + ": " + toString(it->second) + "</li>\n";
	page_out += "</ul>\n";
	page_out += "<p>Materials: " + toString(num_materials) + ", texture references: " + toString(num_texture_refs) + "</p>\n";
	page_out += "<p>Compressed voxel data: " + getNiceByteSize(compressed_voxels_size_B) + "</p>\n";

	page_out += "<h3>Meshes (original, unoptimised)</h3>\n";
	page_out += "<p>Unique meshes: " + mesh_totals.toHTML() + "</p>\n";
	page_out += "<p>Uncompressed mesh data (index + vertex): " + getNiceByteSize(uncompressed_mesh_data_B) + "</p>\n";
	page_out += "<p>Triangles in unique meshes: " + uInt64ToStringCommaSeparated(unique_tris) + "</p>\n";
	page_out += "<p>Triangles summed over all objects (instanced): " + uInt64ToStringCommaSeparated(instanced_tris) + "</p>\n";
	if(num_mesh_read_failures > 0)
		page_out += "<p>Meshes that failed to read: " + toString(num_mesh_read_failures) + "</p>\n";
	page_out += "<p>Other models (e.g. splats): " + other_model_totals.toHTML() + "</p>\n";

	page_out += "<h3>Other resources</h3>\n";
	page_out += "<p>Unique textures (as uploaded, base level): " + texture_totals.toHTML() + "</p>\n";
	page_out += "<p>Unique lightmaps (base level): " + lightmap_totals.toHTML() + "</p>\n";
	page_out += "<p>Unique audio: " + audio_totals.toHTML() + "</p>\n";

	// List the models with the most triangles summed over the objects using them.
	std::sort(model_infos.begin(), model_infos.end(), [](const WorldStatsModelInfo& a, const WorldStatsModelInfo& b) { return a.num_tris * a.num_obs_using > b.num_tris * b.num_obs_using; });

	page_out += "<h3>Models with most instanced triangles</h3>\n";
	page_out += "<table><tr><th>model URL</th><th>triangles</th><th>objects using</th><th>instanced triangles</th></tr>\n";
	for(size_t i=0; i<myMin<size_t>(model_infos.size(), 30); ++i)
	{
		const WorldStatsModelInfo& info = model_infos[i];
		page_out += "<tr><td>" + web::Escaping::HTMLEscape(info.URL) + "</td><td>" + toString(info.num_tris) + "</td><td>" + toString(info.num_obs_using) + "</td><td>" + toString(info.num_tris * info.num_obs_using) + "</td></tr>\n";
	}
	page_out += "</table>\n";

	page_out += "<p>Computed in " + doubleToStringNSigFigs(timer.elapsed(), 3) + " s (world lock held for " + doubleToStringNSigFigs(lock_held_time, 3) + " s)</p>\n";

	web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, page_out);
}


void renderAdminGearPage(ServerAllWorldsState& all_worlds_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(all_worlds_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	std::string page_out = sharedAdminHeader(all_worlds_state, request);

	{ // Lock scope
		WorldStateLock lock(all_worlds_state.mutex);

		page_out += "<h2>Gear Items</h2>\n";

		//-----------------------
		page_out += "<hr/>";
		page_out += "<form action=\"/admin_regenerate_multiple_gear_screenshots\" method=\"post\">";
		page_out += "start gear item id: <input type=\"number\" name=\"start_gear_id\" value=\"" + toString(0) + "\"><br/>";
		page_out += "end gear item id: <input type=\"number\" name=\"end_gear_id\" value=\"" + toString(10) + "\"><br/>";
		page_out += "<input type=\"submit\" value=\"Regenerate/recreate gear item screenshots\" onclick=\"return confirm('Are you sure you want to recreate gear item screenshots?');\" >";
		page_out += "</form>";
		page_out += "<hr/>";
		//-----------------------

		for(auto it = all_worlds_state.gear_items.begin(); it != all_worlds_state.gear_items.end(); ++it)
		{
			const GearItem* item = it->second.ptr();

			// Lookup creator
			
			std::string creator_name;
			{
				auto creator_res = all_worlds_state.user_id_to_users.find(item->creator_id);
				if(creator_res != all_worlds_state.user_id_to_users.end())
					creator_name = creator_res->second->name;
				else
					creator_name = "[unknown]";
			}

			std::string owner_name;
			{
				auto owner_res = all_worlds_state.user_id_to_users.find(item->owner_id);
				if(owner_res != all_worlds_state.user_id_to_users.end())
					owner_name = owner_res->second->name;
				else
					owner_name = "[no owner]";
			}

			//page_out += "<div><a href=\"/world/" + WorldHandlers::URLEscapeWorldName(world_state->details.name) + "\">" + web::Escaping::HTMLEscape(world_state->details.name) + "</a>";
			page_out += "<div>";
			page_out += "<div>Item " + item->id.toString() + "</div>";
			page_out += "<div>Name: " + web::Escaping::HTMLEscape(item->name) + "</div>";
			page_out += "<div>Creator: " + web::Escaping::HTMLEscape(creator_name) + "</div>";
			page_out += "<div>Owner: " + web::Escaping::HTMLEscape(owner_name) + "</div>";
			page_out += "<div>Description: " + web::Escaping::HTMLEscape(item->description) + "</div>";
			page_out += "<div>model_url: " + web::Escaping::HTMLEscape(toString(item->model_url)) + "</div>";
			page_out += "<div>Created: " + item->created_time.dayAndTimeStringUTC() + "</div>";
			page_out += "<div>preview image screenshot id: " + toString(item->preview_image_screenshot_id) + "</div>";
			page_out += "<div>preview_image_URL: <a href=\"/resource/" + web::Escaping::HTMLEscape(toString(item->preview_image_URL)) + "\">" + web::Escaping::HTMLEscape(toString(item->preview_image_URL)) + "</a></div>";
			page_out += "</div>";
			page_out += "<br/><br/>";
		}
	} // End Lock scope

	web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, page_out);
}


void renderCreateParcelAuction(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	// Parse parcel id from request path
	Parser parser(request.path);
	if(!parser.parseString("/admin_create_parcel_auction/"))
		throw glare::Exception("Failed to parse /admin_create_parcel_auction/");

	uint32 id;
	if(!parser.parseUnsignedInt(id))
		throw glare::Exception("Failed to parse parcel id");
	const ParcelID parcel_id(id);


	std::string page_out = WebServerResponseUtils::standardHTMLHeader(*world_state.web_data_store, request, "Sign Up");

	page_out += "<body>";
	page_out += "</head><h1>Create Parcel Auction</h1><body>";

	page_out += "<form action=\"/admin_create_parcel_auction_post\" method=\"post\">";
	page_out += "parcel id: <input type=\"number\" name=\"parcel_id\" value=\"" + parcel_id.toString() + "\"><br>";
	page_out += "auction start time: <input type=\"number\" name=\"auction_start_time\"   value=\"0\"> hours from now<br>";
	page_out += "auction end time:   <input type=\"number\" name=\"auction_end_time\"     value=\"72\"> hours from now<br>";
	page_out += "auction start price: <input type=\"number\" step=\"0.01\" name=\"auction_start_price\" value=\"1000\"> EUR<br/>";
	page_out += "auction end price: <input type=\"number\" step=\"0.01\" name=\"auction_end_price\"     value=\"50\"> EUR<br/>";
	page_out += "<input type=\"submit\" value=\"Create auction\">";
	page_out += "</form>";

	web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, page_out);
}


void createParcelAuctionPost(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	try
	{
		// Try and log in user
		const uint64 parcel_id              = stringToUInt64(request.getPostField("parcel_id").str());
		const double auction_start_time_hrs = stringToDouble(request.getPostField("auction_start_time").str());
		const double auction_end_time_hrs   = stringToDouble(request.getPostField("auction_end_time").str());
		const double auction_start_price    = stringToDouble(request.getPostField("auction_start_price").str());
		const double auction_end_price      = stringToDouble(request.getPostField("auction_end_price").str());

		{ // Lock scope

			WorldStateLock lock(world_state.mutex);

			// Lookup parcel
			const auto res = world_state.getRootWorldState()->parcels.find(ParcelID((uint32)parcel_id));
			if(res != world_state.getRootWorldState()->parcels.end())
			{
				// Found user for username
				Parcel* parcel = res.getValue().ptr();

				ParcelAuctionRef auction = new ParcelAuction();
				auction->id = (uint32)world_state.parcel_auctions.size() + 1;
				auction->parcel_id = parcel->id;
				auction->auction_state = ParcelAuction::AuctionState_ForSale;
				auction->auction_start_time  = TimeStamp((uint64)(TimeStamp::currentTime().time + auction_start_time_hrs * 3600));
				auction->auction_end_time    = TimeStamp((uint64)(TimeStamp::currentTime().time + auction_end_time_hrs   * 3600));
				auction->auction_start_price = auction_start_price;
				auction->auction_end_price   = auction_end_price;

				world_state.parcel_auctions[auction->id] = auction;


				if(parcel->screenshot_ids.size() < 2)
					throw glare::Exception("Parcel does not have at least 2 screenshots already");

				auction->screenshot_ids = parcel->screenshot_ids;

				// Make new screenshot (request) for parcel auction

				/*
				uint64 next_shot_id = world_state.getNextScreenshotUID();

				// Close-in screenshot
				{
					ScreenshotRef shot = new Screenshot();
					shot->id = next_shot_id++;
					parcel->getScreenShotPosAndAngles(shot->cam_pos, shot->cam_angles);
					shot->width_px = 650;
					shot->highlight_parcel_id = (int)parcel_id;
					shot->created_time = TimeStamp::currentTime();
					shot->state = Screenshot::ScreenshotState_notdone;
					
					world_state.addScreenshotAsDBDirty(shot);
					world_state.screenshots[shot->id] = shot;

					auction->screenshot_ids.push_back(shot->id);
				}
				// Zoomed-out screenshot
				{
					ScreenshotRef shot = new Screenshot();
					shot->id = next_shot_id++;
					parcel->getFarScreenShotPosAndAngles(shot->cam_pos, shot->cam_angles);
					shot->width_px = 650;
					shot->highlight_parcel_id = (int)parcel_id;
					shot->created_time = TimeStamp::currentTime();
					shot->state = Screenshot::ScreenshotState_notdone;
					
					world_state.addScreenshotAsDBDirty(shot);
					world_state.screenshots[shot->id] = shot;

					auction->screenshot_ids.push_back(shot->id);
				}

				if(!request.fuzzing)
					conPrint("Created screenshots for auction");
				*/
				
				parcel->parcel_auction_ids.push_back(auction->id);

				world_state.addParcelAuctionAsDBDirty(auction);
				world_state.getRootWorldState()->addParcelAsDBDirty(parcel, lock);

				web::ResponseUtils::writeRedirectTo(reply_info, "/parcel_auction/" + toString(auction->id));
			}
		} // End lock scope

	}
	catch(glare::Exception& e)
	{
		if(!request.fuzzing)
			conPrint("createParcelAuctionPost error: " + e.what());
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Error: " + e.what());
	}
}


void renderSetParcelOwnerPage(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	// Parse parcel id from request path
	Parser parser(request.path);
	if(!parser.parseString("/admin_set_parcel_owner/"))
		throw glare::Exception("Failed to parse /admin_set_parcel_owner/");

	uint32 id;
	if(!parser.parseUnsignedInt(id))
		throw glare::Exception("Failed to parse parcel id");
	const ParcelID parcel_id(id);


	std::string page_out = WebServerResponseUtils::standardHTMLHeader(*world_state.web_data_store, request, "Sign Up");

	page_out += "<body>";
	page_out += "</head><h1>Set parcel owner</h1><body>";

	{ // Lock scope

		Lock lock(world_state.mutex);

		// Lookup parcel
		const auto res = world_state.getRootWorldState()->parcels.find(parcel_id);
		if(res != world_state.getRootWorldState()->parcels.end())
		{
			// Found user for username
			Parcel* parcel = res.getValue().ptr();

			// Look up owner
			std::string owner_username;
			auto user_res = world_state.user_id_to_users.find(parcel->owner_id);
			if(user_res == world_state.user_id_to_users.end())
				owner_username = "[No user found]";
			else
				owner_username = user_res->second->name;

			page_out += "<p>Current owner: " + web::Escaping::HTMLEscape(owner_username) + " (user id: " + parcel->owner_id.toString() + ")</p>   \n";

			page_out += "<form action=\"/admin_set_parcel_owner_post\" method=\"post\">";
			page_out += "parcel id: <input type=\"number\" name=\"parcel_id\" value=\"" + parcel_id.toString() + "\"><br>";
			page_out += "new owner id: <input type=\"number\" name=\"new_owner_id\" value=\"" + parcel->owner_id.toString() + "\"><br>";
			page_out += "<input type=\"submit\" value=\"Change owner\">";
			page_out += "</form>";
		}
	} // End lock scope

	web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, page_out);
}


void handleSetParcelOwnerPost(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	try
	{
		const int parcel_id    = request.getPostIntField("parcel_id");
		const int new_owner_id = request.getPostIntField("new_owner_id");

		{ // Lock scope

			WorldStateLock lock(world_state.mutex);

			// Lookup parcel
			const auto res = world_state.getRootWorldState()->parcels.find(ParcelID((uint32)parcel_id));
			if(res != world_state.getRootWorldState()->parcels.end())
			{
				// Found user for username
				Parcel* parcel = res.getValue().ptr();

				parcel->owner_id = UserID(new_owner_id);

				// Set parcel admins and writers to the new user as well.
				parcel->admin_ids  = std::vector<UserID>(1, UserID(new_owner_id));
				parcel->writer_ids = std::vector<UserID>(1, UserID(new_owner_id));
				world_state.getRootWorldState()->addParcelAsDBDirty(parcel, lock);

				world_state.denormaliseData(); // Update denormalised data which includes parcel owner name

				world_state.markAsChanged();

				web::ResponseUtils::writeRedirectTo(reply_info, "/parcel/" + toString(parcel_id));
			}
		} // End lock scope
	}
	catch(glare::Exception& e)
	{
		conPrint("handleSetParcelOwnerPost error: " + e.what());
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Error: " + e.what());
	}
}


void handleMarkParcelAsNFTMintedPost(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	try
	{
		const int parcel_id = request.getPostIntField("parcel_id");

		{ // Lock scope

			Lock lock(world_state.mutex);

			// Lookup parcel
			const auto res = world_state.getRootWorldState()->parcels.find(ParcelID((uint32)parcel_id));
			if(res != world_state.getRootWorldState()->parcels.end())
			{
				Parcel* parcel = res.getValue().ptr();
				parcel->nft_status = Parcel::NFTStatus_MintedNFT;

				world_state.markAsChanged();

				web::ResponseUtils::writeRedirectTo(reply_info, "/parcel/" + toString(parcel_id));
			}
		} // End lock scope
	}
	catch(glare::Exception& e)
	{
		conPrint("handleMarkParcelAsNFTMintedPost error: " + e.what());
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Error: " + e.what());
	}
}


void handleMarkParcelAsNotNFTPost(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	try
	{
		const int parcel_id = request.getPostIntField("parcel_id");

		{ // Lock scope

			WorldStateLock lock(world_state.mutex);

			// Lookup parcel
			const auto res = world_state.getRootWorldState()->parcels.find(ParcelID((uint32)parcel_id));
			if(res != world_state.getRootWorldState()->parcels.end())
			{
				Parcel* parcel = res.getValue().ptr();
				parcel->nft_status = Parcel::NFTStatus_NotNFT;
				world_state.getRootWorldState()->addParcelAsDBDirty(parcel, lock);

				world_state.markAsChanged();

				web::ResponseUtils::writeRedirectTo(reply_info, "/parcel/" + toString(parcel_id));
			}
		} // End lock scope
	}
	catch(glare::Exception& e)
	{
		conPrint("handleMarkParcelAsNotNFTPost error: " + e.what());
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Error: " + e.what());
	}
}


// Creates a new minting transaction for the parcel.
void handleRetryParcelMintPost(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	try
	{
		const int parcel_id = request.getPostIntField("parcel_id");

		{ // Lock scope
			WorldStateLock lock(world_state.mutex);

			User* logged_in_user = LoginHandlers::getLoggedInUser(world_state, request);

			// Lookup parcel
			const auto res = world_state.getRootWorldState()->parcels.find(ParcelID((uint32)parcel_id));
			if(res != world_state.getRootWorldState()->parcels.end())
			{
				Parcel* parcel = res.getValue().ptr();

				// Find the last (greatest id) SubEthTransaction for this parcel.  We will use the assign-to eth address for this (Instead of admin eth address)
				SubEthTransaction* last_trans = NULL;
				for(auto it = world_state.sub_eth_transactions.begin(); it != world_state.sub_eth_transactions.end(); ++it)
				{
					SubEthTransaction* trans = it->second.ptr();
					if(trans->parcel_id == ParcelID((uint32)parcel_id))
						last_trans = trans;
				}

				if(last_trans == NULL)
					throw glare::Exception("no last transaction found.");


				// Make an Eth transaction to mint the parcel
				SubEthTransactionRef transaction = new SubEthTransaction();
				transaction->id = world_state.getNextSubEthTransactionUID();
				transaction->created_time = TimeStamp::currentTime();
				transaction->state = SubEthTransaction::State_New;
				transaction->initiating_user_id = logged_in_user->id;
				transaction->parcel_id = parcel->id;
				transaction->user_eth_address = last_trans->user_eth_address;
				world_state.addSubEthTransactionAsDBDirty(transaction);

				parcel->minting_transaction_id = transaction->id;
				
				world_state.getRootWorldState()->addParcelAsDBDirty(parcel, lock);

				world_state.sub_eth_transactions[transaction->id] = transaction;

				world_state.markAsChanged();

				web::ResponseUtils::writeRedirectTo(reply_info, "/admin_sub_eth_transactions");
			}
		} // End lock scope
	}
	catch(glare::Exception& e)
	{
		conPrint("handleRetryParcelMintPost error: " + e.what());
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Error: " + e.what());
	}
}


void handleSetParcelVertexPost(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	try
	{
		const int parcel_id = request.getPostIntField("parcel_id");
		const int vert_i    = request.getPostIntField("vert_i");
		if(vert_i < 0 || vert_i >= 4)
			throw glare::Exception("invalid vert index");

		const std::string vert_string = stripHeadAndTailWhitespace(request.getPostField("vert_string").str());
		Parser parser(vert_string);
		Vec2d new_vert_pos;
		if(!parser.parseDouble(new_vert_pos.x))
			throw glare::Exception("failed to parse x coord");
		parser.parseWhiteSpace();
		if(!parser.parseDouble(new_vert_pos.y))
			throw glare::Exception("failed to parse y coord");

		{ // Lock scope
			WorldStateLock lock(world_state.mutex);

			// Lookup parcel
			const auto res = world_state.getRootWorldState()->parcels.find(ParcelID((uint32)parcel_id));
			if(res != world_state.getRootWorldState()->parcels.end())
			{
				Parcel* parcel = res.getValue().ptr();

				parcel->verts[vert_i] = new_vert_pos;
				parcel->build();
				
				world_state.getRootWorldState()->addParcelAsDBDirty(parcel, lock);
				world_state.markAsChanged();

				web::ResponseUtils::writeRedirectTo(reply_info, "/parcel/" + toString(parcel_id));
			}
		} // End lock scope
	}
	catch(glare::Exception& e)
	{
		conPrint("handleSetParcelVertexPost error: " + e.what());
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Error: " + e.what());
	}
}


void handleSetParcelZBoundsPost(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	try
	{
		const int parcel_id = request.getPostIntField("parcel_id");
		
		const std::string zbounds_string = stripHeadAndTailWhitespace(request.getPostField("zbounds_string").str());
		Parser parser(zbounds_string);
		Vec2d new_zbounds;
		if(!parser.parseDouble(new_zbounds.x))
			throw glare::Exception("failed to parse x coord");
		parser.parseWhiteSpace();
		if(!parser.parseDouble(new_zbounds.y))
			throw glare::Exception("failed to parse y coord");

		{ // Lock scope
			WorldStateLock lock(world_state.mutex);

			// Lookup parcel
			const auto res = world_state.getRootWorldState()->parcels.find(ParcelID((uint32)parcel_id));
			if(res != world_state.getRootWorldState()->parcels.end())
			{
				Parcel* parcel = res.getValue().ptr();

				parcel->zbounds = new_zbounds;
				parcel->build();
				
				world_state.getRootWorldState()->addParcelAsDBDirty(parcel, lock);
				world_state.markAsChanged();

				web::ResponseUtils::writeRedirectTo(reply_info, "/parcel/" + toString(parcel_id));
			}
		} // End lock scope
	}
	catch(glare::Exception& e)
	{
		conPrint("handleSetParcelZBoundsPost error: " + e.what());
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Error: " + e.what());
	}
}


void handleSetParcelWidthsPost(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	try
	{
		const int parcel_id = request.getPostIntField("parcel_id");
		
		const std::string widths_string = stripHeadAndTailWhitespace(request.getPostField("widths_string").str());
		Parser parser(widths_string);
		Vec2d widths;
		if(!parser.parseDouble(widths.x))
			throw glare::Exception("failed to parse x coord");
		parser.parseWhiteSpace();
		if(!parser.parseDouble(widths.y))
			throw glare::Exception("failed to parse y coord");

		{ // Lock scope
			WorldStateLock lock(world_state.mutex);

			// Lookup parcel
			const auto res = world_state.getRootWorldState()->parcels.find(ParcelID((uint32)parcel_id));
			if(res != world_state.getRootWorldState()->parcels.end())
			{
				Parcel* parcel = res.getValue().ptr();

				parcel->verts[1] = parcel->verts[0] + Vec2d(widths.x, 0);
				parcel->verts[2] = parcel->verts[0] + widths;
				parcel->verts[3] = parcel->verts[0] + Vec2d(0, widths.y);
				parcel->build();

				world_state.getRootWorldState()->addParcelAsDBDirty(parcel, lock);
				world_state.markAsChanged();

				web::ResponseUtils::writeRedirectTo(reply_info, "/parcel/" + toString(parcel_id));
			}
		} // End lock scope
	}
	catch(glare::Exception& e)
	{
		conPrint("handleSetParcelWidthsPost error: " + e.what());
	}
}


// Sets the state of a minting transaction to new.
void handleSetTransactionStateToNewPost(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	try
	{
		const int transaction_id = request.getPostIntField("transaction_id");

		{ // Lock scope
			Lock lock(world_state.mutex);

			// Lookup transaction
			const auto res = world_state.sub_eth_transactions.find(transaction_id);
			if(res != world_state.sub_eth_transactions.end())
			{
				SubEthTransaction* transaction = res->second.ptr();
				transaction->state = SubEthTransaction::State_New;
				
				world_state.addSubEthTransactionAsDBDirty(transaction);

				web::ResponseUtils::writeRedirectTo(reply_info, "/admin_sub_eth_transaction/" + toString(transaction_id));
			}
		} // End lock scope
	}
	catch(glare::Exception& e)
	{
		if(!request.fuzzing)
			conPrint("handleSetTransactionStateToNewPost error: " + e.what());
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Error: " + e.what());
	}
}


// Sets the state of a minting transaction to completed.
void handleSetTransactionStateToCompletedPost(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	try
	{
		const int transaction_id = request.getPostIntField("transaction_id");

		{ // Lock scope
			Lock lock(world_state.mutex);

			// Lookup transaction
			const auto res = world_state.sub_eth_transactions.find(transaction_id);
			if(res != world_state.sub_eth_transactions.end())
			{
				SubEthTransaction* transaction = res->second.ptr();
				transaction->state = SubEthTransaction::State_Completed;
				
				world_state.addSubEthTransactionAsDBDirty(transaction);

				web::ResponseUtils::writeRedirectTo(reply_info, "/admin_sub_eth_transaction/" + toString(transaction_id));
			}
		} // End lock scope
	}
	catch(glare::Exception& e)
	{
		conPrint("handleSetTransactionStateToCompletedPost error: " + e.what());
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Error: " + e.what());
	}
}


void handleSetTransactionHashPost(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	try
	{
		const int transaction_id = request.getPostIntField("transaction_id");
		const web::UnsafeString hash_str = request.getPostField("hash");

		const UInt256 hash = UInt256::parseFromHexString(hash_str.str());

		{ // Lock scope
			Lock lock(world_state.mutex);

			// Lookup transaction
			const auto res = world_state.sub_eth_transactions.find(transaction_id);
			if(res != world_state.sub_eth_transactions.end())
			{
				SubEthTransaction* transaction = res->second.ptr();

				transaction->transaction_hash = hash;
				
				world_state.addSubEthTransactionAsDBDirty(transaction);

				web::ResponseUtils::writeRedirectTo(reply_info, "/admin_sub_eth_transaction/" + toString(transaction_id));
			}
		} // End lock scope
	}
	catch(glare::Exception& e)
	{
		if(!request.fuzzing)
			conPrint("handleSetTransactionHashPost error: " + e.what());
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Error: " + e.what());
	}
}


void handleSetTransactionNoncePost(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	try
	{
		const int transaction_id = request.getPostIntField("transaction_id");
		const int nonce = request.getPostIntField("nonce");

		{ // Lock scope
			Lock lock(world_state.mutex);

			// Lookup transaction
			const auto res = world_state.sub_eth_transactions.find(transaction_id);
			if(res != world_state.sub_eth_transactions.end())
			{
				SubEthTransaction* transaction = res->second.ptr();

				transaction->nonce = (uint64)nonce;
				
				world_state.addSubEthTransactionAsDBDirty(transaction);

				web::ResponseUtils::writeRedirectTo(reply_info, "/admin_sub_eth_transaction/" + toString(transaction_id));
			}
		} // End lock scope
	}
	catch(glare::Exception& e)
	{
		if(!request.fuzzing)
			conPrint("handleSetTransactionNoncePost error: " + e.what());
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Error: " + e.what());
	}
}


// Deletes a transaction
void handleDeleteTransactionPost(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	try
	{
		const int transaction_id = request.getPostIntField("transaction_id");

		{ // Lock scope
			Lock lock(world_state.mutex);

			// Lookup transaction
			auto res = world_state.sub_eth_transactions.find(transaction_id);
			if(res != world_state.sub_eth_transactions.end())
			{
				SubEthTransaction* trans = res->second.ptr();

				world_state.db_dirty_sub_eth_transactions.erase(trans); // Remove from dirty set so it doesn't get written to the DB

				world_state.db_records_to_delete.insert(trans->database_key);

				world_state.sub_eth_transactions.erase(transaction_id);

				world_state.markAsChanged();
			}
		} // End lock scope

		web::ResponseUtils::writeRedirectTo(reply_info, "/admin_sub_eth_transactions");
	}
	catch(glare::Exception& e)
	{
		if(!request.fuzzing)
			conPrint("handleDeleteTransactionPost error: " + e.what());
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Error: " + e.what());
	}
}


void handleCreateParcelPost(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	try
	{
		ParcelID new_id;

		{ // Lock scope

			WorldStateLock lock(world_state.mutex);

			User* user = LoginHandlers::getLoggedInUser(world_state, request);
			runtimeCheck(user);

			// Find max parcel id, also most recently created parcel.
			uint32 max_id = 0;
			ParcelRef most_recent_parcel;
			for(auto it = world_state.getRootWorldState()->parcels.valuesBegin(); it != world_state.getRootWorldState()->parcels.valuesEnd(); ++it)
			{
				const ParcelRef& parcel = it.getValue();
				if(parcel->id.valid() && (!most_recent_parcel || (parcel->id.value() > max_id)))
				{
					max_id = parcel->id.value();
					most_recent_parcel = parcel; // Just approximate most recently-created with parcel with greatest id.
				}
			}

			new_id = ParcelID(max_id + 1);

			Parcel* parcel = new Parcel();
			parcel->id = new_id;
			parcel->owner_id = user->id;
			parcel->created_time = TimeStamp::currentTime();
			//parcel->admin_ids.push_back(UserID(0));

			parcel->verts[0] = Vec2d(-10000, -10000);
			parcel->verts[1] = Vec2d(-10000 + 1, -10000);
			parcel->verts[2] = Vec2d(-10000 + 1, -10000 + 1);
			parcel->verts[3] = Vec2d(-10000, -10000 + 1);
			parcel->zbounds = most_recent_parcel ? most_recent_parcel->zbounds : Vec2d(-1.0, 4.0); // Copy zbounds from most_recent_parcel
			parcel->build();

			world_state.getRootWorldState()->parcels.insert(new_id, parcel);
			world_state.getRootWorldState()->addParcelAsDBDirty(parcel, lock);
			world_state.markAsChanged();

			world_state.setUserWebMessage(user->id, "Parcel created.");
		} // End lock scope

		web::ResponseUtils::writeRedirectTo(reply_info, "/parcel/" + toString(new_id.value()));
	}
	catch(glare::Exception& e)
	{
		if(!request.fuzzing)
			conPrint("handleCreateParcelPost error: " + e.what());
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Error: " + e.what());
	}
}


void handleRegenerateParcelAuctionScreenshots(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	try
	{
		const int parcel_auction_id = request.getPostIntField("parcel_auction_id");

		{ // Lock scope

			Lock lock(world_state.mutex);

			// Lookup parcel auction
			const auto res = world_state.parcel_auctions.find(parcel_auction_id);
			if(res != world_state.parcel_auctions.end())
			{
				ParcelAuction* auction = res->second.ptr();

				// Lookup parcel
				const auto res2 = world_state.getRootWorldState()->parcels.find(auction->parcel_id);
				if(res2 != world_state.getRootWorldState()->parcels.end())
				{
					const Parcel* parcel = res2.getValue().ptr();

					for(size_t z=0; z<auction->screenshot_ids.size(); ++z)
					{
						const uint64 screenshot_id = auction->screenshot_ids[z];

						auto shot_res = world_state.screenshots.find(screenshot_id);
						if(shot_res != world_state.screenshots.end())
						{
							Screenshot* shot = shot_res->second.ptr();

							// Update pos and angles
							if(z == 0) // If this is the first, close-in shot.  NOTE: bit of a hack
							{
								parcel->getScreenShotPosAndAngles(shot->cam_pos, shot->cam_angles);
							}
							else
							{
								parcel->getFarScreenShotPosAndAngles(shot->cam_pos, shot->cam_angles);
							}

							shot->state = Screenshot::ScreenshotState_notdone;
							world_state.addScreenshotAsDBDirty(shot);
						}
					}
				}
			}
		} // End lock scope

		web::ResponseUtils::writeRedirectTo(reply_info, "/parcel_auction/" + toString(parcel_auction_id));
	}
	catch(glare::Exception& e)
	{
		if(!request.fuzzing)
			conPrint("handleRegenerateParcelAuctionScreenshots error: " + e.what());
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Error: " + e.what());
	}
}


// See also ParcelHandlers::handleRegenerateParcelScreenshots()
void handleRegenerateParcelScreenshots(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	try
	{
		const ParcelID parcel_id = ParcelID(request.getPostIntField("parcel_id"));

		{ // Lock scope

			Lock lock(world_state.mutex);

			// Lookup parcel
			const auto res = world_state.getRootWorldState()->parcels.find(parcel_id);
			if(res != world_state.getRootWorldState()->parcels.end())
			{
				Parcel* parcel = res.getValue().ptr();

				for(size_t z=0; z<parcel->screenshot_ids.size(); ++z)
				{
					const uint64 screenshot_id = parcel->screenshot_ids[z];

					auto shot_res = world_state.screenshots.find(screenshot_id);
					if(shot_res != world_state.screenshots.end())
					{
						Screenshot* shot = shot_res->second.ptr();

						// Update pos and angles
						if(z == 0) // If this is the first, close-in shot.  NOTE: bit of a hack
						{
							parcel->getScreenShotPosAndAngles(shot->cam_pos, shot->cam_angles);
						}
						else
						{
							parcel->getFarScreenShotPosAndAngles(shot->cam_pos, shot->cam_angles);
						}

						shot->screenshot_type = Screenshot::ScreenshotType_Default; // There was a bug where some screenshots got mixed up with map tile screenshots, make sure the screenshot is not marked as a map tile.
						shot->width_px = 650;
						shot->highlight_parcel_id = (int)parcel->id.value();

						shot->state = Screenshot::ScreenshotState_notdone;
						world_state.addScreenshotAsDBDirty(shot);
					}
				}
			}
		} // End lock scope

		web::ResponseUtils::writeRedirectTo(reply_info, "/parcel/" + parcel_id.toString());
	}
	catch(glare::Exception& e)
	{
		if(!request.fuzzing)
			conPrint("handleRegenerateParcelScreenshots error: " + e.what());
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Error: " + e.what());
	}
}


void handleRegenerateMultipleParcelScreenshots(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	try
	{
		const int start_parcel_id	= request.getPostIntField("start_parcel_id");
		const int end_parcel_id		= request.getPostIntField("end_parcel_id");

		{ // Lock scope

			WorldStateLock lock(world_state.mutex);

			for(auto it = world_state.getRootWorldState()->parcels.valuesBegin(); it != world_state.getRootWorldState()->parcels.valuesEnd(); ++it)
			{
				Parcel* parcel = it.getValue().ptr();

				if((int)parcel->id.value() >= start_parcel_id && (int)parcel->id.value() <= end_parcel_id)
				{
					if(parcel->screenshot_ids.empty()) // If parcel does not have any screenshots yet:
					{
						uint64 next_shot_id = world_state.getNextScreenshotUID();

						// Create close-in screenshot
						{
							ScreenshotRef shot = new Screenshot();
							shot->id = next_shot_id++;
							parcel->getScreenShotPosAndAngles(shot->cam_pos, shot->cam_angles);
							shot->width_px = 650;
							shot->highlight_parcel_id = (int)parcel->id.value();
							shot->created_time = TimeStamp::currentTime();
							shot->state = Screenshot::ScreenshotState_notdone;

							world_state.screenshots[shot->id] = shot;

							parcel->screenshot_ids.push_back(shot->id);

							world_state.addScreenshotAsDBDirty(shot);
						}
						// Zoomed-out screenshot
						{
							ScreenshotRef shot = new Screenshot();
							shot->id = next_shot_id++;
							parcel->getFarScreenShotPosAndAngles(shot->cam_pos, shot->cam_angles);
							shot->width_px = 650;
							shot->highlight_parcel_id = (int)parcel->id.value();
							shot->created_time = TimeStamp::currentTime();
							shot->state = Screenshot::ScreenshotState_notdone;

							world_state.screenshots[shot->id] = shot;

							parcel->screenshot_ids.push_back(shot->id);

							world_state.addScreenshotAsDBDirty(shot);
						}

						world_state.getRootWorldState()->addParcelAsDBDirty(parcel, lock);
						world_state.markAsChanged();

						conPrint("Created screenshots for parcel " + parcel->id.toString());
					}
					else
					{
						for(size_t z=0; z<parcel->screenshot_ids.size(); ++z)
						{
							const uint64 screenshot_id = parcel->screenshot_ids[z];

							auto shot_res = world_state.screenshots.find(screenshot_id);
							if(shot_res != world_state.screenshots.end())
							{
								Screenshot* shot = shot_res->second.ptr();

								// Update pos and angles
								if(z == 0) // If this is the first, close-in shot.  NOTE: bit of a hack
								{
									parcel->getScreenShotPosAndAngles(shot->cam_pos, shot->cam_angles);
								}
								else
								{
									parcel->getFarScreenShotPosAndAngles(shot->cam_pos, shot->cam_angles);
								}

								shot->screenshot_type = Screenshot::ScreenshotType_Default; // There was a bug where some screenshots got mixed up with map tile screenshots, make sure the screenshot is not marked as a map tile.
								shot->width_px = 650;
								shot->highlight_parcel_id = (int)parcel->id.value();

								shot->state = Screenshot::ScreenshotState_notdone;
								world_state.addScreenshotAsDBDirty(shot);
							}

							conPrint("Regenerated screenshots for parcel " + parcel->id.toString());
						}
					}
				}
			}
		} // End lock scope

		web::ResponseUtils::writeRedirectTo(reply_info, "/admin_parcels");
	}
	catch(glare::Exception& e)
	{
		if(!request.fuzzing)
			conPrint("handleRegenerateMultipleParcelScreenshots error: " + e.what());
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Error: " + e.what());
	}
}


void handleRegenerateMultipleGearScreenshots(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	try
	{
		const int start_gear_id = request.getPostIntField("start_gear_id");
		const int end_gear_id   = request.getPostIntField("end_gear_id");

		{ // Lock scope

			WorldStateLock lock(world_state.mutex);

			for(auto it = world_state.gear_items.begin(); it != world_state.gear_items.end(); ++it)
			{
				const GearItem* gear_item = it->second.ptr();

				if((int)gear_item->id.value() >= start_gear_id && (int)gear_item->id.value() <= end_gear_id)
				{
					const uint64 screenshot_id = gear_item->preview_image_screenshot_id;

					auto shot_res = world_state.screenshots.find(screenshot_id);
					if(shot_res != world_state.screenshots.end())
					{
						Screenshot* shot = shot_res->second.ptr();

						// NOTE: We may process the same screenshot multiple times here, but that is fine and will have no extra effect.
						shot->state = Screenshot::ScreenshotState_notdone;
						world_state.addScreenshotAsDBDirty(shot);
					}

					conPrint("Regenerated screenshot " + toString(screenshot_id) + " (set to not-done) for gear item " + gear_item->id.toString());
				}
			}
		} // End lock scope

		web::ResponseUtils::writeRedirectTo(reply_info, "/admin_gear");
	}
	catch(glare::Exception& e)
	{
		if(!request.fuzzing)
			conPrint("handleRegenerateMultipleGearScreenshots error: " + e.what());
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Error: " + e.what());
	}
}


void handleTerminateParcelAuction(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	try
	{
		const int parcel_auction_id = request.getPostIntField("parcel_auction_id");

		{ // Lock scope

			Lock lock(world_state.mutex);

			// Lookup parcel auction
			const auto res = world_state.parcel_auctions.find(parcel_auction_id);
			if(res != world_state.parcel_auctions.end())
			{
				ParcelAuction* auction = res->second.ptr();

				auction->auction_end_time = TimeStamp::currentTime(); // Just mark the end time as now
				
				world_state.addParcelAuctionAsDBDirty(auction);
			}
		} // End lock scope

		web::ResponseUtils::writeRedirectTo(reply_info, "/parcel_auction/" + toString(parcel_auction_id));
	}
	catch(glare::Exception& e)
	{
		if(!request.fuzzing)
			conPrint("handleTerminateParcelAuction error: " + e.what());
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Error: " + e.what());
	}
}


void handleRegenMapTilesPost(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	try
	{
		{ // Lock scope

			Lock lock(world_state.mutex);

			// Mark all tile sceenshots as not done.
			for(auto it = world_state.map_tile_info.info.begin(); it != world_state.map_tile_info.info.end(); ++it)
			{
				TileInfo& tile_info = it->second;
				if(tile_info.cur_tile_screenshot.nonNull())
				{
					tile_info.cur_tile_screenshot->state = Screenshot::ScreenshotState_notdone;
				}
			}

			world_state.map_tile_info.db_dirty = true;
			world_state.markAsChanged();
			//world_state.setUserWebMessage("Regenerating map tiles.");

		} // End lock scope

		web::ResponseUtils::writeRedirectTo(reply_info, "/admin_map");
	}
	catch(glare::Exception& e)
	{
		if(!request.fuzzing)
			conPrint("handleRegenMapTilesPost error: " + e.what());
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Error: " + e.what());
	}
}


// Instead of marking screenshots as not done, creates new Sceenshot objects.  Used for the database sceenshot ID clash issue.
void handleRecreateMapTilesPost(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	try
	{
		{ // Lock scope

			Lock lock(world_state.mutex);

			uint64 next_shot_id = world_state.getNextScreenshotUID();

			for(auto it = world_state.map_tile_info.info.begin(); it != world_state.map_tile_info.info.end(); ++it)
			{
				const Vec3<int> key = it->first;

				TileInfo& tile_info = it->second;

				tile_info.cur_tile_screenshot = new Screenshot();
				tile_info.cur_tile_screenshot->id = next_shot_id++;
				tile_info.cur_tile_screenshot->created_time = TimeStamp::currentTime();
				tile_info.cur_tile_screenshot->state = Screenshot::ScreenshotState_notdone;
				tile_info.cur_tile_screenshot->screenshot_type = Screenshot::ScreenshotType_MapTile;
				tile_info.cur_tile_screenshot->tile_x = key.x;
				tile_info.cur_tile_screenshot->tile_y = key.y;
				tile_info.cur_tile_screenshot->tile_z = key.z;
			}

			world_state.map_tile_info.db_dirty = true;
			world_state.markAsChanged();
			//world_state.setUserWebMessage("Regenerating map tiles.");

		} // End lock scope

		web::ResponseUtils::writeRedirectTo(reply_info, "/admin_map");
	}
	catch(glare::Exception& e)
	{
		if(!request.fuzzing)
			conPrint("handleRecreateMapTilesPost error: " + e.what());
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Error: " + e.what());
	}
}


void handleSetMinNextNoncePost(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	try
	{
		{ // Lock scope

			Lock lock(world_state.mutex);

			world_state.eth_info.min_next_nonce = request.getPostIntField("min_next_nonce");
			world_state.eth_info.db_dirty = true;
			
			world_state.markAsChanged();

		} // End lock scope

		web::ResponseUtils::writeRedirectTo(reply_info, "/admin_sub_eth_transactions");
	}
	catch(glare::Exception& e)
	{
		if(!request.fuzzing)
			conPrint("handleSetMinNextNoncePost error: " + e.what());
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Error: " + e.what());
	}
}


void handleSetServerAdminMessagePost(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	try
	{
		{ // Lock scope

			Lock lock(world_state.mutex);

			world_state.server_admin_message = request.getPostField("msg").str();
			world_state.server_admin_message_changed = true;

		} // End lock scope

		//world_state.setUserWebMessage("Set server admin message.");

		web::ResponseUtils::writeRedirectTo(reply_info, "/admin");
	}
	catch(glare::Exception& e)
	{
		if(!request.fuzzing)
			conPrint("handleSetServerAdminMessagePost error: " + e.what());
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Error: " + e.what());
	}
}


void handleSetReadOnlyModePost(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	try
	{
		{ // Lock scope

			Lock lock(world_state.mutex);

			world_state.read_only_mode = request.getPostIntField("read_only_mode") != 0;

		} // End lock scope

		//world_state.setUserWebMessage("Set server admin message.");

		web::ResponseUtils::writeRedirectTo(reply_info, "/admin");
	}
	catch(glare::Exception& e)
	{
		if(!request.fuzzing)
			conPrint("handleSetReadOnlyModePost error: " + e.what());
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Error: " + e.what());
	}
}


void handleSetFeatureFlagPost(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	try
	{
		{ // Lock scope

			Lock lock(world_state.mutex);

			const int flag_bit_index = request.getPostIntField("flag_bit_index");
			const int new_value  = request.getPostIntField("new_value");

			if(flag_bit_index >= 0 && flag_bit_index < 64)
			{
				const uint64 bitflag = 1ull << flag_bit_index;
				BitUtils::setOrZeroBit(world_state.feature_flag_info.feature_flags, bitflag, /*should set=*/new_value != 0);
			}

			world_state.feature_flag_info.db_dirty = true;
			world_state.markAsChanged();

		} // End lock scope

		web::ResponseUtils::writeRedirectTo(reply_info, "/admin");
	}
	catch(glare::Exception& e)
	{
		if(!request.fuzzing)
			conPrint("handleSetFeatureFlagPost error: " + e.what());
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Error: " + e.what());
	}
}


void handleForceDynTexUpdatePost(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	try
	{
		{ // Lock scope
			Lock lock(world_state.mutex);
			world_state.force_dyn_tex_update = true;
		} // End lock scope

		web::ResponseUtils::writeRedirectTo(reply_info, "/admin");
	}
	catch(glare::Exception& e)
	{
		if(!request.fuzzing)
			conPrint("handleForceDynTexUpdatePost error: " + e.what());
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Error: " + e.what());
	}
}


void handleSetUserAsWorldGardenerPost(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	try
	{
		const int user_id = request.getPostIntField("user_id");
		const int gardener = request.getPostIntField("gardener");

		{ // Lock scope

			Lock lock(world_state.mutex);

			// Lookup user
			const auto res = world_state.user_id_to_users.find(UserID(user_id));
			if(res != world_state.user_id_to_users.end())
			{
				User* user = res->second.ptr();

				BitUtils::setOrZeroBit(user->flags, User::WORLD_GARDENER_FLAG, gardener != 0);

				world_state.addUserAsDBDirty(user);
			}
		} // End lock scope

		web::ResponseUtils::writeRedirectTo(reply_info, "/admin_user/" + toString(user_id));
	}
	catch(glare::Exception& e)
	{
		if(!request.fuzzing)
			conPrint("handleSetUserAsWorldGardenerPost error: " + e.what());
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Error: " + e.what());
	}
}


void handleSetUserAllowDynTexUpdatePost(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	try
	{
		const int user_id = request.getPostIntField("user_id");
		const int allow = request.getPostIntField("allow");

		{ // Lock scope

			Lock lock(world_state.mutex);

			// Lookup user
			const auto res = world_state.user_id_to_users.find(UserID(user_id));
			if(res != world_state.user_id_to_users.end())
			{
				User* user = res->second.ptr();

				BitUtils::setOrZeroBit(user->flags, User::ALLOW_DYN_TEX_UPDATE_CHECKING, allow != 0);

				world_state.addUserAsDBDirty(user);
			}
		} // End lock scope

		web::ResponseUtils::writeRedirectTo(reply_info, "/admin_user/" + toString(user_id));
	}
	catch(glare::Exception& e)
	{
		if(!request.fuzzing)
			conPrint("handleSetUserAllowDynTexUpdatePost error: " + e.what());
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Error: " + e.what());
	}
}


void handleNewNewsPostPost(ServerAllWorldsState& world_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(world_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	try
	{
		NewsPostRef news_post = new NewsPost();

		{ // Lock scope

			Lock lock(world_state.mutex);

			User* user = LoginHandlers::getLoggedInUser(world_state, request);
			runtimeCheck(user != NULL);

			news_post->id = world_state.getNextNewsPostUID();
			news_post->creator_id = user->id;
			news_post->created_time = TimeStamp::currentTime();
			news_post->last_modified_time = TimeStamp::currentTime();

			world_state.news_posts.insert(std::make_pair(news_post->id, news_post));

			world_state.addNewsPostAsDBDirty(news_post);

			world_state.markAsChanged();
		} // End lock scope

		web::ResponseUtils::writeRedirectTo(reply_info, "/news_post/" + toString(news_post->id));
	}
	catch(glare::Exception& e)
	{
		if(!request.fuzzing)
			conPrint("handleNewNewsPostPost error: " + e.what());
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Error: " + e.what());
	}
}


void handleRebuildWorldLODChunks(ServerAllWorldsState& all_worlds_state, const web::RequestInfo& request, web::ReplyInfo& reply_info)
{
	if(!LoginHandlers::loggedInUserHasAdminPrivs(all_worlds_state, request))
	{
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Access denied sorry.");
		return;
	}

	try
	{
		const web::UnsafeString world_name = request.getPostField("world_name");

		{ // Lock scope

			WorldStateLock lock(all_worlds_state.mutex);

			if(world_name == "ALL")
			{
				// Mark all chunks in all worlds as dirty
				for(auto it = all_worlds_state.world_states.begin(); it != all_worlds_state.world_states.end(); ++it)
				{
					ServerWorldState* world_state = it->second.ptr();

					ServerWorldState::LODChunkMapType& lod_chunks = world_state->getLODChunks(lock);
					for(auto lod_it = lod_chunks.begin(); lod_it != lod_chunks.end(); ++lod_it)
					{
						LODChunk* chunk = lod_it->second.ptr();
						if(!chunk->needs_rebuild)
						{
							chunk->needs_rebuild = true;

							world_state->addLODChunkAsDBDirty(chunk, lock);
							all_worlds_state.markAsChanged();
						}
					}
				}
			}
			else
			{
				auto res = all_worlds_state.world_states.find(world_name.str());

				if(res != all_worlds_state.world_states.end())
				{
					ServerWorldState* world_state = res->second.ptr();
					ServerWorldState::LODChunkMapType& lod_chunks = world_state->getLODChunks(lock);
					for(auto lod_it = lod_chunks.begin(); lod_it != lod_chunks.end(); ++lod_it)
					{
						LODChunk* chunk = lod_it->second.ptr();
						if(!chunk->needs_rebuild)
						{
							chunk->needs_rebuild = true;

							world_state->addLODChunkAsDBDirty(chunk, lock);
							all_worlds_state.markAsChanged();
						}
					}
				}
			}
		} // End lock scope

		web::ResponseUtils::writeRedirectTo(reply_info, "/admin_lod_chunks");
	}
	catch(glare::Exception& e)
	{
		if(!request.fuzzing)
			conPrint("handleRebuildWorldLODChunks error: " + e.what());
		web::ResponseUtils::writeHTTPOKHeaderAndData(reply_info, "Error: " + e.what());
	}
}


} // end namespace AdminHandlers
