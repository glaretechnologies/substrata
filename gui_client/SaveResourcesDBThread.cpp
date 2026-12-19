/*=====================================================================
SaveResourcesDBThread.cpp
-------------------------
Copyright Glare Technologies Limited 2019 -
=====================================================================*/
#include "SaveResourcesDBThread.h"


#include "../shared/ResourceManager.h"
#include <ConPrint.h>
#include <Exception.h>
#include <PlatformUtils.h>
#include <KillThreadMessage.h>


SaveResourcesDBThread::SaveResourcesDBThread(const Reference<ResourceManager>& resource_manager_)
:	resource_manager(resource_manager_)
{}


SaveResourcesDBThread::~SaveResourcesDBThread()
{}


void SaveResourcesDBThread::doRun()
{
	PlatformUtils::setCurrentThreadName("SaveResourcesDBThread");

	while(1)
	{
		doSaveDirtyResourcesToDisk();

		// Wait for N seconds or until we get a KillThreadMessage.
		ThreadMessageRef message;
		const bool got_message = getMessageQueue().dequeueWithTimeout(/*wait time (s)=*/10.0, message);
		if(got_message)
			if(dynamic_cast<KillThreadMessage*>(message.getPointer()))
			{
				// Save any final dirty resources then quit
				doSaveDirtyResourcesToDisk(); 
				return;
			}
	}
}


void SaveResourcesDBThread::doSaveDirtyResourcesToDisk()
{
	try
	{
		resource_manager->saveDirtyResourcesToDisk();
	}
	catch(glare::Exception& e)
	{
		conPrint("WARNING: Failed to save resources db: " + e.what());
	}
}
