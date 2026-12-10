/*=====================================================================
TestSuite.cpp
-------------
Copyright Glare Technologies Limited 2023 -
=====================================================================*/
#include "TestSuite.h"


#include "LuaBuildScript.h"
#include "VoxelsParcelImporter.h"
#include "Scripting.h"
#include "SnowboardPhysics.h"
#include "ModelLoading.h"
#include "PhysicsWorld.h"
#include "TerrainTests.h"
#include "URLParser.h"
#include "CameraController.h"
#include "MeshBuilding.h"
#include "ResourceProcessing.h"
#include "../shared/VoxelMeshBuilding.h"
#include "../shared/LODGeneration.h"
#include "../shared/ImageDecoding.h"
#include "../shared/SubstrataLuaScript.h"
#include "../shared/URLUtils.h"
#include "../physics/TreeTest.h"
#include "../opengl/TextureLoading.h"
#include "../opengl/OpenGLEngineTests.h"
#include "../graphics/FormatDecoderGLTF.h"
#include "../graphics/GifDecoder.h"
#include "../graphics/NonZeroMipMap.h"
#include "../graphics/PNGDecoder.h"
#include "../graphics/EXRDecoder.h"
#include "../graphics/FormatDecoderVox.h"
#include "../graphics/BatchedMeshTests.h"
#include "../graphics/KTXDecoder.h"
#include "../graphics/ImageMapSequence.h"
#include "../graphics/PerlinNoise.h"
#include "../graphics/NoiseTests.h"
#include "../graphics/MeshSimplification.h"
#include "../graphics/SRGBUtils.h"
#include "../graphics/ImageMapTests.h"
#include "../graphics/TextureProcessing.h"
#include "../graphics/DXTCompression.h"
#include "../graphics/TextureProcessingTests.h"
#include "../graphics/jpegdecoder.h"
#include "../graphics/TextRenderer.h"
#include "../graphics/BasisDecoder.h"
#include "../graphics/AnimationData.h"
#include "../graphics/WebPDecoder.h"
#include "../opengl/TextureLoadingTests.h"
#include "../indigo/UVUnwrapper.h"
#include "../audio/AudioFileReader.h"
#include "../lua/LuaTests.h"
#include "../lua/LuaUtils.h"
#ifdef _WIN32
#include "../video/WMFVideoReader.h"
#endif
#include "../video/MP4FastStart.h"
#include "../video/MP4BoxParser.h"
#include "../utils/VectorUnitTests.h"
#include "../utils/ReferenceTest.h"
#include "../utils/JSONParser.h"
#include "../utils/PoolAllocator.h"
#include "../utils/FastPoolAllocator.h"
#include "../utils/TestUtils.h"
#include "../utils/StackAllocator.h"
#include "../utils/PlatformUtils.h"
#include "../utils/ConPrint.h"
#include "../utils/Timer.h"
#include "../utils/TopologicalSort.h"
#include "../utils/MemAlloc.h"
#include "../maths/CheckedMaths.h"
#include "../utils/SmallArray.h"
#include "../utils/SmallVector.h"
#include "../utils/BestFitAllocator.h"
#include "../utils/LinearIterSet.h"
#include "../utils/FastIterMap.h"
#include "../utils/ArenaAllocator.h"
#include "../utils/FileUtils.h"
#include "../utils/UTF8Utils.h"
#include "../utils/DatabaseTests.h"
#include "../utils/TaskTests.h"
#include "../utils/HashMap.h"
#include "../utils/HashMap2.h"
#include "../utils/LRUCache.h"
#include "../utils/HashSet.h"
#include "../utils/Parser.h"
#include "../utils/SharedImmutableString.h"
#include "../utils/SharedStringTable.h"
#include "../utils/AllocatorVectorUnitTests.h"
#include "../utils/STLArenaAllocator.h"
#include "../utils/TimerQueue.h"
#include "../utils/StackStringBuilder.h"
#include "../utils/JSONWriteUtils.h"
#include "../audio/AudioResampler.h"
#include "../networking/URL.h"
#include "../networking/SocketTests.h"
#include "../networking/TLSSocketTests.h"
#include "../networking/HTTPClient.h"
#include "../networking/SMTPClient.h"
#include "../webserver/Escaping.h"
//#include "../ai/LLMClient.h"
#include "../opengl/ui/TextEditingUtils.h"
#include <settings/XMLSettingsStore.h>
#include <functional>
#include <Sort.h>


#if BUILD_TESTS

// Run some test code, while checking for memory leaks, if we are running in debug mode on Windows.
static void runTest(std::function<void()> test_func, size_t max_leaked_bytes_allowed = 0)
{
	// Do mem snapshotting for leak detection.
#if defined(_DEBUG) && defined(_MSC_VER)
	_CrtMemState start_state, end_state;
	memset(&start_state, 0, sizeof(_CrtMemState));
	memset(&end_state,   0, sizeof(_CrtMemState));
	_CrtMemCheckpoint(&start_state); // Capture memory state snapshot.
#endif

	test_func(); // Run the test

#if defined(_DEBUG) && defined(_MSC_VER)
	// If a memory leak is detected, you can tell VS to break at that particular allocation number, next time you run the program again with
	// _CrtSetBreakAlloc(N);
	// Where N is the number given in braces in the error message printed to the console.
	// This approach works better running in indigo_console, beacuse QT does a lot of allocations that differ in quantity each execution.
	_CrtMemCheckpoint(&end_state);

	const size_t start_size = start_state.lSizes[_NORMAL_BLOCK] + start_state.lSizes[_CLIENT_BLOCK];
	const size_t end_size   = end_state.  lSizes[_NORMAL_BLOCK] + end_state.  lSizes[_CLIENT_BLOCK];
	const int64 delta = (int64)end_size - (int64)start_size;
	if(delta > 0)
	{
		conPrint("***** Test leaked " + toString(delta) + " B *****");
		const size_t leaked_bytes = delta;
		if(leaked_bytes > max_leaked_bytes_allowed)
		{
			_CrtMemDumpAllObjectsSince(&start_state);

			conPrint("Memory Leak Detected: " + toString(leaked_bytes) + " B, exceeding allowed leak size of " + toString(max_leaked_bytes_allowed) + " B");
			#if defined(_WIN32)
			__debugbreak();
			#endif
			exit(1);
		}
	}
#endif
}

#endif // BUILD_TESTS


// NOTE: you should run the test suite in debug mode, to enable memory leak detection!
void TestSuite::test()
{
#if BUILD_TESTS

	conPrint("==============Doing Substrata unit tests ====================");
	Timer timer;

	PhysicsWorld::init(); // Needed to set memory allocator functions for Jolt, before ModelLoading tests etc.

#if EMSCRIPTEN
	const std::string base_dir_path = "."; // Shoudn't be used
#else
	const std::string base_dir_path = PlatformUtils::getResourceDirectoryPath();
#endif

	runTest([&]() { URLUtils::test(); });
	runTest([&]() { PlatformUtils::testPlatformUtils(); });
	runTest([&]() { LuaTests::test(); });
	runTest([&]() { LuaUtils::test(); });
	runTest([&]() { SubstrataLuaScript::test(); });
	runTest([&]() { Parser::doUnitTests(); });
	runTest([&]() { VoxelsParcelImporter::test(); });
	runTest([&]() { MP4FastStart::test(); });
	runTest([&]() { MP4BoxParser::test(); });
	//FAILS:	runTest([&]() { SnowboardPhysics::test(); });
	runTest([&]() { LuaBuildScript::test(); });
	runTest([&]() { WebPDecoder::test(); });
	//runTest([&]() { LLMClient::test(); });
	runTest([&]() { Vec3<float>::test(); });
	runTest([&]() { MeshBuilding::test(); });
	runTest([&]() { JSONWriteUtils::test(); });
	runTest([&]() { StackStringBuilder::test(); });
	runTest([&]() { TimerQueue::test(); });
	runTest([&]() { SocketTests::test(); });
	runTest([&]() { AnimationData::test(); });
#ifdef _WIN32
	//FAILS: requires opengl init:	runTest([&]() { WMFVideoReader::test(); });
#endif
	runTest([&]() { testHashMap2(); });
	runTest([&]() { glare::testSTLArenaAllocator(); });
	runTest([&]() { glare::SharedStringTable::test(); });
	runTest([&]() { glare::SharedImmutableString::test(); });
	runTest([&]() { testHashSet(); });
	runTest([&]() { testHashMap(); });
	runTest([&]() { BasisDecoder::test(); });
	runTest([&]() { ThreadMessage::test(); });
	runTest([&]() { glare::AllocatorVectorUnitTests::test(); });
	runTest([&]() { XMLSettingsStore::test(); });
	runTest([&]() { TextEditingUtils::test(); });
	runTest([&]() { JPEGDecoder::test(base_dir_path); });
	runTest([&]() { PNGDecoder::test(base_dir_path); });
	runTest([&]() { Vec4i::test(); });
	runTest([&]() { glare::testFastPoolAllocator(); });
	runTest([&]() { glare::TaskTests::test(); });
	runTest([&]() { MemAlloc::test(); });
	runTest([&]() { Maths::test(); });
	runTest([&]() { DatabaseTests::test(); });
	runTest([&]() { WorldObject::test(); });
	runTest([&]() { WorldMaterial::test(); });
	runTest([&]() { glare::ArenaAllocator::test(); });
	runTest([&]() { Matrix4f::test(); });
	runTest([&]() { NonZeroMipMap::test(); });
	runTest([&]() { js::VectorUnitTests::test(); });
	runTest([&]() { glare::StackAllocator::test(); });
	runTest([&]() { glare::AtomicInt::test(); });
	runTest([&]() { TextureProcessingTests::test(); });
	runTest([&]() { ImageMapTests::test(); });
	runTest([&]() { web::Escaping::test(); });
	runTest([&]() { URL::test(); });
	runTest([&]() { glare::testLinearIterSet(); });
	runTest([&]() { glare::testFastIterMap(); });
	runTest([&]() { SmallArrayTest::test(); });
	runTest([&]() { SmallVectorTest::test(); });
	runTest([&]() { glare::AudioResampler::test(); });
	runTest([&]() { Sort::test(); });
	runTest([&]() { glare::BestFitAllocator::test(); });
	runTest([&]() { testSRGBUtils(); });
	runTest([&]() { TopologicalSort::test(); });
	runTest([&]() { CheckedMaths::test(); });
	runTest([&]() { VoxelMeshBuilding::test(); });
	runTest([&]() { ModelLoading::test(); });
	runTest([&]() { glare::AudioFileReader::test(); });
	runTest([&]() { URLParser::test(); });
	runTest([&]() { testManagerWithCache(); });
	runTest([&]() { BitUtils::test(); });
	runTest([&]() { quaternionTests(); });
	runTest([&]() { Matrix3f::test(); });
	runTest([&]() { circularBufferTest(); });
	runTest([&]() { glare::testPoolAllocator(); });
	//FAILS: requires opengl init:	runTest([&]() { TextureLoadingTests::test(); });
	runTest([&]() { Timer::test(); });
	runTest([&]() { IPAddress::test(); });
	runTest([&]() { StringUtils::test(); });
	runTest([&]() { Vec4f::test(); });
	runTest([&]() { js::AABBox::test(); });
	runTest([&]() { ReferenceTest::run(); });
	runTest([&]() { CameraController::test(); });

#if !defined(EMSCRIPTEN)

	// These tests tend to use testfiles that we don't currently package for the Emscripten build, so don't run them.
	runTest([&]() { JSONParser::test(); });
	runTest([&]() { FileUtils::doUnitTests(); });
	runTest([&]() { LODGeneration::test(); });
	runTest([&]() { MeshSimplification::test(); });
	runTest([&]() { PhysicsWorld::test(); });
	runTest([&]() { FormatDecoderGLTF::test(); });
	runTest([&]() { BatchedMeshTests::test(); });
	runTest([&]() { EXRDecoder::test(); }, /*max_leaked_bytes_allowed=*/2048); // OpenEXR leaks some minor stuff
	runTest([&]() { TextRenderer::test(); });
	//runTest([&]() { glare::AudioEngine::test(); }); // Disabled, noisy
	runTest([&]() { KTXDecoder::test(); });
	runTest([&]() { FormatDecoderVox::test(); });
	runTest([&]() { GIFDecoder::test(); });
	runTest([&]() { TLSSocketTests::test(); }, /*max_leaked_bytes_allowed=*/1400);
	runTest([&]() { HTTPClient::test(); }, /*max_leaked_bytes_allowed=*/1600); // LibreSSL allocates and leaves some process-global state: X509 issuer cache entries + mutex CRITICAL_SECTIONs.
	runTest([&]() { SMTPClient::test(); });

#endif // end if !defined(EMSCRIPTEN)

	// UVUnwrapper::test(); // Disabled as tries to load a bunch of Indigo test scenes
	// OpenGLEngineTests::test(base_dir_path); // Disabled as tries to load a bunch of Indigo test scenes

	
	conPrint("========== Successfully completed Substrata unit tests (Elapsed: " + timer.elapsedStringNPlaces(3) + ") ==========");

#else // else if !BUILD_TESTS:

	conPrint("BUILD_TESTS is not enabled, tests cannot be run.");
	exit(1);

#endif
}
