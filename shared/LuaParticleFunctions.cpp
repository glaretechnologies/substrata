/*=====================================================================
LuaParticleFunctions.cpp
------------------------
Copyright Glare Technologies Limited 2026 -
=====================================================================*/
#include "LuaParticleFunctions.h"


#include "ParticleParams.h"
#include "LuaStringAtoms.h"
#include "SubstrataLuaScript.h"
#include "SubstrataLuaVM.h"
#include "UID.h"
#include "WorldObject.h"
#if GUI_CLIENT
#include "../gui_client/GUIClient.h"
#include "../gui_client/LuaScriptParticles.h"
#endif
#if SERVER
#include "../server/Server.h"
#include "MessageUtils.h"
#include "Protocol.h"
#include <utils/SocketBufferOutStream.h>
#endif
#include <lua/LuaUtils.h>
#include <lua/LuaScript.h>
#include <utils/StringUtils.h>
#include <utils/Exception.h>
#include <maths/mathstypes.h>
#include <lualib.h>
#include <cmath>
#include <limits>


static std::string errorContextString(lua_State* state)
{
	return "\n" + LuaUtils::getCallStackAsString(state);
}


static SubstrataLuaScript* getSubstrataLuaScript(lua_State* state)
{
	return static_cast<SubstrataLuaScript*>(static_cast<LuaScript*>(lua_getthreaddata(state)));
}


//------------------------------------- Parameter reading -------------------------------------
// Values are read without range checks, then clampParams() clamps them all.

void LuaParticleFunctions::clampParams(ParticleParams& params, const char* func_name, lua_State* state)
{
	try
	{
		params.clampToRanges(func_name);
	}
	catch(glare::Exception& e)
	{
		throw glare::Exception(e.what() + errorContextString(state));
	}
}


// Reads a number param.  Values beyond the float range are clamped to it, rather than becoming infinite, so that clampParams() clamps them rather than rejecting them.
static float readFloatParam(lua_State* state, int value_index, const char* func_name, const char* name)
{
	if(lua_type(state, value_index) != LUA_TNUMBER)
		throw glare::Exception(std::string(func_name) + ": '" + name + "' must be a number" + errorContextString(state));
	const double x = lua_tonumber(state, value_index);
	if(!isFinite(x)) // Check isFinite explicitly, as with /fp:fast NaN comparisons may not be false.
		throw glare::Exception(std::string(func_name) + ": '" + name + "' must be finite" + errorContextString(state));
	return (float)myClamp(x, -(double)std::numeric_limits<float>::max(), (double)std::numeric_limits<float>::max());
}


bool LuaParticleFunctions::readNamedParam(lua_State* state, int value_index, const char* func_name, const char* key, int key_atom, ParticleParams& p)
{
	switch(key_atom)
	{
	case Atom_num_particles:
	{
		// Clamped here, as a value outside the int range can't be converted to an int.
		const float x = readFloatParam(state, value_index, func_name, key);
		p.num_particles = (int)std::round(myClamp(x, 1.f, (float)ParticleParams::MAX_NUM_PARTICLES));
		return true;
	}
	case Atom_emit_radius:           p.emit_radius           = readFloatParam(state, value_index, func_name, key); return true;
	case Atom_velocity:              p.velocity              = LuaUtils::getVec3f(state, value_index);             return true;
	case Atom_velocity_spread:       p.velocity_spread       = readFloatParam(state, value_index, func_name, key); return true;
	case Atom_buoyancy:              p.buoyancy              = readFloatParam(state, value_index, func_name, key); return true;
	case Atom_drag:                  p.drag                  = readFloatParam(state, value_index, func_name, key); return true;
	case Atom_min_life:              p.min_life              = readFloatParam(state, value_index, func_name, key); return true;
	case Atom_max_life:              p.max_life              = readFloatParam(state, value_index, func_name, key); return true;
	case Atom_start_radius:          p.start_radius          = readFloatParam(state, value_index, func_name, key); return true;
	case Atom_end_radius:            p.end_radius            = readFloatParam(state, value_index, func_name, key); return true;
	case Atom_start_albedo:          p.start_albedo          = LuaUtils::getVec3f(state, value_index);             return true;
	case Atom_end_albedo:            p.end_albedo            = LuaUtils::getVec3f(state, value_index);             return true;
	case Atom_start_alpha:           p.start_alpha           = readFloatParam(state, value_index, func_name, key); return true;
	case Atom_end_alpha:             p.end_alpha             = readFloatParam(state, value_index, func_name, key); return true;
	case Atom_start_emission_colour: p.start_emission_colour = LuaUtils::getVec3f(state, value_index);             return true;
	case Atom_end_emission_colour:   p.end_emission_colour   = LuaUtils::getVec3f(state, value_index);             return true;
	case Atom_start_luminance:       p.start_luminance       = readFloatParam(state, value_index, func_name, key); return true;
	case Atom_end_luminance:         p.end_luminance         = readFloatParam(state, value_index, func_name, key); return true;
	case Atom_texture_url:
	{
		if(lua_type(state, value_index) != LUA_TSTRING)
			throw glare::Exception(std::string(func_name) + ": '" + key + "' must be a string" + errorContextString(state));
		const string_view url = LuaUtils::getStringAsStringView(state, value_index);
		if(url.size() > WorldObject::MAX_URL_SIZE)
			throw glare::Exception(std::string(func_name) + ": '" + key + "' is too long (max length " + toString(WorldObject::MAX_URL_SIZE) + ")" + errorContextString(state));
		p.texture_url = url;
		return true;
	}
	default:
		return false;
	}
}


bool LuaParticleFunctions::pushNamedParam(lua_State* state, int key_atom, const ParticleParams& p)
{
	switch(key_atom)
	{
	case Atom_num_particles:         lua_pushnumber(state, p.num_particles);                 return true; // Push number
	case Atom_emit_radius:           lua_pushnumber(state, p.emit_radius);                   return true; // Push number
	case Atom_velocity:              LuaUtils::pushVec3f(state, p.velocity);                 return true; // Push Vec3f
	case Atom_velocity_spread:       lua_pushnumber(state, p.velocity_spread);               return true; // Push number
	case Atom_buoyancy:              lua_pushnumber(state, p.buoyancy);                      return true; // Push number
	case Atom_drag:                  lua_pushnumber(state, p.drag);                          return true; // Push number
	case Atom_min_life:              lua_pushnumber(state, p.min_life);                      return true; // Push number
	case Atom_max_life:              lua_pushnumber(state, p.max_life);                      return true; // Push number
	case Atom_start_radius:          lua_pushnumber(state, p.start_radius);                  return true; // Push number
	case Atom_end_radius:            lua_pushnumber(state, p.end_radius);                    return true; // Push number
	case Atom_start_albedo:          LuaUtils::pushVec3f(state, p.start_albedo);             return true; // Push Vec3f
	case Atom_end_albedo:            LuaUtils::pushVec3f(state, p.end_albedo);               return true; // Push Vec3f
	case Atom_start_alpha:           lua_pushnumber(state, p.start_alpha);                   return true; // Push number
	case Atom_end_alpha:             lua_pushnumber(state, p.end_alpha);                     return true; // Push number
	case Atom_start_emission_colour: LuaUtils::pushVec3f(state, p.start_emission_colour);    return true; // Push Vec3f
	case Atom_end_emission_colour:   LuaUtils::pushVec3f(state, p.end_emission_colour);      return true; // Push Vec3f
	case Atom_start_luminance:       lua_pushnumber(state, p.start_luminance);               return true; // Push number
	case Atom_end_luminance:         lua_pushnumber(state, p.end_luminance);                 return true; // Push number
	case Atom_texture_url:           LuaUtils::pushString(state, p.texture_url);             return true; // Push string
	default:
		return false;
	}
}


static Vec3d readPosValue(lua_State* state, int value_index, const char* func_name)
{
	const Vec3d pos = LuaUtils::getVec3d(state, value_index);
	if(!pos.isFinite() || !pos.inHalfClosedInterval(-LuaParticleFunctions::MAX_POS, LuaParticleFunctions::MAX_POS)) // Check isFinite explicitly, as with /fp:fast NaN comparisons may not be false.
		throw glare::Exception(std::string(func_name) + ": 'pos' components must be finite and have magnitude at most 1e9" + errorContextString(state));
	return pos;
}


static Vec3f readOffsetValue(lua_State* state, int value_index, const char* func_name)
{
	const Vec3f offset = LuaUtils::getVec3f(state, value_index);
	if(!offset.isFinite())
		throw glare::Exception(std::string(func_name) + ": 'offset' must be finite" + errorContextString(state));
	return offset.clamp(Vec3f(-LuaParticleFunctions::MAX_OFFSET), Vec3f(LuaParticleFunctions::MAX_OFFSET));
}


// Where a script's burst is.
struct ParticlePlacement
{
	ParticlePlacement() : pos(0, 0, 0), offset(0, 0, 0) {}

	Vec3d pos; // If attached_ob_uid is invalid.
	Vec3f offset; // Object-space offset from the object, if attached_ob_uid is valid.
	UID attached_ob_uid;
};


// Reads the parameter table at table_index.
// Prints a warning for each unknown key, rather than raising an error, so that scripts using parameters added in later versions still run on older clients.
static void readParamsTable(lua_State* state, int table_index, const char* func_name, ParticleParams& params_out, ParticlePlacement& placement_out)
{
	LuaUtils::checkValueIsTable(state, table_index);

	SubstrataLuaScript* sub_lua_script = getSubstrataLuaScript(state);

	bool pos_given = false;

	lua_pushnil(state); // Push nil as the first key
	while(lua_next(state, table_index) != 0) // Pops key, pushes next key and its value
	{
		const int value_index = lua_gettop(state);

		int key_atom = -1;
		const char* key = lua_tostringatom(state, -2, &key_atom); // Returns nullptr for a key that isn't a string.  Doesn't convert number keys, which would break lua_next.
		if(key)
		{
			if(key_atom == Atom_pos)
			{
				placement_out.pos = readPosValue(state, value_index, func_name);
				pos_given = true;
			}
			else if(key_atom == Atom_object)
			{
				placement_out.attached_ob_uid = UID((uint64)LuaUtils::getTableNumberField(state, value_index, "uid"));
			}
			else if(key_atom == Atom_offset)
				placement_out.offset = readOffsetValue(state, value_index, func_name);
			else if(!LuaParticleFunctions::readNamedParam(state, value_index, func_name, key, key_atom, params_out))
				sub_lua_script->printRateLimitedWarning(std::string(func_name) + ": unknown parameter '" + std::string(key).substr(0, 100) + "' was ignored");
		}
		else
			sub_lua_script->printRateLimitedWarning(std::string(func_name) + ": parameter table has a key that is not a string, which was ignored");

		lua_pop(state, 1); // Pop value, keep key for the next lua_next call
	}

	LuaParticleFunctions::clampParams(params_out, func_name, state);

	if(pos_given && placement_out.attached_ob_uid.valid())
		throw glare::Exception(std::string(func_name) + ": give either 'pos' or 'object', not both" + errorContextString(state));
	if(!pos_given && !placement_out.attached_ob_uid.valid())
		throw glare::Exception(std::string(func_name) + ": give either 'pos', or 'object' (with an optional 'offset')" + errorContextString(state));
}


//------------------------------------- Global functions -------------------------------------

static int emitParticles(lua_State* state)
{
	// Arg 1: params : Table.  Either pos (Vec3d) or object (an Object, with an optional object-space offset : Vec3f), plus any of the ParticleParams fields.
	// Emits a one-shot burst of particles, all born at once, which is removed when they have all died.  Returns nothing.

	LuaUtils::checkNumArgs(state, /*num_args_required*/1);

	ParticleParams params;
	ParticlePlacement placement;
	readParamsTable(state, /*table index=*/1, "emitParticles()", params, placement);

	if(params.num_particles > LuaParticleFunctions::MAX_NUM_PARTICLES_PER_BURST)
		throw glare::Exception("emitParticles(): num_particles must be at most " + toString(LuaParticleFunctions::MAX_NUM_PARTICLES_PER_BURST) + errorContextString(state));

	SubstrataLuaScript* sub_lua_script = getSubstrataLuaScript(state);

	// The script runs on the server and on clients.  So that each client shows the burst once, as for playSound():
	// * A client emits the burst itself only if its own avatar triggered the event being handled (e.g. it used the object), so the user sees it without network delay.
	// * The server broadcasts a ScriptEmitParticleBurst message holding the avatar that triggered the event (invalid for e.g. timers).  Clients emit it unless their own avatar triggered the event.
#if GUI_CLIENT
	if(sub_lua_script->calling_avatar_uid.valid() && (sub_lua_script->calling_avatar_uid == sub_lua_script->gui_client->client_avatar_uid) && sub_lua_script->gui_client->lua_script_particles)
		sub_lua_script->gui_client->lua_script_particles->emitBurst(sub_lua_script, params, placement.pos, placement.offset, placement.attached_ob_uid);
#elif SERVER
	if(!sub_lua_script->emit_particles_rate_limiter.checkAddEvent(sub_lua_script->server->getCurrentGlobalTime()))
	{
		sub_lua_script->printRateLimitedWarning("emitParticles(): called too often, no particles were emitted");
		return 0;
	}

	SocketBufferOutStream packet;
	MessageUtils::initPacket(packet, Protocol::ScriptEmitParticleBurst);
	writeToStream(placement.pos, packet);
	writeToStream(placement.offset, packet);
	writeToStream(placement.attached_ob_uid, packet);
	params.writeToStream(packet);
	writeToStream(sub_lua_script->calling_avatar_uid, packet);
	MessageUtils::updatePacketLengthField(packet);

	sub_lua_script->server->enqueuePacketToBroadcastForWorld(packet, sub_lua_script->world_state);
#endif
	return 0; // Count of returned values
}


void LuaParticleFunctions::registerGlobalFunctions(lua_State* state)
{
	lua_pushcfunction(state, emitParticles, /*debugname=*/"emitParticles"); // Push function
	lua_setglobal(state, "emitParticles"); // Pops function
}
