/*=====================================================================
URLUtils.cpp
------------
Copyright Glare Technologies Limited 2026 -
=====================================================================*/
#include "URLUtils.h"


#include "STLArenaAllocator.h"
#include "webserver/Escaping.h"
#include "utils/Parser.h"
#include "utils/RuntimeCheck.h"


namespace URLUtils
{


// Converts something like
// 
// base_34345436654.bmesh 
// to
// base_34345436654_lod2_opt3.bmesh
// 
// with minimal allocations.
URLString makeOptimisedMeshURL(const URLString& base_model_url, int model_min_lod_level, int lod_level, bool get_optimised_mesh, int opt_mesh_version, glare::ArenaAllocator* arena_allocator)
{
	assert(model_min_lod_level == -1 || model_min_lod_level == 0);
	assert(lod_level >= model_min_lod_level);

	glare::STLArenaAllocator<char> stl_arena_allocator(arena_allocator);
	URLString new_url(stl_arena_allocator);

	new_url.reserve(base_model_url.size() + 16);

	// Assign part of URL before last dot to new_url (or whole thing if no dot)
	const std::string::size_type dot_index = base_model_url.find_last_of('.');
	new_url.assign(base_model_url, /*subpos=*/0, /*count=*/dot_index);

	if(lod_level > model_min_lod_level)
	{
		new_url += "_lod";
		new_url.push_back('0' + (char)myMin(lod_level, 9));
	}

	if(get_optimised_mesh)
	{
		new_url += "_opt";
		if(opt_mesh_version >= 0 && opt_mesh_version <= 9)
			new_url.push_back('0' + (char)opt_mesh_version);
		else if(opt_mesh_version >= 10 && opt_mesh_version <= 99)
		{
			new_url.push_back('0' + (char)(opt_mesh_version / 10));
			new_url.push_back('0' + (char)(opt_mesh_version % 10));
		}
		else
			new_url += toString(opt_mesh_version);
	}
	new_url += ".bmesh"; // Optimised models are always saved in BatchedMesh (bmesh) format.
	return new_url;
}


// Parse world name from request URL path
std::string parseAndUnescapeWorldName(Parser& parser)
{
	int num_slashes_parsed = 0;
	const size_t startpos = parser.currentPos();
	while(parser.notEOF() && (
		::isAlphaNumeric(parser.current()) || 
		parser.current() == '$' || // Allow characters that can be present unescaped in a URL, see web::Escaping::URLEscape()
		parser.current() == '-' ||
		parser.current() == '_' ||
		parser.current() == '.' ||
		parser.current() == '!' ||
		parser.current() == '*' ||
		parser.current() == '\'' ||
		parser.current() == '(' ||
		parser.current() == ')' ||
		parser.current() == ',' ||
		parser.current() == '+' || // spaces are encoded as '+'
		parser.current() == '%' || // Allow the escape encoding
		(parser.current() == '/' && num_slashes_parsed == 0) // Allow the first slash only
		)
	)
	{
		if(parser.current() == '/')
			num_slashes_parsed++;
		parser.advance();
	}
	runtimeCheck((startpos <= parser.getTextSize()) && (parser.currentPos() >= startpos) && (parser.currentPos() <= parser.getTextSize()));
	const std::string world_name(parser.getText() + startpos, parser.currentPos() - startpos);
	return web::Escaping::URLUnescape(world_name);
}


// The first slash is not escaped, as it separates the username from the (optional) personal world name, 
// e.g. "theuser/bangers&mash" is escaped to "theuser/bangers%26mash"
std::string URLEscapeWorldName(const std::string& world_name)
{
	// Find first slash
	std::size_t slash_pos = world_name.find_first_of('/');
	if(slash_pos == std::string::npos)
		return web::Escaping::URLEscape(world_name);
	else
	{
		std::string res = web::Escaping::URLEscape(world_name.substr(0, slash_pos)) + "/";
		if(slash_pos + 1 < world_name.size())
			res += web::Escaping::URLEscape(world_name.substr(slash_pos + 1));
		return res;
	}
}


std::string makeWebClientURL(bool tls, const std::string& hostname, const std::string& world_name)
{
	std::string url = tls ? "https://" : "http://";
	url += hostname;
	url += "/visit";

	// Append world if != empty string.
	if(!world_name.empty())
	{
		url += "/";
		url += URLUtils::URLEscapeWorldName(world_name);
	}

	return url;
}


std::string makeNativeURL(const std::string& hostname, const std::string& world_name)
{
	return "sub://" + hostname + "/" + URLUtils::URLEscapeWorldName(world_name);
}


} // end namespace URLUtils


#if BUILD_TESTS


#include <utils/TestUtils.h>


static void testParseAndUnescapeWorldName(const std::string& path, const std::string& expected_world_name)
{
	Parser parser(path);
	const std::string world_name = URLUtils::parseAndUnescapeWorldName(parser);
	testEqual(world_name, expected_world_name);
}


void URLUtils::test()
{
	//----------------------- Test URLEscapeWorldName -------------------------
	testAssert(URLEscapeWorldName("") == "");
	testAssert(URLEscapeWorldName("abc") == "abc");
	testAssert(URLEscapeWorldName("a?b") == "a%3Fb");
	testAssert(URLEscapeWorldName("a b") == "a+b"); // space is encoded with '+'
	testAssert(URLEscapeWorldName("a?b/cd") == "a%3Fb/cd");
	testAssert(URLEscapeWorldName("a?b/c?d") == "a%3Fb/c%3Fd"); // first slash is not escaped
	testAssert(URLEscapeWorldName("a?b/cd/zz") == "a%3Fb/cd%2Fzz"); // Subsequent slashes are escaped
	testAssert(URLEscapeWorldName("a?b/") == "a%3Fb/"); // check with no string after slash

	//------------------------ Test parseAndUnescapeWorldName ----------------------------
	testParseAndUnescapeWorldName("", "");
	testParseAndUnescapeWorldName("abc", "abc");
	testParseAndUnescapeWorldName("ab/cd", "ab/cd");
	testParseAndUnescapeWorldName("ab/cd/ef", "ab/cd"); // second slash stops the parsing
	testParseAndUnescapeWorldName("a+b", "a b");
	testParseAndUnescapeWorldName("a%3Fb", "a?b");
	testParseAndUnescapeWorldName("a%3Fb/c%3Fd", "a?b/c?d");
	testParseAndUnescapeWorldName("abc?def", "abc");
	testParseAndUnescapeWorldName("ab/cd?efg", "ab/cd");
	testParseAndUnescapeWorldName("?efg", "");

	try
	{
		testParseAndUnescapeWorldName("a%3", "a?b/c?d"); // Truncated encoded char
		failTest("Excep expected");
	}
	catch(glare::Exception& ) 
	{}

	//------------------------ Test makeWebClientURL ----------------------------
	testEqual(makeWebClientURL(/*tls=*/true,  "substrata.info", ""),                     std::string("https://substrata.info/visit"));
	testEqual(makeWebClientURL(/*tls=*/false, "substrata.info", ""),                     std::string("http://substrata.info/visit"));
	testEqual(makeWebClientURL(/*tls=*/true,  "substrata.info", "theuser"),              std::string("https://substrata.info/visit/theuser"));
	testEqual(makeWebClientURL(/*tls=*/true,  "substrata.info", "theuser/cool world"),   std::string("https://substrata.info/visit/theuser/cool+world"));
	testEqual(makeWebClientURL(/*tls=*/false, "localhost:8080", "theuser/bangers&mash"), std::string("http://localhost:8080/visit/theuser/bangers%26mash"));

	//------------------------ Test makeNativeURL ----------------------------
	testEqual(makeNativeURL("substrata.info", ""),                     std::string("sub://substrata.info/"));
	testEqual(makeNativeURL("substrata.info", "theuser"),              std::string("sub://substrata.info/theuser"));
	testEqual(makeNativeURL("substrata.info", "theuser/cool world"),   std::string("sub://substrata.info/theuser/cool+world"));
	testEqual(makeNativeURL("localhost:8080", "theuser/bangers&mash"), std::string("sub://localhost:8080/theuser/bangers%26mash"));
}

#endif // BUILD_TESTS
