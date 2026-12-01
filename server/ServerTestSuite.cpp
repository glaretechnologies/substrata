/*=====================================================================
ServerTestSuite.cpp
-------------------
Copyright Glare Technologies Limited 2023 -
=====================================================================*/
#include "ServerTestSuite.h"


#include "AccountHandlers.h"
#include "ChunkGenThread.h"
#include "ServerLuaScriptTests.h"
#include "SubEvent.h"
#include "WorldHandlers.h"
#include "WorkerThreadUploadPhotoHandling.h"
#include "WorkerThreadTests.h"
#include "../shared/WorldObject.h"
#include "../shared/SubstrataLuaScript.h"
#include "../shared/RateLimiter.h"
#include "../shared/LODGeneration.h"
#include "../ethereum/RLP.h"
#include "../ethereum/Signing.h"
#include "../ethereum/Infura.h"
#include <networking/HTTPClient.h>
#include <networking/URL.h>
#include <webserver/ResponseUtils.h>
#include <WebWorkerThreadTests.h>
#include <WebSocketTests.h>
#include <graphics/FormatDecoderGLTF.h>
#include <graphics/PNGDecoder.h>
#include <graphics/GifDecoder.h>
#include <graphics/BatchedMeshTests.h>
#include <graphics/ShelfPack.h>
#include <graphics/MeshSimplification.h>
#include <graphics/ImageMapTests.h>
#include <utils/TimeStamp.h>
#include <utils/PlatformUtils.h>
#include <utils/ConPrint.h>
#include <utils/Timer.h>
#include <utils/SmallVector.h>
#include <utils/VectorUnitTests.h>
#include <utils/SHA256.h>
#include <utils/DatabaseTests.h>
#include <utils/BestFitAllocator.h>
#include <utils/Parser.h>
#include <utils/JSONParser.h>
#include <utils/Keccak256.h>
#include <utils/CryptoRNG.h>
#include <utils/Base64.h>
#include <utils/LRUCache.h>
#include <utils/ReferenceTest.h>
#include <utils/GlareString.h>
#include <utils/CircularBuffer.h>
#include <utils/Array.h>
#include <utils/KeyPairGen.h>
#include <utils/StringBuilder.h>
#include <utils/HashMap.h>
#include <utils/HashMap3.h>
#include <utils/FastIterMap.h>
#include <utils/LinearIterSet.h>
#include <lua/LuaTests.h>
#include <lua/LuaUtils.h>
#include <lua/LuaSerialisation.h>
#include <graphics/KTXDecoder.h>
#include <graphics/BasisDecoder.h>
#include <webserver/Escaping.h>
#include <ai/LLMClient.h>
#include <functional>
//#include "../gui_client/ResourceProcessing.h"


#if BUILD_TESTS


// Run some test code, while checking for memory leaks, if we are running in debug mode on Windows.
static void runTest(std::function<void()> test_func, bool mem_leak_allowed = false)
{
	// Do mem snapshotting for leak detection.
#if defined(_DEBUG) && defined(_MSC_VER)
	_CrtMemState start_state, end_state, diff;
	memset(&start_state, 0, sizeof(_CrtMemState));
	memset(&end_state,   0, sizeof(_CrtMemState));
	memset(&diff,        0, sizeof(_CrtMemState));
	if(!mem_leak_allowed)
		_CrtMemCheckpoint(&start_state); // Capture memory state snapshot.
#endif

	test_func(); // Run the test

#if defined(_DEBUG) && defined(_MSC_VER)
	if(!mem_leak_allowed)
	{
		// If a memory leak is detected, you can tell VS to break at that particular allocation number, next time you run the program again with
		// _CrtSetBreakAlloc(N);
		// Where N is the number given in braces in the error message printed to the console.
		// This approach works better running in indigo_console, beacuse QT does a lot of allocations that differ in quantity each execution.
		_CrtMemCheckpoint(&end_state);
		if(_CrtMemDifference(&diff, &start_state, &end_state) != 0)
		{
			_CrtMemDumpAllObjectsSince(&start_state);

			conPrint("Memory Leak Detected: " + std::string(__FILE__) + ", line " + toString((int)__LINE__));
			assert(!"Memory Leak Detected");
			exit(1);
		}
	}
#endif
}


#endif // BUILD_TESTS


void ServerTestSuite::test()
{
#if BUILD_TESTS

	conPrint("==============Doing Substrata server unit tests ====================");

	Timer timer;

	runTest([&]() { glare::testLinearIterSet();											});
	runTest([&]() { glare::testFastIterMap();											});
	runTest([&]() { testHashMap();														});
	runTest([&]() { testHashMap3();														});
	runTest([&]() { StringBuilder::test();												});
	runTest([&]() { SmallVectorTest::test();											});
	runTest([&]() { LuaTests::test();													});
	runTest([&]() { LuaUtils::test();													});
	runTest([&]() { LuaSerialisation::test();											});
	runTest([&]() { ServerLuaScriptTests::test();										}, /*mem leak allowed=*/true); // TLS leaks some mem in doHTTPGetRequestAsync tests
	runTest([&]() { JSONParser::test();													});
	runTest([&]() { js::VectorUnitTests::test();										});
	runTest([&]() { WorldHandlers::test();												});
	runTest([&]() { WorkerThreadUploadPhotoHandling::test();							});
	runTest([&]() { web::Escaping::test();												});
	runTest([&]() { WorkerThreadTests::test();											});
	runTest([&]() { glare::testArray();													});
	runTest([&]() { WorldObject::test();												});
	runTest([&]() { SubstrataLuaScript::test();											});
	runTest([&]() { testLRUCache();														});
	runTest([&]() { TimeStamp::test();													});
	runTest([&]() { SubEvent::test();													});
	runTest([&]() { RateLimiter::test();												});
	runTest([&]() { doArrayRefTests();													});
	runTest([&]() { URL::test();														});
	runTest([&]() { ReferenceTest::run();												});
	runTest([&]() { web::ResponseUtils::test();											});
	runTest([&]() { Parser::doUnitTests();												});
	runTest([&]() { StringUtils::test();												});
	runTest([&]() { CryptoRNG::test();													});
	runTest([&]() { Base64::test();														});
	runTest([&]() { SHA256::test();														});
	runTest([&]() { Keccak256::test();													});
	runTest([&]() { WorldMaterial::test();												});
	runTest([&]() { LODGeneration::test();												}, /*mem leak allowed=*/true); // NOTE: leaking mem for some reason, basis code probably.
	runTest([&]() { ChunkGenThread::test();												});
	runTest([&]() { WebSocketTests::test();												});
	runTest([&]() { GIFDecoder::test();													});
	runTest([&]() { PNGDecoder::test(".");												});
	runTest([&]() { glare::BestFitAllocator::test();									}, /*mem leak allowed=*/true); // Some tests intentionally leak mem
	runTest([&]() { FormatDecoderGLTF::test();											});
	runTest([&]() { DatabaseTests::test();												});
	runTest([&]() { RLP::test();														});
	runTest([&]() { Signing::test();													});
	runTest([&]() { AccountHandlers::test();											});
	runTest([&]() { HTTPClient::test();													}, /*mem leak allowed=*/true); // LibreSSL allocates and leaves some process-global state: X509 issuer cache entries + mutex CRITICAL_SECTIONs.
	runTest([&]() { web::WebWorkerThreadTests::test();									});
	runTest([&]() { BasisDecoder::test();												}, /*mem leak allowed=*/true); // Basis code seems to leak
	
	// runTest([&]() { BatchedMeshTests::test();										}); // Uses some Indigo files
	// runTest([&]() { Infura::test();													}); // Don't hit up Infura API usually

	conPrint("========== Successfully completed Substrata server unit tests (Elapsed: " + timer.elapsedStringNPlaces(3) + ") ==========");

#else // else if !BUILD_TESTS:

	conPrint("BUILD_TESTS is not enabled, tests cannot be run.");
	exit(1);

#endif
}
