/*=====================================================================
URLUtils.h
----------
Copyright Glare Technologies Limited 2026 -
=====================================================================*/
#pragma once


#include "URLString.h"
namespace glare { class ArenaAllocator; }
class Parser;


namespace URLUtils
{

URLString makeOptimisedMeshURL(const URLString& base_model_url, int model_min_lod_level, int lod_level, bool get_optimised_mesh, int opt_mesh_version, glare::ArenaAllocator* arena_allocator);


// Parse world name from request URL path
std::string parseAndUnescapeWorldName(Parser& parser);

// The first slash is not escaped, as it separates the username from the (optional) personal world name, 
// e.g. "theuser/bangers&mash" is escaped to "theuser/bangers%26mash"
std::string URLEscapeWorldName(const std::string& world_name);


// Make a URL like "https://substrata.info/visit" (if worldname is empty) or
// "https://substrata.info/visit/theuser/cool+world" (if worldname is not empty)
std::string makeWebClientURL(bool tls, const std::string& hostname, const std::string& world_name);

// Make a URL like "sub://substrata.info/theuser/cool+world"
std::string makeNativeURL(const std::string& hostname, const std::string& world_name);

void test();

} // end namespace URLUtils
