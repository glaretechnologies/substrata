/*=====================================================================
LuaParticleFunctions.h
----------------------
Copyright Glare Technologies Limited 2026 -
=====================================================================*/
#pragma once


struct lua_State;
struct ParticleParams;


/*=====================================================================
LuaParticleFunctions
--------------------
Lua bindings for particles: emitParticles().  The parameter table holds the fields of ParticleParams, plus where the
particles are: either pos (Vec3d), or object (an Object) with an optional object-space offset (Vec3f).

Particles only exist on the client (see gui_client/LuaScriptParticles).  The script runs on the server as well as on
clients, so that each client shows a burst once, emitParticles() works like playSound(): a client emits the burst
itself only if its own avatar triggered the event being handled, and the server broadcasts the burst to clients in a
ScriptEmitParticleBurst message, which clients ignore if their own avatar triggered the event.

Scripts can also read and set the params of particle emitter objects, with the same field names, through ob.particle_params
(see particleParamsClassIndexMetaMethod() in SubstrataLuaVM.cpp), e.g. this_object.particle_params.start_alpha = 0.5

Example script: a firework that explodes every 3 seconds above the script's object.

--lua

createTimer(function()
	emitParticles({ pos = this_object.pos + Vec3d(0, 0, 15), num_particles = 2000, velocity = Vec3f(0, 0, 0), velocity_spread = 8,
		drag = 1.5, min_life = 1, max_life = 2,
		start_emission_colour = Vec3f(1, 0.6, 0.3), end_emission_colour = Vec3f(1, 0.3, 0), start_luminance = 500000, end_luminance = 50000,
		start_radius = 0.08, end_radius = 0.02 })
end, 3, true)

A puff of grey smoke, lit by the sun and sky, that fades out as it rises:

	emitParticles({ pos = this_object.pos, num_particles = 200, velocity = Vec3f(0, 0, 1), velocity_spread = 0.3,
		buoyancy = 1.02, drag = 0.5, min_life = 2, max_life = 4, start_radius = 0.2, end_radius = 1,
		start_albedo = Vec3f(0.5, 0.5, 0.5), end_albedo = Vec3f(0.7, 0.7, 0.7), start_alpha = 0.6, end_alpha = 0,
		start_luminance = 0, end_luminance = 0 })
=====================================================================*/
namespace LuaParticleFunctions
{
	static const int MAX_NUM_PARTICLES_PER_BURST = 5000; // Particle emitter objects can have up to ParticleParams::MAX_NUM_PARTICLES.
	static const float MAX_OFFSET = 1000.f; // Max magnitude of each component of a burst's offset from its object.
	static const double MAX_POS = 1.0e9; // Max magnitude of each component of a burst position.

	// Sets emitParticles() as a global.  Only valid for per-object script VMs, as the function calls getSubstrataLuaScript().
	void registerGlobalFunctions(lua_State* state);

	// Pushes the value of the parameter with string atom key_atom (see LuaStringAtoms.h).  Returns false, pushing nothing, if there is no parameter with that atom.
	bool pushNamedParam(lua_State* state, int key_atom, const ParticleParams& p);

	// Reads the value at value_index on the stack into the parameter with string atom key_atom.  key is the parameter name, for error messages.
	// Returns false if there is no parameter with that atom.
	// Doesn't clamp the value: callers call clampParams() afterwards.  Throws glare::Exception if the value is of the wrong type or not finite.
	bool readNamedParam(lua_State* state, int value_index, const char* func_name, const char* key, int key_atom, ParticleParams& p);

	// Clamps the params to their ranges with ParticleParams::clampToRanges(), adding the Lua call stack to any error.
	void clampParams(ParticleParams& params, const char* func_name, lua_State* state);
}
