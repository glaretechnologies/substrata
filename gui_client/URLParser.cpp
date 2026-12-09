/*=====================================================================
URLParser.cpp
-------------
Copyright Glare Technologies Limited 2024 -
=====================================================================*/
#include "URLParser.h"


#include <networking/URL.h>
#include <utils/Parser.h>
#include <utils/Exception.h>
#include <utils/StringUtils.h>
#include <utils/ConPrint.h>
#include <webserver/Escaping.h>


URLParseResults::URLParseResults()
:	x(0), y(0), z(0),
	heading(90.0),
	parcel_uid(0),
	sun_vert_angle(45),
	sun_azimuth_angle(45),
	parsed_sun_vert_angle(false),
	parsed_sun_azimuth_angle(false),
	parsed_x(false),
	parsed_y(false),
	parsed_z(false),
	parsed_heading(false),
	parsed_parcel_uid(false),
	low_memory(false),
	parsed_low_memory(false),
	imgui(false),
	parsed_imgui(false)
{}


URLParseResults URLParser::parseURL(const std::string& URL)
{
	URLParseResults res;

	Parser parser(URL);

	// Parse protocol
	if(URL.find_first_of(':') != std::string::npos) // Allow user to skip protocol prefix: If there is no ':' character in string, assume protocol prefix is missing and skip it.
	{
		string_view protocol;
		parser.parseAlphaToken(protocol);
		if(protocol != "sub")
			throw glare::Exception("Unhandled protocol scheme '" + toString(protocol) + "'.");
		if(!parser.parseString("://"))
			throw glare::Exception("Expected '://' after protocol scheme.");
	}

	// Parse hostname and worldname, parcel number
	while(!parser.eof())
	{
		if(parser.current() == '/') // End of hostname, start of worldname if there is one.
		{
			parser.consume('/');

			if(parser.parseString("parcel/"))
			{
				if(!parser.parseInt(res.parcel_uid))
					throw glare::Exception("Failed to parse parcel number");
				res.parsed_parcel_uid = true;
			}

			// Parse worldname, if present
			while(parser.notEOF() && parser.current() != '?')
			{
				res.worldname.push_back(parser.current());
				parser.advance();
			}

			res.worldname = web::Escaping::URLUnescape(res.worldname);

			break;
		}
		else if(parser.current() == '?')
			break;

		res.hostname += parser.current();
		parser.advance();
	}

	if(parser.currentIsChar('?'))
	{
		parser.consume('?');

		const std::string query_string = URL.substr(parser.currentPos());
		std::map<std::string, std::string> query_keyvalues = URL::parseQuery(query_string);

		processQueryKeyValues(query_keyvalues, res);
	}
	
	return res;
}


static void parseBoolQueryParam(const std::map<std::string, std::string>& query_keyvalues, const std::string& key, bool& val_out, bool& parsed_out)
{
	auto it = query_keyvalues.find(key);
	if(it != query_keyvalues.end())
	{
		const std::string val = ::toLowerCase(it->second);
		if(val == "1" || val == "true")
		{
			val_out = true;
			parsed_out = true;
		}
		else if(val == "0" || val == "false")
		{
			val_out = false;
			parsed_out = true;
		}
		else
			throw glare::Exception("Invalid " + key + " query value '" + val + "' (expected 0, 1, true, or false).");
	}
}


void URLParser::processQueryKeyValues(const std::map<std::string, std::string>& query_keyvalues, URLParseResults& res)
{
	if(query_keyvalues.count("x"))
	{
		res.x = stringToDouble(query_keyvalues.find("x")->second);
		res.parsed_x = true;
	}
	if(query_keyvalues.count("y"))
	{
		res.y = stringToDouble(query_keyvalues.find("y")->second);
		res.parsed_y = true;
	}
	if(query_keyvalues.count("z"))
	{
		res.z = stringToDouble(query_keyvalues.find("z")->second);
		res.parsed_z = true;
	}
	
	if(query_keyvalues.count("world"))
		res.worldname = query_keyvalues.find("world")->second; // An alternative way of specifying the world/user name

	if(query_keyvalues.count("heading"))
	{
		res.heading = stringToDouble(query_keyvalues.find("heading")->second);
		res.parsed_heading = true;
	}

	if(query_keyvalues.count("parcel"))
	{
		res.parcel_uid = stringToInt(query_keyvalues.find("parcel")->second);
		res.parsed_parcel_uid = true;
	}

	if(query_keyvalues.count("sun_vert_angle"))
	{
		res.sun_vert_angle = stringToDouble(query_keyvalues.find("sun_vert_angle")->second);
		res.parsed_sun_vert_angle = true;
	}

	if(query_keyvalues.count("sun_azimuth_angle"))
	{
		res.sun_azimuth_angle = stringToDouble(query_keyvalues.find("sun_azimuth_angle")->second);
		res.parsed_sun_azimuth_angle = true;
	}

	parseBoolQueryParam(query_keyvalues, "low_memory", res.low_memory, res.parsed_low_memory);
	parseBoolQueryParam(query_keyvalues, "imgui", res.imgui, res.parsed_imgui);
}


#if BUILD_TESTS


#include "../utils/TestUtils.h"
#include "../maths/PCG32.h"
#include "../utils/StringUtils.h"
#include "../utils/ConPrint.h"
#include "../utils/Timer.h"


static void testInvalidURL(const std::string& URL)
{
	try
	{
		URLParser::parseURL(URL);
		failTest("Exception expected.");
	}
	catch(glare::Exception&)
	{}
}


void URLParser::test()
{
	//----------------------------------- Test processQueryKeyValues by itself -----------------------------------
	{
		std::map<std::string, std::string> query_keyvalues;
		URLParseResults res;
		processQueryKeyValues(query_keyvalues, res);
		testAssert(!res.parsed_x);
		testAssert(!res.parsed_y);
		testAssert(!res.parsed_z);
		testAssert(!res.parsed_parcel_uid);
	}

	{
		std::map<std::string, std::string> query_keyvalues;
		query_keyvalues["x"] = "1.0";
		query_keyvalues["z"] = "3.0";
		URLParseResults res;
		processQueryKeyValues(query_keyvalues, res);
		testAssert(res.parsed_x);
		testAssert(res.x == 1.0);
		testAssert(!res.parsed_y);
		testAssert(res.parsed_z);
		testAssert(res.z == 3.0);
		testAssert(!res.parsed_parcel_uid);
	}

	//----------------------------------- Test parseURL -----------------------------------
	{
		URLParseResults res = parseURL("sub://substrata.info");
		testAssert(res.hostname == "substrata.info");
		testAssert(res.worldname == "");
		testAssert(res.x == 0);
		testAssert(res.y == 0);
		testAssert(res.z == 0);
		testAssert(!res.parsed_x);
		testAssert(!res.parsed_y);
		testAssert(!res.parsed_z);
		testAssert(!res.parsed_parcel_uid);
	}

	{
		URLParseResults res = parseURL("sub://substrata.info/");
		testAssert(res.hostname == "substrata.info");
		testAssert(res.worldname == "");
		testAssert(res.x == 0);
		testAssert(res.y == 0);
		testAssert(res.z == 0);
		testAssert(!res.parsed_x);
		testAssert(!res.parsed_y);
		testAssert(!res.parsed_z);
		testAssert(!res.parsed_parcel_uid);
	}

	{
		URLParseResults res = parseURL("sub://substrata.info/bleh");
		testAssert(res.hostname == "substrata.info");
		testAssert(res.worldname == "bleh");
		testAssert(res.x == 0);
		testAssert(res.y == 0);
		testAssert(res.z == 0);
		testAssert(!res.parsed_x);
		testAssert(!res.parsed_y);
		testAssert(!res.parsed_z);
		testAssert(!res.parsed_parcel_uid);
	}

	// Test URL unescaping with escape sequence in world name
	{
		URLParseResults res = parseURL("sub://substrata.info/nick/my+cool+world");
		testAssert(res.hostname == "substrata.info");
		testAssert(res.worldname == "nick/my cool world");
		testAssert(res.x == 0);
		testAssert(res.y == 0);
		testAssert(res.z == 0);
		testAssert(!res.parsed_x);
		testAssert(!res.parsed_y);
		testAssert(!res.parsed_z);
		testAssert(!res.parsed_parcel_uid);
	}

	// Test URL unescaping with escape sequence in world name
	{
		URLParseResults res = parseURL("sub://substrata.info/nick/my%3Fcool%3Fworld");
		testAssert(res.hostname == "substrata.info");
		testAssert(res.worldname == "nick/my?cool?world");
		testAssert(res.x == 0);
		testAssert(res.y == 0);
		testAssert(res.z == 0);
		testAssert(!res.parsed_x);
		testAssert(!res.parsed_y);
		testAssert(!res.parsed_z);
		testAssert(!res.parsed_parcel_uid);
	}

	// Test URL unescaping with escape sequence in world name and position params
	{
		URLParseResults res = parseURL("sub://substrata.info/nick/my%3Fcool%3Fworld?x=1.0&y=2.0&z=3.0");
		testAssert(res.hostname == "substrata.info");
		testAssert(res.worldname == "nick/my?cool?world");
		testAssert(res.x == 1.0);
		testAssert(res.y == 2.0);
		testAssert(res.z == 3.0);
		testAssert(res.parsed_x);
		testAssert(res.parsed_y);
		testAssert(res.parsed_z);
		testAssert(!res.parsed_parcel_uid);
	}

	{
		URLParseResults res = parseURL("sub://substrata.info/bleh?x=1.0&y=2.0&z=3.0");
		testAssert(res.hostname == "substrata.info");
		testAssert(res.worldname == "bleh");
		testAssert(res.x == 1.0);
		testAssert(res.y == 2.0);
		testAssert(res.z == 3.0);
		testAssert(res.parsed_x);
		testAssert(res.parsed_y);
		testAssert(res.parsed_z);
		testAssert(!res.parsed_parcel_uid);
	}

	{
		URLParseResults res = parseURL("sub://substrata.info/bleh?x=-1.0&y=-2.0");
		testAssert(res.hostname == "substrata.info");
		testAssert(res.worldname == "bleh");
		testAssert(res.x == -1.0);
		testAssert(res.y == -2.0);
		testAssert(res.z == 0);
		testAssert(res.parsed_x);
		testAssert(res.parsed_y);
		testAssert(!res.parsed_z);
		testAssert(!res.parsed_parcel_uid);
	}

	{
		URLParseResults res = parseURL("sub://substrata.info/bleh?x=-1.0&y=-2.0");
		testAssert(res.hostname == "substrata.info");
		testAssert(res.worldname == "bleh");
		testAssert(res.x == -1.0);
		testAssert(res.y == -2.0);
		testAssert(res.z == 0);
		testAssert(res.parsed_x);
		testAssert(res.parsed_y);
		testAssert(!res.parsed_z);
		testAssert(!res.parsed_parcel_uid);
	}

	{
		URLParseResults res = parseURL("sub://substrata.info/parcel/10");
		testAssert(res.hostname == "substrata.info");
		testAssert(res.parsed_parcel_uid);
		testAssert(res.parcel_uid == 10);
		testAssert(res.x == 0);
		testAssert(res.y == 0);
		testAssert(res.z == 0);
		testAssert(!res.parsed_x);
		testAssert(!res.parsed_y);
		testAssert(!res.parsed_z);
	}

	{
		URLParseResults res = parseURL("sub://substrata.info/parcel/102343");
		testAssert(res.hostname == "substrata.info");
		testAssert(res.parsed_parcel_uid);
		testAssert(res.parcel_uid == 102343);
	}

	// Test parcel URL with coords as well. not sure this should be supported.
	{
		URLParseResults res = parseURL("sub://substrata.info/parcel/102343?x=-1.0&y=-2.0");
		testAssert(res.hostname == "substrata.info");
		testAssert(res.parsed_parcel_uid);
		testAssert(res.parcel_uid == 102343);
		testAssert(res.x == -1.0);
		testAssert(res.y == -2.0);
		testAssert(res.z == 0);
	}

	testInvalidURL("ub://substrata.info");
	//testInvalidURL("sub//substrata.info"); // We handle missing ':' now.
	//testInvalidURL("sub/substrata.info");
	//testInvalidURL("subsubstrata.info");
//	testInvalidURL("sub://substrata.info?");
//	testInvalidURL("sub://substrata.info?x");
	testInvalidURL("sub://substrata.info?x=");
	testInvalidURL("sub://substrata.info?x=A");
//	testInvalidURL("sub://substrata.info?x=1.0&");
	//testInvalidURL("sub://substrata.info?x=1.0&y");
	testInvalidURL("sub://substrata.info?x=1.0&y=");
	testInvalidURL("sub://substrata.info?x=1.0&y=A");
	//testInvalidURL("sub://substrata.info?x=1.0&y=1.0A"); // We'll allow garbage at the end for now.
//	testInvalidURL("sub://substrata.info?x=1.0&y=1.0&");
//	testInvalidURL("sub://substrata.info?x=1.0&y=1.0&z");
	testInvalidURL("sub://substrata.info?x=1.0&y=1.0&z=");
	//testInvalidURL("sub://substrata.info?x=1.0&y=1.0&z=A");
	//testInvalidURL("sub://substrata.info/parcel");
	testInvalidURL("sub://substrata.info/parcel/");
	testInvalidURL("sub://substrata.info/parcel/a");

	// Test low_memory query parameter
	{
		URLParseResults res = parseURL("sub://substrata.info/?low_memory=1");
		testAssert(res.parsed_low_memory);
		testAssert(res.low_memory);
	}
	{
		URLParseResults res = parseURL("sub://substrata.info/?low_memory=true");
		testAssert(res.parsed_low_memory);
		testAssert(res.low_memory);
	}
	{
		URLParseResults res = parseURL("sub://substrata.info/?low_memory=0");
		testAssert(res.parsed_low_memory);
		testAssert(!res.low_memory);
	}
	{
		URLParseResults res = parseURL("sub://substrata.info/?low_memory=false");
		testAssert(res.parsed_low_memory);
		testAssert(!res.low_memory);
	}
	testInvalidURL("sub://substrata.info/?low_memory=maybe");

	// Test imgui query parameter
	{
		URLParseResults res = parseURL("sub://substrata.info/?imgui=1");
		testAssert(res.parsed_imgui);
		testAssert(res.imgui);
	}
	{
		URLParseResults res = parseURL("sub://substrata.info/?imgui=true");
		testAssert(res.parsed_imgui);
		testAssert(res.imgui);
	}
	{
		URLParseResults res = parseURL("sub://substrata.info/?imgui=0");
		testAssert(res.parsed_imgui);
		testAssert(!res.imgui);
	}
	{
		URLParseResults res = parseURL("sub://substrata.info/?imgui=false");
		testAssert(res.parsed_imgui);
		testAssert(!res.imgui);
	}
	testInvalidURL("sub://substrata.info/?imgui=maybe");
}


#endif // BUILD_TESTS
