/*=====================================================================
SubstrataLuaScript.cpp
----------------------
Copyright Glare Technologies Limited 2024 -
=====================================================================*/
#include "SubstrataLuaScript.h"


#include "ObjectEventHandlers.h"
#include "SubstrataLuaVM.h"
#include "WorldStateLock.h"
#include "WorldObject.h"
#include "FileTypes.h"
#include "RateLimiter.h"
#include "../server/LuaHTTPRequestManager.h" // For LuaHTTPRequestResult
#if GUI_CLIENT
#include "../gui_client/GUIClient.h"
#include "../gui_client/LuaScriptUI.h"
#include "../gui_client/LuaScriptParticles.h"
#endif
#include <utils/Exception.h>
#include <utils/ConPrint.h>
#include <utils/StringUtils.h>
#include <utils/Lock.h>
#include <utils/Parser.h>
#include <utils/Clock.h>
#include <lua/LuaUtils.h>
#include <lualib.h>


// Sets sub_lua_script->cur_world_state_lock pointer to the world_state_lock address for the lifetime of the object.
// This is so functions that are called from lua code can check that we hold the world state lock.
class SetCurWorldStateLockClass
{
public:
	SetCurWorldStateLockClass(SubstrataLuaScript* sub_lua_script_, WorldStateLock& world_state_lock)
	:	sub_lua_script(sub_lua_script_)
	{
		sub_lua_script_->cur_world_state_lock = &world_state_lock;
	}

	~SetCurWorldStateLockClass()
	{
		sub_lua_script->cur_world_state_lock = nullptr;
	}

private:
	SubstrataLuaScript* sub_lua_script;
};


static LuaScriptOptions makeLuaScriptOptions(LuaScriptOutputHandler* script_output_handler_, SubstrataLuaScript* lua_script, [[maybe_unused]] const WorldObject* world_object
#if GUI_CLIENT
	, const GUIClient* gui_client
#endif
)
{
	LuaScriptOptions options;
	options.max_num_interrupts = 10000;
	options.script_output_handler = script_output_handler_;
	options.userdata = lua_script;
#if GUI_CLIENT
	// The client only shows script output for the logged-in user's own scripts, so only check those for calls to undefined functions, to save main-thread time.
	options.find_calls_to_undefined_globals = gui_client->logged_in_user_id.valid() && (world_object->creator_id == gui_client->logged_in_user_id);
#endif
	return options;
}


SubstrataLuaScript::SubstrataLuaScript(const Reference<SubstrataLuaVM>& substrata_lua_vm_, LuaScriptOutputHandler* script_output_handler_, 
	const std::string& script_src, WorldObject* world_object_,
#if GUI_CLIENT
	GUIClient* gui_client_,
#endif
#if SERVER
	Server* server_,
	ServerWorldState* world_state_, // The world that the object belongs to.
#endif
	WorldStateLock& world_state_lock
)
:	LuaScript(substrata_lua_vm_->lua_vm.ptr(), makeLuaScriptOptions(script_output_handler_, this, world_object_
#if GUI_CLIENT
		, gui_client_
#endif
		), script_src),
	substrata_lua_vm(substrata_lua_vm_),
	hit_error(false),
	world_object(world_object_),
#if GUI_CLIENT
	gui_client(gui_client_),
	ui_activated(false),
#endif
#if SERVER
	server(server_),
	world_state(world_state_),
#endif
	next_timer_id(0),
	num_obs_event_listening(0),
	cur_world_state_lock(nullptr),
	calling_avatar_uid(UID::invalidUID()),
#if SERVER
	play_sound_rate_limiter(/*period (s)=*/1.0, /*max num in period=*/10),
#endif
	emit_particles_rate_limiter(/*period (s)=*/1.0, /*max num in period=*/10),
	warning_rate_limiter(/*period (s)=*/60.0, /*max num in period=*/20)
{
#if SERVER
	play_sound_rate_limiter.setAsNotIndependentlyHeapAllocated();
#endif
	emit_particles_rate_limiter.setAsNotIndependentlyHeapAllocated();
	warning_rate_limiter   .setAsNotIndependentlyHeapAllocated();


	// Parse "--@resource URL" lines from script, save in resource_URLs.
	appendScriptResourceURLs(script_src, /*allocator=*/nullptr, /*urls out=*/this->resource_URLs);


	for(int i=0; i<MAX_NUM_TIMERS; ++i)
		timers[i].id = -1;

	try
	{
		// Set 'this_object' global variable
		pushWorldObjectTableOntoStack(thread_state, world_object->uid);
		lua_setglobal(thread_state, "this_object");

		// Set 'IS_SERVER' global variable.
#if SERVER
		lua_pushboolean(thread_state, 1);
#else
		lua_pushboolean(thread_state, 0);
#endif
		lua_setglobal(thread_state, "IS_SERVER");

		// Set 'IS_CLIENT' global variable.
#if SERVER
		lua_pushboolean(thread_state, 0);
#else
		lua_pushboolean(thread_state, 1);
#endif
		lua_setglobal(thread_state, "IS_CLIENT");
	}
	catch(std::exception& e) // Lua memory alloc failures throw lua_exception which derives from std::exception.  Handle them.
	{
		throw glare::Exception(std::string(e.what()));
	}
}


SubstrataLuaScript::~SubstrataLuaScript()
{
	// Destroy any timers
	for(int i=0; i<MAX_NUM_TIMERS; ++i)
		if(timers[i].id != -1)
			destroyTimer(i, timers[i].id);

#if SERVER
	// Free any onDestroyed callbacks for objects that haven't been removed yet.  Those objects are removed without calling a callback.
	for(auto it = on_destroyed_callbacks.begin(); it != on_destroyed_callbacks.end(); ++it)
		freeRefToFunction(it->second);
	on_destroyed_callbacks.clear();
#endif

	removeScriptUIWidgets();
}


void SubstrataLuaScript::exec(WorldStateLock& world_state_lock)
{
	SetCurWorldStateLockClass lock_setter(this, world_state_lock);
	
	try
	{
		LuaScript::exec();

		// Add any event handling functions defined in the script to the object event-handler list.
		// Event handling functions defined in this way basically do implicit addEventListener() calls.
		{
			const LuaScript::LuaFuncRefAndPtr func_info =  getRefToFunction("onUserTouchedObject");
			if(func_info.ref.ref != LUA_NOREF)
			{
				HandlerFunc handler_func({WeakReference<SubstrataLuaScript>(this), func_info.ref, func_info.func_ptr});
				if(!world_object->getOrCreateEventHandlers()->onUserTouchedObject_handlers.addHandler(handler_func))
					freeRefToFunction(handler_func.handler_func_ref); // if we failed to add the handler to onUserTouchedObject_handlers, remove the reference to the Lua func here.
			}
		}
		{
			const LuaScript::LuaFuncRefAndPtr func_info = getRefToFunction("onUserUsedObject");
			if(func_info.ref.ref != LUA_NOREF)
			{
				HandlerFunc handler_func({WeakReference<SubstrataLuaScript>(this), func_info.ref, func_info.func_ptr});
				if(!world_object->getOrCreateEventHandlers()->onUserUsedObject_handlers.addHandler(handler_func))
					freeRefToFunction(handler_func.handler_func_ref);
			}
		}
		{
			const LuaScript::LuaFuncRefAndPtr func_info = getRefToFunction("onUserMovedNearToObject");
			if(func_info.ref.ref != LUA_NOREF)
			{
				HandlerFunc handler_func({WeakReference<SubstrataLuaScript>(this), func_info.ref, func_info.func_ptr});
				if(!world_object->getOrCreateEventHandlers()->onUserMovedNearToObject_handlers.addHandler(handler_func))
					freeRefToFunction(handler_func.handler_func_ref);
			}
		}
		{
			const LuaScript::LuaFuncRefAndPtr func_info = getRefToFunction("onUserMovedAwayFromObject");
			if(func_info.ref.ref != LUA_NOREF)
			{
				HandlerFunc handler_func({WeakReference<SubstrataLuaScript>(this), func_info.ref, func_info.func_ptr});
				if(!world_object->getOrCreateEventHandlers()->onUserMovedAwayFromObject_handlers.addHandler(handler_func))
					freeRefToFunction(handler_func.handler_func_ref);
			}
		}
		{
			const LuaScript::LuaFuncRefAndPtr func_info = getRefToFunction("onUserEnteredParcel");
			if(func_info.ref.ref != LUA_NOREF)
			{
				HandlerFunc handler_func({WeakReference<SubstrataLuaScript>(this), func_info.ref, func_info.func_ptr});
				if(!world_object->getOrCreateEventHandlers()->onUserEnteredParcel_handlers.addHandler(handler_func))
					freeRefToFunction(handler_func.handler_func_ref);
			}
		}
		{
			const LuaScript::LuaFuncRefAndPtr func_info = getRefToFunction("onUserExitedParcel");
			if(func_info.ref.ref != LUA_NOREF)
			{
				HandlerFunc handler_func({WeakReference<SubstrataLuaScript>(this), func_info.ref, func_info.func_ptr});
				if(!world_object->getOrCreateEventHandlers()->onUserExitedParcel_handlers.addHandler(handler_func))
					freeRefToFunction(handler_func.handler_func_ref);
			}
		}
		{
			const LuaScript::LuaFuncRefAndPtr func_info = getRefToFunction("onChatMessage");
			if(func_info.ref.ref != LUA_NOREF)
			{
				HandlerFunc handler_func({WeakReference<SubstrataLuaScript>(this), func_info.ref, func_info.func_ptr});
				if(!world_object->getOrCreateEventHandlers()->onChatMessage_handlers.addHandler(handler_func))
					freeRefToFunction(handler_func.handler_func_ref);
			}
		}
	}
	catch(glare::Exception&)
	{
		hit_error = true;
		addExecutionTimeToVMAndResetCounter();
		throw;
	}
	catch(std::exception& e) // Lua memory alloc failures throw lua_exception which derives from std::exception.  Handle them.
	{
		hit_error = true;
		addExecutionTimeToVMAndResetCounter();
		throw glare::Exception(std::string(e.what()));
	}

	addExecutionTimeToVMAndResetCounter();
}


void SubstrataLuaScript::removeScriptUIWidgets()
{
#if GUI_CLIENT
	if(substrata_lua_vm->gui_client && substrata_lua_vm->gui_client->lua_script_ui)
		substrata_lua_vm->gui_client->lua_script_ui->removeWidgetsForScript(this);
#endif
}


#if GUI_CLIENT
// Tells thread-safety analysis that world_state->mutex is held, given a lock on it.  The check is a debug assert only, so this has no cost in release builds.
static inline void assertHoldsWorldStateMutex(WorldState* world_state, [[maybe_unused]] const WorldStateLock& world_state_lock) ASSERT_CAPABILITY(world_state->mutex)
{
	assert(&world_state_lock.getMutex() == &world_state->mutex);
}


bool SubstrataLuaScript::isUIActivated() const
{
	const UserID world_owner_id = gui_client->connected_world_details.owner_id;
	return ui_activated || (world_owner_id.valid() && (world_object->creator_id == world_owner_id));
}


void SubstrataLuaScript::activateUIForObjectEvent(UID avatar_uid, UID ob_uid, WorldStateLock& world_state_lock)
{
	if(!ui_activated && (avatar_uid == gui_client->client_avatar_uid))
	{
		if(ob_uid == world_object->uid)
			ui_activated = true;
		else
		{
			// The event is for another object that this script added an event listener to.  Only activate if that object has the same creator as this script's object,
			// so that a script can't be activated by listening to other users' objects.
			WorldState* world_state = gui_client->world_state.ptr();
			assertHoldsWorldStateMutex(world_state, world_state_lock);
			auto res = world_state->objects.find(ob_uid);
			if((res != world_state->objects.end()) && (res.getValue()->creator_id == world_object->creator_id))
				ui_activated = true;
		}
	}
}


void SubstrataLuaScript::activateUIForParcelEntry(UID avatar_uid, ParcelID parcel_id, WorldStateLock& world_state_lock)
{
	if(!ui_activated && (avatar_uid == gui_client->client_avatar_uid))
	{
		WorldState* world_state = gui_client->world_state.ptr();
		assertHoldsWorldStateMutex(world_state, world_state_lock);
		auto res = world_state->parcels.find(parcel_id);
		if(res != world_state->parcels.end())
		{
			const Parcel* parcel = res->second.ptr();
			const UserID creator_id = world_object->creator_id;

			// Check the owner, admins and writers explicitly, rather than with userHasWritePerms(), which is true for every logged-in user on all-writeable parcels.
			if((creator_id == parcel->owner_id) || parcel->userIsParcelAdmin(creator_id) || parcel->userIsParcelWriter(creator_id))
				ui_activated = true;
		}
	}
}
#endif


void SubstrataLuaScript::doOnUserTouchedObject(LuaVM::LuaValueRef func_ref, UID avatar_uid, UID ob_uid, WorldStateLock& world_state_lock) noexcept
{
	//conPrint("SubstrataLuaScript: doOnUserTouchedObject");
	if(hit_error || (func_ref.ref == LUA_NOREF))
		return;

	try
	{
		SetCurWorldStateLockClass setter(this, world_state_lock);
		this->calling_avatar_uid = avatar_uid;

#if GUI_CLIENT
		activateUIForObjectEvent(avatar_uid, ob_uid, world_state_lock); // Before calling the handler, so that the handler can create UI widgets.
#endif

		assert(num_interrupts == 0);

		lua_getref(thread_state, func_ref.ref); // Pushes function onto the stack.

		pushAvatarTableOntoStack(thread_state, avatar_uid);

		pushWorldObjectTableOntoStack(thread_state, ob_uid);

		// Call function
		lua_call(thread_state, /*nargs=*/2, /*nresults=*/0);
	}
	catch(std::exception& e)
	{
		//conPrint("Error while executing onUserTouchedObject: " + std::string(e.what()));
		if(script_output_handler)
			script_output_handler->errorOccurredFromLuaScript(this, improveErrorMessage(e.what()));
		hit_error = true;
	}
	catch(glare::Exception& e)
	{
		//conPrint("Error while executing onUserTouchedObject: " + e.what());
		if(script_output_handler)
			script_output_handler->errorOccurredFromLuaScript(this, improveErrorMessage(e.what()));
		hit_error = true;
	}

	addExecutionTimeToVMAndResetCounter();
}


void SubstrataLuaScript::doOnUserUsedObject(LuaVM::LuaValueRef func_ref, UID avatar_uid, UID ob_uid, WorldStateLock& world_state_lock) noexcept
{
	//conPrint("SubstrataLuaScript: doOnUserUsedObject");
	if(hit_error || (func_ref.ref == LUA_NOREF))
		return;

	try
	{
		SetCurWorldStateLockClass setter(this, world_state_lock);
		this->calling_avatar_uid = avatar_uid;

#if GUI_CLIENT
		activateUIForObjectEvent(avatar_uid, ob_uid, world_state_lock); // Before calling the handler, so that the handler can create UI widgets.
#endif

		assert(num_interrupts == 0);

		lua_getref(thread_state, func_ref.ref); // Pushes onUserUsedObject onto the stack.
		
		pushAvatarTableOntoStack(thread_state, avatar_uid);

		pushWorldObjectTableOntoStack(thread_state, ob_uid);

		// Call function
		lua_call(thread_state, /*nargs=*/2, /*nresults=*/0); // Pops all arguments and function value
	}
	catch(std::exception& e)
	{
		//conPrint("Error while executing onUserUsedObject: " + std::string(e.what()));
		if(script_output_handler)
			script_output_handler->errorOccurredFromLuaScript(this, improveErrorMessage(e.what()));
		hit_error = true;
	}
	catch(glare::Exception& e)
	{
		//conPrint("Error while executing onUserUsedObject: " + e.what());
		if(script_output_handler)
			script_output_handler->errorOccurredFromLuaScript(this, improveErrorMessage(e.what()));
		hit_error = true;
	}

	addExecutionTimeToVMAndResetCounter();
}


void SubstrataLuaScript::doOnUserMovedNearToObject(LuaVM::LuaValueRef func_ref, UID avatar_uid, UID ob_uid, WorldStateLock& world_state_lock) noexcept
{
	//conPrint("SubstrataLuaScript: doOnUserMovedNearToObject");
	if(hit_error || (func_ref.ref == LUA_NOREF))
		return;

	try
	{
		SetCurWorldStateLockClass setter(this, world_state_lock);
		this->calling_avatar_uid = avatar_uid;

		assert(num_interrupts == 0);

		lua_getref(thread_state, func_ref.ref); // Pushes func_ref onto the stack.

		pushAvatarTableOntoStack(thread_state, avatar_uid);

		pushWorldObjectTableOntoStack(thread_state, ob_uid);

		// Call function
		lua_call(thread_state, /*nargs=*/2, /*nresults=*/0); // Pops all arguments and function value
	}
	catch(std::exception& e)
	{
		//conPrint("Error while executing onUserMovedNearToObject: " + std::string(e.what()));
		if(script_output_handler)
			script_output_handler->errorOccurredFromLuaScript(this, improveErrorMessage(e.what()));
		hit_error = true;
	}
	catch(glare::Exception& e)
	{
		//conPrint("Error while executing onUserMovedNearToObject: " + e.what());
		if(script_output_handler)
			script_output_handler->errorOccurredFromLuaScript(this, improveErrorMessage(e.what()));
		hit_error = true;
	}

	addExecutionTimeToVMAndResetCounter();
}


void SubstrataLuaScript::doOnUserMovedAwayFromObject(LuaVM::LuaValueRef func_ref, UID avatar_uid, UID ob_uid, WorldStateLock& world_state_lock) noexcept
{
	//conPrint("SubstrataLuaScript: doOnUserMovedAwayFromObject");
	if(hit_error || (func_ref.ref == LUA_NOREF))
		return;

	try
	{
		SetCurWorldStateLockClass setter(this, world_state_lock);
		this->calling_avatar_uid = avatar_uid;

		assert(num_interrupts == 0);

		lua_getref(thread_state, func_ref.ref); // Pushes func_ref onto the stack.

		pushAvatarTableOntoStack(thread_state, avatar_uid);

		pushWorldObjectTableOntoStack(thread_state, ob_uid);

		// Call function
		lua_call(thread_state, /*nargs=*/2, /*nresults=*/0); // Pops all arguments and function value
	}
	catch(std::exception& e)
	{
		//conPrint("Error while executing onUserMovedAwayFromObject: " + std::string(e.what()));
		if(script_output_handler)
			script_output_handler->errorOccurredFromLuaScript(this, improveErrorMessage(e.what()));
		hit_error = true;
	}
	catch(glare::Exception& e)
	{
		//conPrint("Error while executing onUserMovedAwayFromObject: " + e.what());
		if(script_output_handler)
			script_output_handler->errorOccurredFromLuaScript(this, improveErrorMessage(e.what()));
		hit_error = true;
	}

	addExecutionTimeToVMAndResetCounter();
}


void SubstrataLuaScript::doOnUserEnteredParcel(LuaVM::LuaValueRef func_ref, UID avatar_uid, UID ob_uid, ParcelID parcel_id, WorldStateLock& world_state_lock) noexcept
{
	//conPrint("SubstrataLuaScript: doOnUserEnteredParcel");
	if(hit_error || (func_ref.ref == LUA_NOREF))
		return;

	try
	{
		SetCurWorldStateLockClass setter(this, world_state_lock);
		this->calling_avatar_uid = avatar_uid;

#if GUI_CLIENT
		activateUIForParcelEntry(avatar_uid, parcel_id, world_state_lock); // Before calling the handler, so that the handler can create UI widgets.
#endif

		assert(num_interrupts == 0);

		lua_getref(thread_state, func_ref.ref); // Pushes func_ref onto the stack.

		pushAvatarTableOntoStack(thread_state, avatar_uid);
		pushWorldObjectTableOntoStack(thread_state, ob_uid);
		pushParcelTableOntoStack(thread_state, parcel_id);

		// Call function
		lua_call(thread_state, /*nargs=*/3, /*nresults=*/0); // Pops all arguments and function value
	}
	catch(std::exception& e)
	{
		//conPrint("Error while executing doOnUserEnteredParcel: " + std::string(e.what()));
		if(script_output_handler)
			script_output_handler->errorOccurredFromLuaScript(this, improveErrorMessage(e.what()));
		hit_error = true;
	}
	catch(glare::Exception& e)
	{
		//conPrint("Error while executing doOnUserEnteredParcel: " + e.what());
		if(script_output_handler)
			script_output_handler->errorOccurredFromLuaScript(this, improveErrorMessage(e.what()));
		hit_error = true;
	}

	addExecutionTimeToVMAndResetCounter();
}


void SubstrataLuaScript::doOnUserExitedParcel(LuaVM::LuaValueRef func_ref, UID avatar_uid, UID ob_uid, ParcelID parcel_id, WorldStateLock& world_state_lock) noexcept
{
	//conPrint("SubstrataLuaScript: doOnUserExitedParcel");
	if(hit_error || (func_ref.ref == LUA_NOREF))
		return;

	try
	{
		SetCurWorldStateLockClass setter(this, world_state_lock);
		this->calling_avatar_uid = avatar_uid;

		assert(num_interrupts == 0);

		lua_getref(thread_state, func_ref.ref); // Pushes func_ref onto the stack.

		pushAvatarTableOntoStack(thread_state, avatar_uid);
		pushWorldObjectTableOntoStack(thread_state, ob_uid);
		pushParcelTableOntoStack(thread_state, parcel_id);

		// Call function
		lua_call(thread_state, /*nargs=*/3, /*nresults=*/0); // Pops all arguments and function value
	}
	catch(std::exception& e)
	{
		//conPrint("Error while executing onUserExitedParcel: " + std::string(e.what()));
		if(script_output_handler)
			script_output_handler->errorOccurredFromLuaScript(this, improveErrorMessage(e.what()));
		hit_error = true;
	}
	catch(glare::Exception& e)
	{
		//conPrint("Error while executing onUserExitedParcel: " + e.what());
		if(script_output_handler)
			script_output_handler->errorOccurredFromLuaScript(this, improveErrorMessage(e.what()));
		hit_error = true;
	}

	addExecutionTimeToVMAndResetCounter();
}


void SubstrataLuaScript::doOnUserEnteredVehicle(LuaVM::LuaValueRef func_ref, UID avatar_uid, UID vehicle_ob_uid, WorldStateLock& world_state_lock) noexcept
{
	// conPrint("SubstrataLuaScript: doOnUserEnteredVehicle");
	if(hit_error || (func_ref.ref == LUA_NOREF))
		return;

	try
	{
		SetCurWorldStateLockClass setter(this, world_state_lock);
		this->calling_avatar_uid = avatar_uid;

#if GUI_CLIENT
		activateUIForObjectEvent(avatar_uid, vehicle_ob_uid, world_state_lock); // Before calling the handler, so that the handler can create UI widgets.
#endif

		assert(num_interrupts == 0);

		lua_getref(thread_state, func_ref.ref); // Pushes func_ref onto the stack.

		pushAvatarTableOntoStack(thread_state, avatar_uid);
		pushWorldObjectTableOntoStack(thread_state, vehicle_ob_uid);

		// Call function
		lua_call(thread_state, /*nargs=*/2, /*nresults=*/0); // Pops all arguments and function value
	}
	catch(std::exception& e)
	{
		if(script_output_handler)
			script_output_handler->errorOccurredFromLuaScript(this, improveErrorMessage(e.what()));
		hit_error = true;
	}
	catch(glare::Exception& e)
	{
		if(script_output_handler)
			script_output_handler->errorOccurredFromLuaScript(this, improveErrorMessage(e.what()));
		hit_error = true;
	}

	addExecutionTimeToVMAndResetCounter();
}


void SubstrataLuaScript::doOnUserExitedVehicle(LuaVM::LuaValueRef func_ref, UID avatar_uid, UID vehicle_ob_uid, WorldStateLock& world_state_lock) noexcept
{
	// conPrint("SubstrataLuaScript: doOnUserExitedVehicle");
	if(hit_error || (func_ref.ref == LUA_NOREF))
		return;

	try
	{
		SetCurWorldStateLockClass setter(this, world_state_lock);
		this->calling_avatar_uid = avatar_uid;

		assert(num_interrupts == 0);

		lua_getref(thread_state, func_ref.ref); // Pushes func_ref onto the stack.

		pushAvatarTableOntoStack(thread_state, avatar_uid);
		pushWorldObjectTableOntoStack(thread_state, vehicle_ob_uid);

		// Call function
		lua_call(thread_state, /*nargs=*/2, /*nresults=*/0); // Pops all arguments and function value
	}
	catch(std::exception& e)
	{
		if(script_output_handler)
			script_output_handler->errorOccurredFromLuaScript(this, improveErrorMessage(e.what()));
		hit_error = true;
	}
	catch(glare::Exception& e)
	{
		if(script_output_handler)
			script_output_handler->errorOccurredFromLuaScript(this, improveErrorMessage(e.what()));
		hit_error = true;
	}

	addExecutionTimeToVMAndResetCounter();
}


void SubstrataLuaScript::doOnChatMessage(LuaVM::LuaValueRef func_ref, UID avatar_uid, const std::string& message, WorldStateLock& world_state_lock) noexcept
{
	// conPrint("SubstrataLuaScript: doOnChatMessage");
	if(hit_error || (func_ref.ref == LUA_NOREF))
		return;

	try
	{
		SetCurWorldStateLockClass setter(this, world_state_lock);
		this->calling_avatar_uid = avatar_uid;

		assert(num_interrupts == 0);

		lua_getref(thread_state, func_ref.ref); // Pushes func_ref onto the stack.

		pushAvatarTableOntoStack(thread_state, avatar_uid);

		LuaUtils::pushString(thread_state, message);

		// Call function
		lua_call(thread_state, /*nargs=*/2, /*nresults=*/0); // Pops all arguments and function value
	}
	catch(std::exception& e)
	{
		if(script_output_handler)
			script_output_handler->errorOccurredFromLuaScript(this, improveErrorMessage(e.what()));
		hit_error = true;
	}
	catch(glare::Exception& e)
	{
		if(script_output_handler)
			script_output_handler->errorOccurredFromLuaScript(this, improveErrorMessage(e.what()));
		hit_error = true;
	}

	addExecutionTimeToVMAndResetCounter();
}


void SubstrataLuaScript::doOnTimerEvent(LuaVM::LuaValueRef onTimerEvent_ref, WorldStateLock& world_state_lock) noexcept
{
	if(hit_error)
		return;

	try
	{
		SetCurWorldStateLockClass setter(this, world_state_lock);
		this->calling_avatar_uid = UID::invalidUID();

		assert(num_interrupts == 0);

		lua_getref(thread_state, onTimerEvent_ref.ref);  // Push function to be called onto stack

		pushWorldObjectTableOntoStack(thread_state, this->world_object->uid);

		// Call function
		lua_call(thread_state, /*nargs=*/1, /*nresults=*/0);
	}
	catch(std::exception& e)
	{
		//conPrint("Error while executing doOnTimerEvent: " + std::string(e.what()));
		if(script_output_handler)
			script_output_handler->errorOccurredFromLuaScript(this, improveErrorMessage(e.what()));
		hit_error = true;
	}
	catch(glare::Exception& e)
	{
		//conPrint("Error while executing doOnTimerEvent: " + e.what());
		if(script_output_handler)
			script_output_handler->errorOccurredFromLuaScript(this, improveErrorMessage(e.what()));
		hit_error = true;
	}

	addExecutionTimeToVMAndResetCounter();
}


#if SERVER
void SubstrataLuaScript::doOnEphemeralObjectDestroyed(UID ob_uid, WorldStateLock& world_state_lock) noexcept
{
	auto res = on_destroyed_callbacks.find(ob_uid);
	if(res == on_destroyed_callbacks.end())
		return;

	// Take the callback out of the map before calling it, so it's freed even if the call throws, and so the map isn't modified during the call
	// by e.g. createObject() invalidating an iterator.
	const LuaVM::LuaValueRef func_ref = res->second;
	on_destroyed_callbacks.erase(res);

	if(!hit_error)
	{
		try
		{
			SetCurWorldStateLockClass setter(this, world_state_lock);
			this->calling_avatar_uid = UID::invalidUID();

			assert(num_interrupts == 0);

			lua_getref(thread_state, func_ref.ref); // Pushes function onto the stack.

			pushWorldObjectTableOntoStack(thread_state, ob_uid); // Pushes the destroyed object's table.

			// Call function
			lua_call(thread_state, /*nargs=*/1, /*nresults=*/0); // Pops function and arg.
		}
		catch(std::exception& e)
		{
			if(script_output_handler)
				script_output_handler->errorOccurredFromLuaScript(this, improveErrorMessage(e.what()));
			hit_error = true;
		}
		catch(glare::Exception& e)
		{
			if(script_output_handler)
				script_output_handler->errorOccurredFromLuaScript(this, improveErrorMessage(e.what()));
			hit_error = true;
		}

		addExecutionTimeToVMAndResetCounter();
	}

	freeRefToFunction(func_ref);
}
#endif


void SubstrataLuaScript::doOnUIEvent(LuaVM::LuaValueRef func_ref, UID avatar_uid, WorldStateLock& world_state_lock) noexcept
{
	if(hit_error || (func_ref.ref == LUA_NOREF))
		return;

	try
	{
		SetCurWorldStateLockClass setter(this, world_state_lock);
		this->calling_avatar_uid = avatar_uid; // So that e.g. playSound() in the callback plays the sound locally.

		assert(num_interrupts == 0);

		lua_getref(thread_state, func_ref.ref); // Push function to be called onto stack

		// Call function
		lua_call(thread_state, /*nargs=*/0, /*nresults=*/0);
	}
	catch(std::exception& e)
	{
		if(script_output_handler)
			script_output_handler->errorOccurredFromLuaScript(this, improveErrorMessage(e.what()));
		hit_error = true;
	}
	catch(glare::Exception& e)
	{
		if(script_output_handler)
			script_output_handler->errorOccurredFromLuaScript(this, improveErrorMessage(e.what()));
		hit_error = true;
	}

	addExecutionTimeToVMAndResetCounter();
}


void SubstrataLuaScript::doOnUIValueChangedEvent(LuaVM::LuaValueRef func_ref, double value, UID avatar_uid, WorldStateLock& world_state_lock) noexcept
{
	if(hit_error || (func_ref.ref == LUA_NOREF))
		return;

	try
	{
		SetCurWorldStateLockClass setter(this, world_state_lock);
		this->calling_avatar_uid = avatar_uid; // So that e.g. playSound() in the callback plays the sound locally.

		assert(num_interrupts == 0);

		lua_getref(thread_state, func_ref.ref); // Push function to be called onto stack

		lua_pushnumber(thread_state, value);

		// Call function
		lua_call(thread_state, /*nargs=*/1, /*nresults=*/0);
	}
	catch(std::exception& e)
	{
		if(script_output_handler)
			script_output_handler->errorOccurredFromLuaScript(this, improveErrorMessage(e.what()));
		hit_error = true;
	}
	catch(glare::Exception& e)
	{
		if(script_output_handler)
			script_output_handler->errorOccurredFromLuaScript(this, improveErrorMessage(e.what()));
		hit_error = true;
	}

	addExecutionTimeToVMAndResetCounter();
}


void SubstrataLuaScript::doOnUIBoolValueChangedEvent(LuaVM::LuaValueRef func_ref, bool value, UID avatar_uid, WorldStateLock& world_state_lock) noexcept
{
	if(hit_error || (func_ref.ref == LUA_NOREF))
		return;

	try
	{
		SetCurWorldStateLockClass setter(this, world_state_lock);
		this->calling_avatar_uid = avatar_uid; // So that e.g. playSound() in the callback plays the sound locally.

		assert(num_interrupts == 0);

		lua_getref(thread_state, func_ref.ref); // Push function to be called onto stack

		lua_pushboolean(thread_state, value ? 1 : 0); // Push value

		// Call function
		lua_call(thread_state, /*nargs=*/1, /*nresults=*/0); // Pops function and value
	}
	catch(std::exception& e)
	{
		if(script_output_handler)
			script_output_handler->errorOccurredFromLuaScript(this, improveErrorMessage(e.what()));
		hit_error = true;
	}
	catch(glare::Exception& e)
	{
		if(script_output_handler)
			script_output_handler->errorOccurredFromLuaScript(this, improveErrorMessage(e.what()));
		hit_error = true;
	}

	addExecutionTimeToVMAndResetCounter();
}


void SubstrataLuaScript::doOnUIStringValueChangedEvent(LuaVM::LuaValueRef func_ref, const std::string& value, UID avatar_uid, WorldStateLock& world_state_lock) noexcept
{
	if(hit_error || (func_ref.ref == LUA_NOREF))
		return;

	try
	{
		SetCurWorldStateLockClass setter(this, world_state_lock);
		this->calling_avatar_uid = avatar_uid; // So that e.g. playSound() in the callback plays the sound locally.

		assert(num_interrupts == 0);

		lua_getref(thread_state, func_ref.ref); // Push function to be called onto stack

		lua_pushlstring(thread_state, value.data(), value.size()); // Push value

		// Call function
		lua_call(thread_state, /*nargs=*/1, /*nresults=*/0); // Pops function and value
	}
	catch(std::exception& e)
	{
		if(script_output_handler)
			script_output_handler->errorOccurredFromLuaScript(this, improveErrorMessage(e.what()));
		hit_error = true;
	}
	catch(glare::Exception& e)
	{
		if(script_output_handler)
			script_output_handler->errorOccurredFromLuaScript(this, improveErrorMessage(e.what()));
		hit_error = true;
	}

	addExecutionTimeToVMAndResetCounter();
}


void SubstrataLuaScript::destroyTimer(int timer_index, int timer_id)
{
	if(timers[timer_index].id == timer_id)
	{
		// Mark slot as free
		timers[timer_index].id = -1;

		// Free reference to Lua onTimerEvent function, if valid
		if(timers[timer_index].onTimerEvent_ref.ref != LUA_NOREF)
		{
			freeRefToFunction(timers[timer_index].onTimerEvent_ref);
			timers[timer_index].onTimerEvent_ref = LuaVM::LuaValueRef();
		}
	}
}


// See doHTTPGetRequestAsync in SubstrataLuaVM.cpp
void SubstrataLuaScript::doOnError(LuaVM::LuaValueRef onError_ref, int error_code, const std::string& error_description, WorldStateLock& world_state_lock) noexcept
{
	if(hit_error)
		return;

	try
	{
		SetCurWorldStateLockClass setter(this, world_state_lock);
		this->calling_avatar_uid = UID::invalidUID();

		assert(num_interrupts == 0);

		lua_getref(thread_state, onError_ref.ref);  // Push function to be called onto stack

		// onError gets passed
		// {
		//	  error_code : number
		//	  error_description : string
		// }
		lua_newtable(thread_state);
		LuaUtils::setNumberAsTableField(thread_state, "error_code", error_code);
		LuaUtils::setStringAsTableField(thread_state, "error_description", error_description);

		// Call function
		lua_call(thread_state, /*nargs=*/1, /*nresults=*/0);
	}
	catch(std::exception& e)
	{
		//conPrint("Error while executing doOnError: " + std::string(e.what()));
		if(script_output_handler)
			script_output_handler->errorOccurredFromLuaScript(this, improveErrorMessage(e.what()));
		hit_error = true;
	}
	catch(glare::Exception& e)
	{
		//conPrint("Error while executing doOnError: " + e.what());
		if(script_output_handler)
			script_output_handler->errorOccurredFromLuaScript(this, improveErrorMessage(e.what()));
		hit_error = true;
	}

	addExecutionTimeToVMAndResetCounter();
}


// See doHTTPGetRequestAsync in SubstrataLuaVM.cpp
void SubstrataLuaScript::doOnDone(LuaVM::LuaValueRef onDone_ref, Reference<LuaHTTPRequestResult> result, WorldStateLock& world_state_lock) noexcept
{
#if SERVER
	if(hit_error)
		return;

	try
	{
		SetCurWorldStateLockClass setter(this, world_state_lock);
		this->calling_avatar_uid = UID::invalidUID();

		assert(num_interrupts == 0);

		lua_getref(thread_state, onDone_ref.ref);  // Push function to be called onto stack

		// onDone gets passed:
		// 
		// {
		//   response_code: number
		//   response_message : string
		//   mime_type : string
		//   body_data : buffer
		// }
		lua_newtable(thread_state);
		LuaUtils::setNumberAsTableField(thread_state, "response_code", result->response.response_code);
		LuaUtils::setStringAsTableField(thread_state, "response_message", result->response.response_message);
		LuaUtils::setStringAsTableField(thread_state, "mime_type", result->response.mime_type);

		// Create lua buffer, set as body_data table field.
		void* lua_buf = lua_newbuffer(thread_state, /*size=*/result->data.size());
		if(result->data.size() > 0)
			std::memcpy(lua_buf, result->data.data(), result->data.size());

		lua_rawsetfield(thread_state, /*table index=*/-2, "body_data");


		// Call function
		lua_call(thread_state, /*nargs=*/1, /*nresults=*/0);
	}
	catch(std::exception& e)
	{
		//conPrint("Error while executing doOnDone: " + std::string(e.what()));
		if(script_output_handler)
			script_output_handler->errorOccurredFromLuaScript(this, improveErrorMessage(e.what()));
		hit_error = true;
	}
	catch(glare::Exception& e)
	{
		//conPrint("Error while executing doOnDone: " + e.what());
		if(script_output_handler)
			script_output_handler->errorOccurredFromLuaScript(this, improveErrorMessage(e.what()));
		hit_error = true;
	}

	addExecutionTimeToVMAndResetCounter();
#else
	assert(0);
#endif
}


static inline bool isLineEndOrEOF(const Parser& parser) { return parser.eof() || (parser.current() == '\r') || (parser.current() == '\n'); }


void SubstrataLuaScript::appendScriptResourceURLs(const string_view script, glare::ArenaAllocator* allocator, DependencyURLVector& urls_out)
{
	Parser parser(script.data(), script.size());
	if(!parser.parseString("--lua"))
		return;
	parser.advancePastLine();

	const size_t initial_size = urls_out.size(); // urls_out may already contain other dependency URLs, so count only the ones added here.

	while(parser.notEOF() && ((urls_out.size() - initial_size) < MAX_NUM_RESOURCE_URLS))
	{
		parser.parseSpacesAndTabs();
		if(!isLineEndOrEOF(parser)) // Blank lines are part of the header.
		{
			if(!parser.parseString("--"))
				break; // A line that isn't a comment ends the header.

			parser.parseSpacesAndTabs();
			if(parser.parseString("@resource"))
			{
				if(parser.currentIsChar(' ') || parser.currentIsChar('\t'))
				{
					parser.parseSpacesAndTabs();
					string_view URL;
					parser.parseNonWSToken(URL);
					// URLs longer than MAX_URL_SIZE are ignored: clients reject longer URLs in ScriptPlaySound messages.
					if(!URL.empty() && (URL.size() <= WorldObject::MAX_URL_SIZE))
						urls_out.push_back(DependencyURL(URLString(URL, glare::STLArenaAllocator<char>(allocator))));
				}
			}
		}

		parser.advancePastLine();
	}
}


bool SubstrataLuaScript::addScriptResourceDeclaration(std::string& script, const string_view URL)
{
	const std::string declaration = "-- @resource " + std::string(URL) + "\n";

	if(script.empty())
	{
		script = "--lua\n" + declaration;
		return true;
	}

	Parser parser(script.data(), script.size());
	if(!parser.parseString("--lua"))
		return false;
	parser.advancePastLine();

	// Insert after the last @resource line in the header, or straight after the '--lua' line if there are none.
	size_t insert_pos = parser.currentPos();
	while(parser.notEOF())
	{
		parser.parseSpacesAndTabs();
		if(!isLineEndOrEOF(parser)) // Blank lines are part of the header.
		{
			if(!parser.parseString("--"))
				break; // A line that isn't a comment ends the header.

			parser.parseSpacesAndTabs();
			const bool is_resource_line = parser.parseString("@resource");
			parser.advancePastLine();
			if(is_resource_line)
				insert_pos = parser.currentPos();
		}
		else
			parser.advancePastLine();
	}

	if((insert_pos == script.size()) && (script.back() != '\n')) // If inserting after a last line that has no line ending:
	{
		script += "\n";
		insert_pos = script.size();
	}

	script.insert(insert_pos, declaration);
	return true;
}


bool SubstrataLuaScript::isResourceURLDeclared(const string_view URL) const
{
	for(size_t i=0; i<resource_URLs.size(); ++i)
		if(resource_URLs[i].URL == URL)
			return true;
	return false;
}


void SubstrataLuaScript::warnAboutUndeclaredResourceURL(const string_view func_name, const string_view URL)
{
	// Don't store or copy URLs that can't be valid resource URLs, as a script can pass arbitrarily large strings.
	if(URL.size() > WorldObject::MAX_URL_SIZE)
		return;

	const size_t max_num_warned_URLs = 16; // Bound the memory used, for scripts that construct many different URLs.
	if(warned_undeclared_resource_URLs.size() >= max_num_warned_URLs)
		return;

	const bool inserted = warned_undeclared_resource_URLs.insert(std::string(URL)).second;
	if(inserted && script_output_handler)
	{
		const std::string msg = "Warning: " + std::string(func_name) + "(): '" + std::string(URL) + "' is not declared in the script header.  Declare it with a line like:\n-- @resource " + std::string(URL);
		script_output_handler->printFromLuaScript(this, msg.data(), msg.size());
	}
}


void SubstrataLuaScript::printRateLimitedWarning(const std::string& msg)
{
	if(script_output_handler && warning_rate_limiter.checkAddEvent(Clock::getCurTimeRealSec()))
	{
		script_output_handler->warningOccurredFromLuaScript(this, msg);
	}

	// TODO: append something about prior warnings being suppressed?
}


void SubstrataLuaScript::pushUserTableOntoStack(lua_State* state, UserID client_user_id)
{
	// Create a table ('user') for arg 1
	lua_createtable(state, /*num array elems=*/0, /*num non-array elems=*/1); // Create table

	// Set table UserID field
	LuaUtils::setNumberAsTableField(state, "uid", client_user_id.value()); // NOTE: Call it "uid" for consistency with object, parcel etc.

	// Assign user metatable to the user table
	lua_getref(state, substrata_lua_vm->userClassMetaTable_ref.ref); // Push UserClassMetaTable onto stack
	lua_setmetatable(state, -2); // "Pops a table from the stack and sets it as the new metatable for the value at the given acceptable index."
}


void SubstrataLuaScript::pushAvatarTableOntoStack(lua_State* state, UID avatar_uid)
{
	// Create a table ('avatar') for arg 1
	lua_createtable(state, /*num array elems=*/0, /*num non-array elems=*/1); // Create table

	// Set table uid field
	// NOTE: Actually using avatar id
	LuaUtils::setNumberAsTableField(state, "uid", (double)avatar_uid.value());

	// Assign avatar metatable to the avatar table
	lua_getref(state, substrata_lua_vm->avatarClassMetaTable_ref.ref); // Push AvatarClassMetaTable onto stack
	lua_setmetatable(state, -2); // "Pops a table from the stack and sets it as the new metatable for the value at the given acceptable index."
}


void SubstrataLuaScript::pushWorldObjectTableOntoStack(lua_State* state, UID ob_uid)
{
	// Create worldObject table
	lua_createtable(state, /*num array elems=*/0, /*num non-array elems=*/1); // Create table

	// Set metatable to worldObjectClassMetaTable
	lua_getref(state, substrata_lua_vm->worldObjectClassMetaTable_ref.ref); // Pushes worldObjectClassMetaTable_ref onto the stack.
	lua_setmetatable(state, -2); // "Pops a table from the stack and sets it as the new metatable for the value at the given acceptable index."

	// Set table UID field
	LuaUtils::setNumberAsTableField(state, "uid", (double)ob_uid.value());
}


void SubstrataLuaScript::pushParcelTableOntoStack(lua_State* state, ParcelID parcel_id)
{
	// Create parcel table
	lua_createtable(state, /*num array elems=*/0, /*num non-array elems=*/1); // Create table

	// Set metatable to worldObjectClassMetaTable
	//lua_getref(state, substrata_lua_vm->worldObjectClassMetaTable_ref); // Pushes worldObjectClassMetaTable_ref onto the stack.
	//lua_setmetatable(state, -2); // "Pops a table from the stack and sets it as the new metatable for the value at the given acceptable index."

	// Set table UID field
	LuaUtils::setNumberAsTableField(state, "uid", (double)parcel_id.value());
}


#if BUILD_TESTS


#include <utils/TestUtils.h>


static std::vector<std::string> getScriptResourceURLsAsStrings(const std::string& script)
{
	DependencyURLVector urls;
	SubstrataLuaScript::appendScriptResourceURLs(script, /*allocator=*/nullptr, urls);

	std::vector<std::string> res;
	for(size_t i=0; i<urls.size(); ++i)
		res.push_back(toStdString(urls[i].URL));
	return res;
}


void SubstrataLuaScript::test()
{
#if 1
	// Scripts without a header
	testAssert(getScriptResourceURLsAsStrings("").empty());
	testAssert(getScriptResourceURLsAsStrings("--lua").empty());
	testAssert(getScriptResourceURLsAsStrings("--lua\n").empty());
	testAssert(getScriptResourceURLsAsStrings("-- @resource a.mp3").empty()); // Not a Lua script
	testAssert(getScriptResourceURLsAsStrings("<?xml version=\"1.0\"?>\n-- @resource a.mp3").empty());

	// Declarations end at the first line that isn't blank or a comment
	{
		const std::vector<std::string> URLs = getScriptResourceURLsAsStrings("--lua\n-- @resource a_123.mp3\n-- @resource b_456.wav\nprint(1)\n-- @resource c.mp3");
		testAssert(URLs.size() == 2 && URLs[0] == "a_123.mp3" && URLs[1] == "b_456.wav");
	}

	// CRLF line endings, blank lines, other comments, and spaces and tabs around the parts of a declaration
	{
		const std::vector<std::string> URLs = getScriptResourceURLsAsStrings("--lua\r\n\r\n  --\t@resource\ta.mp3  \r\n-- some comment\r\n--@resource b.mp3\r\nx = 1");
		testAssert(URLs.size() == 2 && URLs[0] == "a.mp3" && URLs[1] == "b.mp3");
	}

	// Last line without a line ending
	{
		const std::vector<std::string> URLs = getScriptResourceURLsAsStrings("--lua\n-- @resource a.mp3");
		testAssert(URLs.size() == 1 && URLs[0] == "a.mp3");
	}

	// URLs longer than WorldObject::MAX_URL_SIZE are ignored
	{
		const std::string max_len_URL = std::string(WorldObject::MAX_URL_SIZE - 4, 'a') + ".mp3";
		const std::string too_long_URL = std::string(WorldObject::MAX_URL_SIZE - 3, 'a') + ".mp3";
		const std::vector<std::string> URLs = getScriptResourceURLsAsStrings("--lua\n-- @resource " + too_long_URL + "\n-- @resource " + max_len_URL + "\n");
		testAssert(URLs.size() == 1 && URLs[0] == max_len_URL);
	}

	// Number of declarations is capped
	{
		std::string script = "--lua\n";
		for(int i=0; i<(int)MAX_NUM_RESOURCE_URLS + 10; ++i)
			script += "-- @resource s" + toString(i) + ".mp3\n";
		testAssert(getScriptResourceURLsAsStrings(script).size() == MAX_NUM_RESOURCE_URLS);
	}
#endif
}


#endif // BUILD_TESTS
