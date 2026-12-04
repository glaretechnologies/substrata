/*=====================================================================
ParticleParams.h
----------------
Copyright Glare Technologies Limited 2026 -
=====================================================================*/
#pragma once


#include "URLString.h"
#include <utils/ThreadSafeRefCounted.h>
#include <maths/vec3.h>
#include <utils/string_view.h>
#include <string>
class RandomAccessOutStream;
class RandomAccessInStream;
class ResourceManager;
namespace pugi { class xml_node; }


/*=====================================================================
ParticleParams
--------------
Describes a particle emitter: how many particles it has, how they move, and how they look.  Not where the emitter is,
which the owner of the emitter holds separately.

Like WorldMaterial, this is the user-facing description: colours are non-linear sRGB in [0, 1], and luminance is in
nits (cd/m^2).  The client converts it to a ParticleEmitterSettings for ParticleRenderer, see LuaScriptParticles.

Scripts set it with emitParticles() (see LuaParticleFunctions), and the server sends it to clients in
ScriptEmitParticleBurst messages.  Particle emitter objects hold it in WorldObject::particle_params.
=====================================================================*/
struct ParticleParams
{
	ParticleParams();

	bool operator == (const ParticleParams& other) const;
	bool operator != (const ParticleParams& other) const { return !(*this == other); }

	// Max num_particles per emitter object or burst.  clampToRanges() clamps to it by default.  Precipitation has its own limit, see WorldSettings.
	static constexpr int MAX_NUM_PARTICLES = 10000;

	// Clamps every value to its allowed range, with num_particles clamped to [1, max_num_particles].  Throws glare::Exception, with a message
	// starting with error_prefix, if a value isn't finite, as there is no sensible value to clamp those to.
	void clampToRanges(string_view error_prefix, int max_num_particles = MAX_NUM_PARTICLES);

	// Written with a version and a length prefix, like WorldMaterial, so fields can be added at the end later: older readers skip over fields they don't know about.
	void writeToStream(RandomAccessOutStream& stream) const;

	// Clamps the values with clampToRanges(), passing max_num_particles.  Throws glare::Exception if a value isn't finite, or the length prefix is invalid.
	void readFromStream(RandomAccessInStream& stream, int max_num_particles = MAX_NUM_PARTICLES);

	// Returns a <particle_params> element, with a child element per field.
	std::string serialiseToXML(int tab_depth) const;

	// Reads a <particle_params> element.  Fields with no element get their default values.  Clamps the values with clampToRanges().
	// Throws glare::Exception if a value can't be parsed or isn't finite.
	static ParticleParams loadFromXMLElem(pugi::xml_node elem);

	std::string serialiseToJSON() const; // Serialise to a compact JSON object (mirrors serialiseToXML).

	// If texture_url is a path to a local file, replaces it with the URL of that file as a resource, as WorldMaterial::convertLocalPathsToURLS() does.
	void convertLocalPathsToURLS(ResourceManager& resource_manager);

	// World-space vertical acceleration of a particle in m/s^2, from gravity and buoyancy.
	float verticalAcceleration() const { return 9.81f * (buoyancy - 1.f); }

	int num_particles; // Fixed when an emitter is created.
	float emit_radius; // Particles are born uniformly inside a ball of this radius around the emitter position.
	Vec3f velocity; // m/s.  In world space for script emitters, also those attached to an object.  In object space for particle emitter objects, so it turns with the object.
	float velocity_spread; // Each particle's velocity gets an approximately Gaussian random offset, with standard deviation velocity_spread per component.
	// Upward force on a particle, as a multiple of its weight.  Gravity always applies, so 0 falls freely (sparks, debris, snow, with drag setting how fast),
	// 1 is neutrally buoyant, and above 1 rises (smoke, steam, flames).  See verticalAcceleration().
	float buoyancy;
	float drag; // Fraction of speed lost per second.
	float min_life, max_life; // s.  Each particle's lifetime is drawn uniformly from this range.
	float start_radius, end_radius; // World-space particle radius at birth and at death.

	// The particle's material at birth and at death, interpolated over its life.
	// albedo is lit by the sun and sky, and alpha is its opacity.  The emission is added whatever the opacity, so
	// particles with zero alpha only add light, like sparks and fire, and particles with alpha occlude, like smoke and snow.
	Vec3f start_albedo, end_albedo;
	float start_alpha, end_alpha;
	Vec3f start_emission_colour, end_emission_colour;
	float start_luminance, end_luminance;

	// If non-empty, the URL of an image each particle is drawn as, instead of a soft round blob.  The image's alpha gives the
	// particle's shape, and its colour multiplies the albedo and the emission colour.  Clients that haven't loaded the image yet
	// draw blobs until they have.
	URLString texture_url;
};


class SharedParticleParams : public ThreadSafeRefCounted
{
public:
	ParticleParams params;
};
