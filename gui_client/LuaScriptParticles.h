/*=====================================================================
LuaScriptParticles.h
--------------------
Copyright Glare Technologies Limited 2026 -
=====================================================================*/
#pragma once


#include "../shared/ParticleParams.h"
#include "../shared/UID.h"
#include <maths/vec3.h>
#include <utils/RefCounted.h>
#include <utils/Reference.h>
#include <vector>


class GUIClient;
class ParticleRenderer;
class ParticleEmitter;
struct ParticleEmitterSettings;
class SubstrataLuaScript;
class WorldStateLock;


/*=====================================================================
LuaScriptParticles
------------------
Fires the one-shot particle bursts Lua scripts emit on the client, either from the client's copy of a script or sent
by the server.  See shared/LuaParticleFunctions.h for the Lua side.

A burst attached to an object starts at the object's OpenGL transform, so that it matches interpolated and
physics-driven motion.

Bursts are fire-and-forget: ParticleRenderer removes each one itself once its particles have died, and they aren't
removed with the script that emitted them, so that e.g. an object can explode and delete itself.  References to them
are kept only so that removeAllEmitters() can remove bursts still running when the world is left, and are dropped by
think() once the renderer has removed the burst.
=====================================================================*/
class LuaScriptParticles : public RefCounted
{
public:
	LuaScriptParticles(GUIClient* gui_client);
	~LuaScriptParticles();

	// Particles in the particle renderer, from all sources.  Over this, emitParticles() does nothing, with a warning.
	static constexpr uint64 MAX_TOTAL_NUM_SCRIPT_PARTICLES = 200000;

	// Fires a one-shot burst from the client's copy of a script, at pos, or at the attached object's current position plus offset if attached_ob_uid is valid.
	// Does nothing, with a warning, if the script is over its burst rate limit or the total particle limit has been reached.
	// Throws glare::Exception if the attached object doesn't exist.
	void emitBurst(SubstrataLuaScript* sub_lua_script, const ParticleParams& params, const Vec3d& pos, const Vec3f& offset, UID attached_ob_uid);

	// Fires a one-shot burst sent by the server in a ScriptEmitParticleBurst message.  Placed as for emitBurst().
	// Does nothing if the attached object doesn't exist on this client, or the total particle limit has been reached.
	void emitBurstFromServer(const ParticleParams& params, const Vec3d& pos, const Vec3f& offset, UID attached_ob_uid, WorldStateLock& world_state_lock);

	void removeAllEmitters(); // Removes running bursts.

	// Drops references to bursts that ParticleRenderer has removed, so their GPU buffers are freed.
	void think();

	// Converts params to the ParticleRenderer's settings for an emitter at pos.  Also used for particle emitter objects, see GUIClient::updateParticleEmitterForObject().
	// Leaves the texture null: the caller sets it, as it may need loading first - see GUIClient::getOrStartLoadingParticleTexture().
	static ParticleEmitterSettings makeEmitterSettings(const ParticleParams& params, const Vec3d& pos, bool burst);

private:
	ParticleRenderer& renderer();
	bool totalParticleLimitReached(int num_new_particles);
	bool totalParticleLimitReached(SubstrataLuaScript* sub_lua_script, int num_new_particles, const char* func_name); // Prints a warning if the limit is reached.
	bool getAttachedPos(UID ob_uid, const Vec3f& offset, WorldStateLock& world_state_lock, Vec3d& pos_out); // Returns false if the object doesn't exist.
	void addBurst(const ParticleParams& params, const Vec3d& pos); // Adds a burst emitter at pos, with its texture if that has loaded.

	GUIClient* gui_client;
	std::vector<Reference<ParticleEmitter>> bursts; // Bursts that may still be running.
};
typedef Reference<LuaScriptParticles> LuaScriptParticlesRef;
