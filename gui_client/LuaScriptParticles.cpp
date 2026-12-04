/*=====================================================================
LuaScriptParticles.cpp
----------------------
Copyright Glare Technologies Limited 2026 -
=====================================================================*/
#include "LuaScriptParticles.h"


#include "GUIClient.h"
#include "ModelLoading.h"
#include "WorldState.h"
#include "../shared/SubstrataLuaScript.h"
#include "../shared/WorldObject.h"
#include "../shared/WorldStateLock.h"
#include <opengl/OpenGLEngine.h>
#include <opengl/ParticleRenderer.h>
#include <graphics/SRGBUtils.h>
#include <utils/Clock.h>
#include <utils/Exception.h>
#include <utils/StringUtils.h>
#include <cassert>


// Tells thread-safety analysis that world_state->mutex is held, given a lock on it.
static inline void assertHoldsWorldStateMutex(WorldState* world_state, [[maybe_unused]] const WorldStateLock& world_state_lock) ASSERT_CAPABILITY(world_state->mutex)
{
	assert(&world_state_lock.getMutex() == &world_state->mutex);
}


ParticleEmitterSettings LuaScriptParticles::makeEmitterSettings(const ParticleParams& params, const Vec3d& pos, bool burst)
{
	ParticleEmitterSettings settings;
	settings.num_particles = params.num_particles;
	settings.emitter_pos_ws = pos.toVec4fPoint();
	settings.emit_radius = params.emit_radius;
	settings.initial_vel_ws = Vec4f(params.velocity.x, params.velocity.y, params.velocity.z, 0);
	settings.vel_spread = params.velocity_spread;
	settings.accel_ws = Vec4f(0, 0, params.verticalAcceleration(), 0);
	settings.drag = params.drag;
	// Scripts and the object editor may set min_life above max_life, if only for a moment while changing both.  Sort them, so that a burst isn't removed before its longest-lived particle has died.
	settings.min_life = myMin(params.min_life, params.max_life);
	settings.max_life = myMax(params.min_life, params.max_life);
	settings.start_radius = params.start_radius;
	settings.end_radius = params.end_radius;
	// Converted the same way ModelLoading converts a WorldMaterial to an OpenGLMaterial.  The params have already been clamped to their ranges.
	settings.start_albedo   = toLinearSRGB(Colour3f(params.start_albedo.x, params.start_albedo.y, params.start_albedo.z));
	settings.end_albedo     = toLinearSRGB(Colour3f(params.end_albedo.x,   params.end_albedo.y,   params.end_albedo.z));
	settings.start_alpha    = params.start_alpha;
	settings.end_alpha      = params.end_alpha;
	settings.start_emission = toLinearSRGB(Colour3f(params.start_emission_colour.x, params.start_emission_colour.y, params.start_emission_colour.z)) * ModelLoading::emissionScaleForLuminance(params.start_luminance);
	settings.end_emission   = toLinearSRGB(Colour3f(params.end_emission_colour.x,   params.end_emission_colour.y,   params.end_emission_colour.z))   * ModelLoading::emissionScaleForLuminance(params.end_luminance);
	settings.burst = burst;
	return settings;
}


LuaScriptParticles::LuaScriptParticles(GUIClient* gui_client_)
:	gui_client(gui_client_)
{}


LuaScriptParticles::~LuaScriptParticles()
{
	removeAllEmitters();
}


ParticleRenderer& LuaScriptParticles::renderer()
{
	return gui_client->opengl_engine->getParticleRenderer();
}


bool LuaScriptParticles::totalParticleLimitReached(int num_new_particles)
{
	return renderer().numParticles() + (uint64)num_new_particles > MAX_TOTAL_NUM_SCRIPT_PARTICLES;
}


bool LuaScriptParticles::totalParticleLimitReached(SubstrataLuaScript* sub_lua_script, int num_new_particles, const char* func_name)
{
	if(totalParticleLimitReached(num_new_particles))
	{
		sub_lua_script->printRateLimitedWarning(std::string(func_name) + ": too many particles in the world already (max " + toString(MAX_TOTAL_NUM_SCRIPT_PARTICLES) + "), no particles were added");
		return true;
	}
	return false;
}


bool LuaScriptParticles::getAttachedPos(UID ob_uid, const Vec3f& offset, WorldStateLock& world_state_lock, Vec3d& pos_out)
{
	WorldState* world_state = gui_client->world_state.ptr();
	if(!world_state)
		return false;
	assertHoldsWorldStateMutex(world_state, world_state_lock);

	auto res = world_state->objects.find(ob_uid);
	if(res == world_state->objects.end())
		return false;

	const WorldObject* ob = res.getValue().ptr();

	// The OpenGL object's transform, when there is one, includes the interpolation and physics smoothing the object is drawn with.
	const Matrix4f ob_to_world = ob->opengl_engine_ob.nonNull() ? ob->opengl_engine_ob->ob_to_world_matrix : obToWorldMatrix(*ob);
	const Vec4f pos = ob_to_world * Vec4f(offset.x, offset.y, offset.z, 1);
	pos_out = Vec3d(pos.x[0], pos.x[1], pos.x[2]);
	return true;
}


void LuaScriptParticles::emitBurst(SubstrataLuaScript* sub_lua_script, const ParticleParams& params, const Vec3d& pos, const Vec3f& offset, UID attached_ob_uid)
{
	if(!sub_lua_script->emit_particles_rate_limiter.checkAddEvent(Clock::getCurTimeRealSec()))
	{
		sub_lua_script->printRateLimitedWarning("emitParticles(): called too often, no particles were emitted");
		return;
	}

	Vec3d burst_pos = pos;
	if(attached_ob_uid.valid())
	{
		if(!sub_lua_script->cur_world_state_lock)
			throw glare::Exception("Internal error: didn't hold world state lock");
		if(!getAttachedPos(attached_ob_uid, offset, *sub_lua_script->cur_world_state_lock, burst_pos))
			throw glare::Exception("emitParticles(): no object with UID " + attached_ob_uid.toString());
	}

	if(totalParticleLimitReached(sub_lua_script, params.num_particles, "emitParticles()"))
		return;

	addBurst(params, burst_pos);
}


void LuaScriptParticles::addBurst(const ParticleParams& params, const Vec3d& pos)
{
	ParticleEmitterSettings settings = makeEmitterSettings(params, pos, /*burst=*/true);

	// A burst is short-lived, so if its texture isn't loaded yet, it is drawn without it rather than waiting.  Later bursts get the texture once it has loaded.
	settings.texture = gui_client->getOrStartLoadingParticleTexture(params.texture_url, pos, /*ob_uid=*/UID::invalidUID());

	bursts.push_back(renderer().addEmitter(settings)); // ParticleRenderer removes the burst when its particles have died.
}


void LuaScriptParticles::emitBurstFromServer(const ParticleParams& params, const Vec3d& pos, const Vec3f& offset, UID attached_ob_uid, WorldStateLock& world_state_lock)
{
	Vec3d burst_pos = pos;
	if(attached_ob_uid.valid())
		if(!getAttachedPos(attached_ob_uid, offset, world_state_lock, burst_pos))
			return; // The object may not have been sent to this client, e.g. if it's far away.

	if(totalParticleLimitReached(params.num_particles))
		return;

	addBurst(params, burst_pos);
}


void LuaScriptParticles::removeAllEmitters()
{
	if(gui_client->opengl_engine)
	{
		for(size_t i=0; i<bursts.size(); ++i)
			renderer().removeEmitter(bursts[i]); // Returns false, harmlessly, for bursts that have already finished.
	}
	bursts.clear();
}


void LuaScriptParticles::think()
{
	// Drop bursts that ParticleRenderer has removed, so that their GPU buffers are freed and bursts stays small.
	for(size_t i=0; i<bursts.size(); )
	{
		if(bursts[i]->removed)
		{
			bursts[i] = bursts.back();
			bursts.pop_back();
		}
		else
			++i;
	}
}
