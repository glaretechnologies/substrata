/*=====================================================================
ParticleParams.cpp
------------------
Copyright Glare Technologies Limited 2026 -
=====================================================================*/
#include "ParticleParams.h"


#include "ResourceManager.h"
#include "WorldObject.h"
#include <utils/Exception.h>
#include <utils/FileChecksum.h>
#include <utils/FileUtils.h>
#include <utils/RandomAccessInStream.h>
#include <utils/RandomAccessOutStream.h>
#include <utils/StringUtils.h>
#include <utils/XMLWriteUtils.h>
#include <utils/XMLParseUtils.h>
#include <utils/JSONWriteUtils.h>
#include <maths/mathstypes.h>
#include <pugixml.hpp>
#include <cstring>
#include <string>


ParticleParams::ParticleParams()
:	num_particles(1000),
	emit_radius(0.1f),
	velocity(0, 0, 2.f),
	velocity_spread(0.5f),
	buoyancy(0.f),
	drag(0.2f),
	min_life(1.f),
	max_life(3.f),
	start_radius(0.05f),
	end_radius(0.2f),
	start_albedo(0.8f, 0.8f, 0.8f),
	end_albedo(0.8f, 0.8f, 0.8f),
	start_alpha(0.f), // A hot spark that reddens as it fades out: emission only.
	end_alpha(0.f),
	start_emission_colour(1.f, 0.73f, 0.39f),
	end_emission_colour(1.f, 0.35f, 0.2f),
	start_luminance(300000.f),
	end_luminance(0.f)
{}


bool ParticleParams::operator == (const ParticleParams& other) const
{
	return
		num_particles         == other.num_particles &&
		emit_radius           == other.emit_radius &&
		velocity              == other.velocity &&
		velocity_spread       == other.velocity_spread &&
		buoyancy              == other.buoyancy &&
		drag                  == other.drag &&
		min_life              == other.min_life &&
		max_life              == other.max_life &&
		start_radius          == other.start_radius &&
		end_radius            == other.end_radius &&
		start_albedo          == other.start_albedo &&
		end_albedo            == other.end_albedo &&
		start_alpha           == other.start_alpha &&
		end_alpha             == other.end_alpha &&
		start_emission_colour == other.start_emission_colour &&
		end_emission_colour   == other.end_emission_colour &&
		start_luminance       == other.start_luminance &&
		end_luminance         == other.end_luminance &&
		texture_url           == other.texture_url;
}


static float clampValue(float x, float min_val, float max_val, const char* name, string_view error_prefix)
{
	if(!isFinite(x))
		throw glare::Exception(toString(error_prefix) + ": '" + name + "' must be finite");
	return myClamp(x, min_val, max_val);
}


static Vec3f clampValue(const Vec3f& v, float min_val, float max_val, const char* name, string_view error_prefix)
{
	return Vec3f(
		clampValue(v.x, min_val, max_val, name, error_prefix),
		clampValue(v.y, min_val, max_val, name, error_prefix),
		clampValue(v.z, min_val, max_val, name, error_prefix)
	);
}


void ParticleParams::clampToRanges(string_view error_prefix, int max_num_particles)
{
	num_particles         = myClamp(num_particles, 1, max_num_particles);
	emit_radius           = clampValue(emit_radius,           0.f,     100.f,  "emit_radius",           error_prefix);
	velocity              = clampValue(velocity,              -1000.f, 1000.f, "velocity",              error_prefix);
	velocity_spread       = clampValue(velocity_spread,       0.f,     1000.f, "velocity_spread",       error_prefix);
	buoyancy              = clampValue(buoyancy,              0.f,     2.f,    "buoyancy",              error_prefix);
	drag                  = clampValue(drag,                  0.f,     100.f,  "drag",                  error_prefix);
	min_life              = clampValue(min_life,              0.01f,   60.f,   "min_life",              error_prefix);
	max_life              = clampValue(max_life,              0.01f,   60.f,   "max_life",              error_prefix);
	start_radius          = clampValue(start_radius,          0.f,     100.f,  "start_radius",          error_prefix);
	end_radius            = clampValue(end_radius,            0.f,     100.f,  "end_radius",            error_prefix);
	start_albedo          = clampValue(start_albedo,          0.f,     1.f,    "start_albedo",          error_prefix);
	end_albedo            = clampValue(end_albedo,            0.f,     1.f,    "end_albedo",            error_prefix);
	start_alpha           = clampValue(start_alpha,           0.f,     1.f,    "start_alpha",           error_prefix);
	end_alpha             = clampValue(end_alpha,             0.f,     1.f,    "end_alpha",             error_prefix);
	start_emission_colour = clampValue(start_emission_colour, 0.f,     1.f,    "start_emission_colour", error_prefix);
	end_emission_colour   = clampValue(end_emission_colour,   0.f,     1.f,    "end_emission_colour",   error_prefix);
	start_luminance       = clampValue(start_luminance,       0.f,     1.0e8f, "start_luminance",       error_prefix); // Max is the same as the luminance spin box maximum in the material editor.
	end_luminance         = clampValue(end_luminance,         0.f,     1.0e8f, "end_luminance",         error_prefix);
}


static const uint32 PARTICLE_PARAMS_SERIALISATION_VERSION = 2; // Version 2 added texture_url.


void ParticleParams::writeToStream(RandomAccessOutStream& stream) const
{
	// Write with a length prefix, by writing the data, then going back and writing the length of the data we wrote.
	const size_t initial_write_index = stream.getWriteIndex();

	stream.writeUInt32(PARTICLE_PARAMS_SERIALISATION_VERSION);
	stream.writeUInt32(0); // Size of buffer will be written here later

	// The Vec3f writes are qualified with ::, as the unqualified name would find this member function.
	stream.writeInt32(num_particles);
	stream.writeFloat(emit_radius);
	::writeToStream(velocity, stream);
	stream.writeFloat(velocity_spread);
	stream.writeFloat(buoyancy);
	stream.writeFloat(drag);
	stream.writeFloat(min_life);
	stream.writeFloat(max_life);
	stream.writeFloat(start_radius);
	stream.writeFloat(end_radius);
	::writeToStream(start_albedo, stream);
	::writeToStream(end_albedo, stream);
	stream.writeFloat(start_alpha);
	stream.writeFloat(end_alpha);
	::writeToStream(start_emission_colour, stream);
	::writeToStream(end_emission_colour, stream);
	stream.writeFloat(start_luminance);
	stream.writeFloat(end_luminance);
	stream.writeStringLengthFirst(texture_url);

	// Go back and write size of buffer to buffer size field
	const uint32 buffer_size = (uint32)(stream.getWriteIndex() - initial_write_index);
	std::memcpy(stream.getWritePtrAtIndex(initial_write_index + sizeof(uint32)), &buffer_size, sizeof(uint32));
}


void ParticleParams::readFromStream(RandomAccessInStream& stream, int max_num_particles)
{
	const size_t initial_read_index = stream.getReadIndex();

	const uint32 version = stream.readUInt32(); // Later versions only add fields at the end, which the length prefix lets us skip.
	const uint32 buffer_size = stream.readUInt32();
	if(buffer_size < 8 || buffer_size > 65536)
		throw glare::Exception("ParticleParams::readFromStream: invalid buffer_size " + toString(buffer_size));

	num_particles = stream.readInt32();
	emit_radius = stream.readFloat();
	velocity = readVec3FromStream<float>(stream);
	velocity_spread = stream.readFloat();
	buoyancy = stream.readFloat();
	drag = stream.readFloat();
	min_life = stream.readFloat();
	max_life = stream.readFloat();
	start_radius = stream.readFloat();
	end_radius = stream.readFloat();
	start_albedo = readVec3FromStream<float>(stream);
	end_albedo = readVec3FromStream<float>(stream);
	start_alpha = stream.readFloat();
	end_alpha = stream.readFloat();
	start_emission_colour = readVec3FromStream<float>(stream);
	end_emission_colour = readVec3FromStream<float>(stream);
	start_luminance = stream.readFloat();
	end_luminance = stream.readFloat();
	if(version >= 2)
		texture_url = stream.readStringLengthFirst(WorldObject::MAX_URL_SIZE);
	else
		texture_url.clear();

	// Discard any remaining unread data, from fields added in later versions.
	const size_t read_B = stream.getReadIndex() - initial_read_index; // Number of bytes we have read so far
	if(read_B > (size_t)buffer_size)
		throw glare::Exception("ParticleParams::readFromStream: buffer_size was too small");
	stream.advanceReadIndex((size_t)buffer_size - read_B);

	clampToRanges("ParticleParams", max_num_particles);
}


std::string ParticleParams::serialiseToXML(int tab_depth) const
{
	std::string s;
	s += std::string(tab_depth, '\t') + "<particle_params>\n";

	XMLWriteUtils::writeInt32ToXML(s, "num_particles",         num_particles,         tab_depth + 1);
	XMLWriteUtils::writeFloatToXML(s, "emit_radius",           emit_radius,           tab_depth + 1);
	XMLWriteUtils::writeVec3ToXML (s, "velocity",              velocity,              tab_depth + 1);
	XMLWriteUtils::writeFloatToXML(s, "velocity_spread",       velocity_spread,       tab_depth + 1);
	XMLWriteUtils::writeFloatToXML(s, "buoyancy",              buoyancy,              tab_depth + 1);
	XMLWriteUtils::writeFloatToXML(s, "drag",                  drag,                  tab_depth + 1);
	XMLWriteUtils::writeFloatToXML(s, "min_life",              min_life,              tab_depth + 1);
	XMLWriteUtils::writeFloatToXML(s, "max_life",              max_life,              tab_depth + 1);
	XMLWriteUtils::writeFloatToXML(s, "start_radius",          start_radius,          tab_depth + 1);
	XMLWriteUtils::writeFloatToXML(s, "end_radius",            end_radius,            tab_depth + 1);
	XMLWriteUtils::writeVec3ToXML (s, "start_albedo",          start_albedo,          tab_depth + 1);
	XMLWriteUtils::writeVec3ToXML (s, "end_albedo",            end_albedo,            tab_depth + 1);
	XMLWriteUtils::writeFloatToXML(s, "start_alpha",           start_alpha,           tab_depth + 1);
	XMLWriteUtils::writeFloatToXML(s, "end_alpha",             end_alpha,             tab_depth + 1);
	XMLWriteUtils::writeVec3ToXML (s, "start_emission_colour", start_emission_colour, tab_depth + 1);
	XMLWriteUtils::writeVec3ToXML (s, "end_emission_colour",   end_emission_colour,   tab_depth + 1);
	XMLWriteUtils::writeFloatToXML(s, "start_luminance",       start_luminance,       tab_depth + 1);
	XMLWriteUtils::writeFloatToXML(s, "end_luminance",         end_luminance,         tab_depth + 1);
	if(!texture_url.empty())
		XMLWriteUtils::writeStringElemToXML(s, "texture_url",  texture_url,           tab_depth + 1);

	s += std::string(tab_depth, '\t') + "</particle_params>\n";
	return s;
}


ParticleParams ParticleParams::loadFromXMLElem(pugi::xml_node elem)
{
	const ParticleParams d; // Defaults
	ParticleParams p;
	p.num_particles         = XMLParseUtils::parseIntWithDefault  (elem, "num_particles",         d.num_particles);
	p.emit_radius           = XMLParseUtils::parseFloatWithDefault(elem, "emit_radius",           d.emit_radius);
	p.velocity              = XMLParseUtils::parseVec3fWithDefault(elem, "velocity",              d.velocity);
	p.velocity_spread       = XMLParseUtils::parseFloatWithDefault(elem, "velocity_spread",       d.velocity_spread);
	p.buoyancy              = XMLParseUtils::parseFloatWithDefault(elem, "buoyancy",              d.buoyancy);
	p.drag                  = XMLParseUtils::parseFloatWithDefault(elem, "drag",                  d.drag);
	p.min_life              = XMLParseUtils::parseFloatWithDefault(elem, "min_life",              d.min_life);
	p.max_life              = XMLParseUtils::parseFloatWithDefault(elem, "max_life",              d.max_life);
	p.start_radius          = XMLParseUtils::parseFloatWithDefault(elem, "start_radius",          d.start_radius);
	p.end_radius            = XMLParseUtils::parseFloatWithDefault(elem, "end_radius",            d.end_radius);
	p.start_albedo          = XMLParseUtils::parseVec3fWithDefault(elem, "start_albedo",          d.start_albedo);
	p.end_albedo            = XMLParseUtils::parseVec3fWithDefault(elem, "end_albedo",            d.end_albedo);
	p.start_alpha           = XMLParseUtils::parseFloatWithDefault(elem, "start_alpha",           d.start_alpha);
	p.end_alpha             = XMLParseUtils::parseFloatWithDefault(elem, "end_alpha",             d.end_alpha);
	p.start_emission_colour = XMLParseUtils::parseVec3fWithDefault(elem, "start_emission_colour", d.start_emission_colour);
	p.end_emission_colour   = XMLParseUtils::parseVec3fWithDefault(elem, "end_emission_colour",   d.end_emission_colour);
	p.start_luminance       = XMLParseUtils::parseFloatWithDefault(elem, "start_luminance",       d.start_luminance);
	p.end_luminance         = XMLParseUtils::parseFloatWithDefault(elem, "end_luminance",         d.end_luminance);
	p.texture_url           = XMLParseUtils::parseStringWithDefault(elem, "texture_url",          "");

	p.clampToRanges("ParticleParams XML");
	return p;
}


std::string ParticleParams::serialiseToJSON() const
{
	std::string s;
	s.reserve(1024);
	s += "{";

	JSONWriteUtils::writeInt32ToJSON(s, "num_particles",         num_particles);
	JSONWriteUtils::writeFloatToJSON(s, "emit_radius",           emit_radius);
	JSONWriteUtils::writeVec3ToJSON (s, "velocity",              velocity);
	JSONWriteUtils::writeFloatToJSON(s, "velocity_spread",       velocity_spread);
	JSONWriteUtils::writeFloatToJSON(s, "buoyancy",              buoyancy);
	JSONWriteUtils::writeFloatToJSON(s, "drag",                  drag);
	JSONWriteUtils::writeFloatToJSON(s, "min_life",              min_life);
	JSONWriteUtils::writeFloatToJSON(s, "max_life",              max_life);
	JSONWriteUtils::writeFloatToJSON(s, "start_radius",          start_radius);
	JSONWriteUtils::writeFloatToJSON(s, "end_radius",            end_radius);
	JSONWriteUtils::writeVec3ToJSON (s, "start_albedo",          start_albedo);
	JSONWriteUtils::writeVec3ToJSON (s, "end_albedo",            end_albedo);
	JSONWriteUtils::writeFloatToJSON(s, "start_alpha",           start_alpha);
	JSONWriteUtils::writeFloatToJSON(s, "end_alpha",             end_alpha);
	JSONWriteUtils::writeVec3ToJSON (s, "start_emission_colour", start_emission_colour);
	JSONWriteUtils::writeVec3ToJSON (s, "end_emission_colour",   end_emission_colour);
	JSONWriteUtils::writeFloatToJSON(s, "start_luminance",       start_luminance);
	JSONWriteUtils::writeFloatToJSON(s, "end_luminance",         end_luminance);
	JSONWriteUtils::writeStringToJSON(s, "texture_url",          texture_url);

	s.back() = '}'; // Replace the trailing comma.
	return s;
}


void ParticleParams::convertLocalPathsToURLS(ResourceManager& resource_manager)
{
	if(!texture_url.empty() && FileUtils::fileExists(texture_url)) // If the URL is a local path:
		texture_url = resource_manager.URLForPathAndHash(toStdString(texture_url), FileChecksum::fileChecksum(texture_url));
}
