/*=====================================================================
ResourceManager.cpp
-------------------
Copyright Glare Technologies Limited 2016 -
Generated at 2016-01-12 12:22:34 +1300
=====================================================================*/
#include "ResourceManager.h"


#include <utils/InterProcessLock.h>
#include <utils/ConPrint.h>
#include <utils/StringUtils.h>
#include <utils/FileUtils.h>
#include <utils/Exception.h>
#include <utils/FileChecksum.h>
#include <utils/Lock.h>
#include <utils/Timer.h>
#include <utils/FileInStream.h>
#include <utils/FileOutStream.h>
#include <utils/BufferOutStream.h>
#include <utils/BufferViewInStream.h>
#include <utils/IncludeXXHash.h>
#include <tracy/Tracy.hpp>


ResourceManager::ResourceManager(const std::string& base_resource_dir_, const std::string& resources_db_path_)
:	base_resource_dir(base_resource_dir_), resources_db_path(resources_db_path_)
{
}


ResourceManager::~ResourceManager()
{
}


static std::string sanitiseString(const std::string& s)
{
	std::string res = s;
	for(size_t i=0; i<s.size(); ++i)
		if(!::isAlphaNumeric(s[i]))
			res[i] = '_';
	return res;
}


static std::string escapeString(const std::string& s)
{
	std::string res;
	res.reserve(s.size() * 2);
	for(size_t i=0; i<s.size(); ++i)
	{
		if(::isAlphaNumeric(s[i]) || s[i] == '_' || s[i] == '.')
			res.push_back(s[i]);
		else
		{
			res.push_back('_');
			res += toString((int)s[i]);
		}
	}
	return res;
}


const URLString ResourceManager::URLForNameAndExtensionAndHash(const std::string& name, const std::string& extension, uint64 hash)
{
	return toURLString(sanitiseString(name) + "_" + toString(hash) + "." + extension);
}


// For a path like "d:/audio/some.mp3", returns a URL like "some_473446464646.mp3"
const URLString ResourceManager::URLForPathAndHash(const std::string& path, uint64 hash)
{
	const std::string filename = FileUtils::getFilename(path);

	const std::string extension = ::getExtension(filename);
	
	// NOTE: should really removeDotAndExtension() on filename below, but will change the file -> URL mapping, which will probably break something, or cause redundant uploads etc.
	return toURLString(sanitiseString(filename) + "_" + toString(hash) + "." + extension);
}


const URLString ResourceManager::URLForPathAndHashAndEpoch(const std::string& path, uint64 hash, int epoch)
{
	const std::string filename = FileUtils::getFilename(path);

	const std::string extension = ::getExtension(filename);

	return toURLString(sanitiseString(removeDotAndExtension(filename)) + "_" + toString(hash) + "_" + toString(epoch) + "." + extension);
}


bool ResourceManager::isValidURL(const URLString& URL)
{
	//for(size_t i=0; i<URL.size(); ++i)
	//	if(!(::isAlphaNumeric(URL[i]) || URL[i] == '_' || URL[i] == '.'))
	//		return false;
	return true;
}


// Compute default local path for URL.
const std::string ResourceManager::computeDefaultRawLocalPathForURL(const URLString& URL)
{
	const std::string raw_path = escapeString(toStdString(URL));

	const std::string abs_path = this->base_resource_dir + "/" + raw_path;
#ifdef WIN32
	if(abs_path.size() >= MAX_PATH) // path length seems to include null terminator, e.g. paths of length 260 fail as well.
	{
		// Path is too long for windows.  Use a hash of the URL instead
		return computeRawLocalPathFromURLHash(URL, ::getExtension(raw_path));
	}
#endif

	return raw_path;
}


// Computes a path that doesn't contain the filename, just uses a hash of the filename.
const std::string ResourceManager::computeRawLocalPathFromURLHash(const URLString& URL, const std::string& extension)
{
	const uint64 hash = XXH64(URL.data(), URL.size(), /*seed=*/1);

	return toHexString(hash) + "." + extension;
}


const std::string ResourceManager::getLocalAbsPathForResource(const Resource& resource)
{
	return resource.getLocalAbsPath(base_resource_dir);
}


ResourceRef ResourceManager::getOrCreateResourceForURL(const URLString& URL) // Threadsafe
{
	ZoneScoped; // Tracy profiler
	Lock lock(mutex);

	auto res = resource_for_url.find(URL);
	if(res == resource_for_url.end())
	{
		const URLString URL_copy(URL.begin(), URL.end()); // Copy to avoid allocating from arena allocator.
		assert(URL_copy.get_allocator().arena_allocator == nullptr);
		// Insert it
		const std::string raw_local_path = computeDefaultRawLocalPathForURL(URL);
		const std::string abs_path = this->base_resource_dir + "/" + raw_local_path;

		ResourceRef resource = new Resource(
			URL_copy, 
			raw_local_path,
			Resource::State_NotPresent,
			UserID::invalidUserID(),
			/*external_resource=*/false
		);
		resource_for_url[URL_copy] = resource;
#if GUI_CLIENT
		markDirty(resource);
#endif
		return resource;
	}
	else
	{
		return res->second;
	}
}


// Returns null reference if no resource object for URL inserted.
ResourceRef ResourceManager::getExistingResourceForURL(const URLString& URL) // Threadsafe
{
	Lock lock(mutex);

	auto res = resource_for_url.find(URL);
	if(res == resource_for_url.end())
		return ResourceRef();
	else
		return res->second;
}


void ResourceManager::copyLocalFileToResourceDir(const std::string& local_path, const URLString& URL) // Threadsafe
{
	std::string dest_path; // local resource path to copy to if resource is not present locally in resource dir.

	{
		Lock lock(mutex);
		ResourceRef resource = getOrCreateResourceForURL(URL);
		if(resource->getState() != Resource::State_Present)
			dest_path = resource->getLocalAbsPath(this->base_resource_dir);
	}

	if(!dest_path.empty()) // If resource was not present:
	{
		// Do copy without holding lock
		FileUtils::copyFile(local_path, dest_path);

		// Now mark resource as present and add to db_dirty_resources.
		{
			Lock lock(mutex);
			ResourceRef resource = getOrCreateResourceForURL(URL);
			resource->setState(Resource::State_Present);
#if GUI_CLIENT
			markDirty(resource);
#endif
		}
	}
}


URLString ResourceManager::copyLocalFileToResourceDirAndReturnURL(const std::string& local_path) // Threadsafe
{
	const uint64 hash = FileChecksum::fileChecksum(local_path);
	const URLString URL = ResourceManager::URLForPathAndHash(local_path, hash);

	copyLocalFileToResourceDir(local_path, URL);

	return URL;
}


void ResourceManager::setResourceAsLocallyPresentForURL(const URLString& URL) // Threadsafe
{
	try
	{
		assert(FileUtils::fileExists(this->pathForURL(URL)));

		Lock lock(mutex);
		ResourceRef res = getOrCreateResourceForURL(URL);
		res->setState(Resource::State_Present);
#if GUI_CLIENT
		markDirty(res);
#endif
	}
	catch(FileUtils::FileUtilsExcep& e)
	{
		throw glare::Exception(e.what());
	}
}


void ResourceManager::addExternalResource(const URLString& URL, const std::string& local_abs_path)
{
	assert(FileUtils::fileExists(local_abs_path));

	ResourceRef resource = new Resource(URL, local_abs_path, Resource::State_Present, UserID(), /*external_resource=*/true);
	addResource(resource);
}


const std::string ResourceManager::pathForURL(const URLString& URL)
{
	Lock lock(mutex);

	ResourceRef resource = this->getOrCreateResourceForURL(URL);

	return resource->getLocalAbsPath(this->base_resource_dir);

	//if(!isValidURL(URL))
	//	throw glare::Exception("Invalid URL '" + URL + "'");
	//return base_resource_dir + "/" + escapeString(URL);
}


const std::string ResourceManager::pathForURLForPresentResource(const URLString& URL) const
{
	Lock lock(mutex);

	auto res = resource_for_url.find(URL);
	if(res == resource_for_url.end())
		throw glare::Exception("No resource with URL '" + toStdString(URL) + "'.");

	const Resource* resource = res->second.ptr();
	if(!resource->isPresent())
		throw glare::Exception("Resource with URL '" + toStdString(URL) + "' is not present (on disk).");

	return resource->getLocalAbsPath(this->base_resource_dir);
}


#if GUI_CLIENT
void ResourceManager::getTexPathForURL(const URLString& URL, OpenGLTextureKey& path_out)
{
	Lock lock(mutex);

	ResourceRef resource = this->getOrCreateResourceForURL(URL);

	resource->getLocalAbsTexPath(this->base_resource_dir, path_out);
}
#endif


bool ResourceManager::isFileForURLPresent(const URLString& URL) // Throws glare::Exception if URL is invalid.
{
	ResourceRef resource = this->getExistingResourceForURL(URL);
	return resource.nonNull() && (resource->getState() == Resource::State_Present);
}


void ResourceManager::addResource(const ResourceRef& res)
{
	Lock lock(mutex);

	resource_for_url[res->URL] = res;

	if(!res->external_resource) // External resources aren't saved to disk, so we don't need to write them to the disk DB.
	{
#if GUI_CLIENT
		markDirty(res);
#endif
	}
}


void ResourceManager::addResourceToDBDirtySet(const ResourceRef resource) 
{ 
#if GUI_CLIENT
	Lock lock(mutex);
	markDirty(resource);
#endif
}


void ResourceManager::addToDownloadFailedURLs(const URLString& URL)
{
	// conPrint("addToDownloadFailedURLs: " + URL);
	Lock lock(mutex);
	download_failed_URLs.insert(URL);
}


void ResourceManager::removeFromDownloadFailedURLs(const URLString& URL)
{
	Lock lock(mutex);
	download_failed_URLs.erase(URL);
}


bool ResourceManager::isInDownloadFailedURLs(const URLString& URL) const
{
	Lock lock(mutex);
	return download_failed_URLs.count(URL) >= 1;
}


std::string ResourceManager::getDiagnostics() const
{
	Lock lock(mutex);

	size_t num_not_present = 0;
	size_t num_transferring = 0;
	size_t num_present = 0;
	for(auto it = resource_for_url.begin(); it != resource_for_url.end(); ++it)
	{
		if(it->second->getState() == Resource::State_Present)
			num_present++;
		else if(it->second->getState() == Resource::State_Transferring)
			num_transferring++;
		else
			num_not_present++;
	}

	std::string s;
	s += "Num resources:       " + toString(resource_for_url.size()) + "\n";
	s += "num_not_present:     " + toString(num_not_present) + "\n";
	s += "num_transferring:    " + toString(num_transferring) + "\n";
	s += "num_present:         " + toString(num_present) + "\n";
	s += "total_unused_loaded_buffer_size_B:  " + getMBSizeString(total_unused_loaded_buffer_size_B) + "\n";

	s += "Present resources:\n";
	const int max_num_to_display = 16;
	int i = 0;
	for(auto it = resource_for_url.begin(); (it != resource_for_url.end()) && (i < max_num_to_display); ++it)
	{
		if(it->second->getState() == Resource::State_Present)
		{
			s += "  '" + it->second->URL + "'\n";
			i++;
		}
	}
	if(num_present > max_num_to_display)
		s += "  ...\n";
	return s;
}


#if GUI_CLIENT


bool ResourceManager::isDatabaseWriter() const
{
#if defined(EMSCRIPTEN)
	return false;
#else
	return writer_lock.nonNull();
#endif
}


void ResourceManager::markDirty(const ResourceRef& resource)
{
	if(isDatabaseWriter() && !resource->external_resource)
		db_dirty_resources.insert(resource);
}


static const std::string ACCESS_LOCK_FILENAME_SUFFIX = "_access.lock";


// This lock code is so that the client resources database won't get corrupted if two clients run at the same time:
// The second and subsequent clients open the database in a read-only mode as they can't get a write lock on it.
// Clients also don't read from the database while another client is writing to it. (this is controlled with the access lock)
Reference<ResourceManager> ResourceManager::openClientDatabase(const std::string& resources_dir, const std::string& db_path,
	const std::string& old_db_path, bool temporary, bool check_files)
{
#if defined(EMSCRIPTEN)
	// The web client uses an ephemeral filesystem.
	return new ResourceManager(resources_dir, db_path);
#else
	// Hold the access lock while loading the database so another client can't write to it.
	Reference<InterProcessLock> access_lock = new InterProcessLock(db_path + ACCESS_LOCK_FILENAME_SUFFIX, InterProcessLock::Mode_Blocking);

	// Only one client keeps the writer lock for the lifetime of its resource manager.
	// Try and get the writer lock.
	Reference<InterProcessLock> writer_lock = new InterProcessLock(db_path + "_writer.lock", InterProcessLock::Mode_NonBlocking);
	if(!writer_lock->isLocked()) // If we failed to get it:
	{
		writer_lock = nullptr;
		conPrint("Another client is writing to '" + db_path + "'.  Loading resources in read-only mode.");
	}

	ResourceManagerRef manager = new ResourceManager(resources_dir, db_path);
	manager->writer_lock = writer_lock;

	if(temporary)
	{
		// Every temporary session starts empty. Only the writer can reset the file.
		if(manager->isDatabaseWriter())
			manager->createNewDatabase();
		return manager;
	}

	try
	{
		if(FileUtils::fileExists(db_path))
			manager->loadFromDisk(check_files);
		else if(manager->isDatabaseWriter())
		{
			if(FileUtils::fileExists(old_db_path))
				manager->migrateFromOldDatabase(old_db_path, check_files);
			else
				manager->createNewDatabase();
		}
	}
	catch(glare::Exception& e)
	{
		conPrint("WARNING: failed to load resources database: " + e.what());
		// Discard the partial index and close the mapped file while retaining the writer lock.
		manager = new ResourceManager(resources_dir, db_path);
		manager->writer_lock = writer_lock;
		if(manager->isDatabaseWriter())
			manager->createNewDatabase();
	}
	return manager;
#endif
}


static const uint32 RESOURCE_MANAGER_MAGIC_NUMBER = 587732371;
static const uint32 RESOURCE_MANAGER_SERIALISATION_VERSION = 2;
static const uint32 RESOURCE_CHUNK = 103;
static const uint32 EOS_CHUNK = 1000;
/*
Version history:
2: Serialising resource state

Note: moved to new database format ~19/dec/2026, which has its own magic number.
*/

void ResourceManager::loadFromDisk(bool force_check_if_resources_exist_on_disk)
{
	ZoneScoped; // Tracy profiler
	conPrint("Reading resource info from '" + resources_db_path + "'...");

	Lock database_lock(database_mutex); // We will always lock database_mutex before the resource manager mutex, to avoid deadlocks.
	Lock lock(mutex);

	Timer timer;

	bool check_resources_present_on_disk = force_check_if_resources_exist_on_disk;
	size_t num_resources_present = 0;

	// Load resources from new database
	database.startReadingFromDisk(resources_db_path);
	for(auto it = database.getRecordMap().begin(); it != database.getRecordMap().end(); ++it)
	{
		const DatabaseKey database_key     = it->first;
		const Database::RecordInfo& record = it->second;
		if(record.isRecordValid())
		{
			BufferViewInStream stream(ArrayRef<uint8>(database.getInitialRecordData(record), record.len));
			const uint32 chunk = stream.readUInt32();
			if(chunk == RESOURCE_CHUNK)
			{
				// Deserialise resource
				ResourceRef resource = new Resource();
				readFromStream(stream, *resource);
					
				resource->database_key = database_key;

				resource_for_url[resource->URL] = resource;

				const Resource::State prev_resource_state = resource->getState();

				if(check_resources_present_on_disk)
				{
					// Only consider the resource present if it was fully downloaded (prev state was Present), as otherwise the file on disk may be incomplete.
					if((prev_resource_state == Resource::State_Present) && FileUtils::fileExists(resource->getLocalAbsPath(this->base_resource_dir)))
						resource->setState(Resource::State_Present);
					else
						resource->setState(Resource::State_NotPresent);
				}
				else if(resource->getState() == Resource::State_Transferring)
				{
					// Any resources that were transferring when the resource was last saved, may not have been completely downloaded.
					// Mark them as NotPresent so they will be re-downloaded.
					resource->setState(Resource::State_NotPresent);
				}

				if(resource->getState() == Resource::State_Present)
					num_resources_present++;

				if(resource->getState() != prev_resource_state) // Add to DB-dirty set if we changed a resource state, so the resource gets saved to disk.
					markDirty(resource);
			}
			else
			{
				throw glare::Exception("Unknown chunk type '" + toString(chunk) + "'");
			}
		}
	}
	database.finishReadingFromDisk();


	conPrint("Loaded info on " + toString(resource_for_url.size()) + " resource(s). (check_resources_present_on_disk: " + boolToString(check_resources_present_on_disk) + ", " + 
		toString(num_resources_present) + " present on disk, db_dirty_resources.size(): " + toString(db_dirty_resources.size()) + ")  Elapsed: " + timer.elapsedStringNSigFigs(3) + "");
}


void ResourceManager::migrateFromOldDatabase(const std::string& old_resources_db_path, bool force_check_if_resources_exist_on_disk)
{
	ZoneScoped; // Tracy profiler
	Lock database_lock(database_mutex); // We will always lock database_mutex before the resource manager mutex, to avoid deadlocks.
	Lock lock(mutex);

	{
		FileInStream stream(old_resources_db_path);

		// Read magic number
		const uint32 m = stream.readUInt32();
		if(m != RESOURCE_MANAGER_MAGIC_NUMBER)
			throw glare::Exception("Invalid magic number " + toString(m) + ", expected " + toString(RESOURCE_MANAGER_MAGIC_NUMBER) + ".");

		// Read version
		const uint32 version = stream.readUInt32();
		if(version > RESOURCE_MANAGER_SERIALISATION_VERSION)
			throw glare::Exception("Unknown version " + toString(version) + ", expected " + toString(RESOURCE_MANAGER_SERIALISATION_VERSION) + ".");

		// From version 2, we save the resource state with the resources, so we don't have to recompute it when loading the resources.
		const bool check_resources_present_on_disk = (version == 1) || force_check_if_resources_exist_on_disk;

		while(1)
		{
			const uint32 chunk = stream.readUInt32();
			if(chunk == RESOURCE_CHUNK)
			{
				// Deserialise resource
				ResourceRef resource = new Resource();
				readFromStream(stream, *resource); // NOTE: for old resource versions (< 4), will convert absolute local paths to relative local paths.

				// conPrint("Loaded resource:\n  URL: '" + resource->URL + "'\n  local_path: '" + resource->getLocalPath() + "'\n  owner_id: " + resource->owner_id.toString());

				resource_for_url[resource->URL] = resource;

				if(check_resources_present_on_disk)
				{
					if(FileUtils::fileExists(resource->getLocalAbsPath(this->base_resource_dir)))
						resource->setState(Resource::State_Present);
					else
						resource->setState(Resource::State_NotPresent);
				}
				else
				{
					if(resource->getState() == Resource::State_Transferring)
					{
						// Any resources that were transferring when the resources database was last saved, may not have been completely downloaded.
						// Mark them as NotPresent so they will be re-downloaded.
						resource->setState(Resource::State_NotPresent);
					}
				}
			}
			else if(chunk == EOS_CHUNK)
			{
				break;
			}
			else
			{
				throw glare::Exception("Unknown chunk type '" + toString(chunk) + "'");
			}
		}
	}


	// Save all resources into new database format

	conPrint("Saving resources into new database format...");
	database.openAndMakeOrClearDatabase(resources_db_path); // Create the new database file

	BufferOutStream temp_buf;
	for(auto it = resource_for_url.begin(); it != resource_for_url.end(); ++it)
	{
		ResourceRef resource = it->second;
		assert(!resource->database_key.valid());
		resource->database_key = database.allocUnusedKey();
			
		temp_buf.clear();
		temp_buf.writeUInt32(RESOURCE_CHUNK);
		resource->writeToStream(temp_buf);

		database.updateRecord(resource->database_key, temp_buf.buf);
	}
	database.closeOutputFileWriter();

	conPrint("\tDone.");
}


void ResourceManager::createNewDatabase()
{
	conPrint("Creating new resources database at '" + resources_db_path + "'...");
	
	Lock database_lock(database_mutex); // We will always lock database_mutex before the resource manager mutex, to avoid deadlocks.
	Lock lock(mutex);

	database.openAndMakeOrClearDatabase(resources_db_path);
}


void ResourceManager::saveDirtyResourcesToDisk()
{
	ZoneScoped; // Tracy profiler
	if(!isDatabaseWriter())
		return;
	
	Lock database_lock(database_mutex); // We will always lock database_mutex before the resource manager mutex, to avoid deadlocks.

	m_buf.clear();
	m_records.clear();

	{
		Lock lock(mutex);
		if(db_dirty_resources.empty())
			return;
	}

#if !defined(EMSCRIPTEN)
	// Wait outside the resource manager mutex and before consuming the dirty set.
	InterProcessLock access_lock(resources_db_path + ACCESS_LOCK_FILENAME_SUFFIX, InterProcessLock::Mode_Blocking);
#endif

	// Serialise dirty resources to m_buf while holding the resource manager mutex.  No disk access here.
	{ // Start resource manager lock scope

		ZoneScopedN("db_dirty_resources serialisation"); // Tracy profiler
		Lock lock(mutex);

		m_records.reserve(db_dirty_resources.size());
		for(auto it = db_dirty_resources.begin(); it != db_dirty_resources.end(); ++it)
		{
			ResourceRef resource = *it;

			if(!resource->database_key.valid())
				resource->database_key = database.allocUnusedKey();

			RecordToWrite record;
			record.database_key = resource->database_key;
			record.offset = m_buf.buf.size();

			m_buf.writeUInt32(RESOURCE_CHUNK);
			resource->writeToStream(m_buf);

			record.len = m_buf.buf.size() - record.offset;
			m_records.push_back(record);
		}
		db_dirty_resources.clear();
	} // end mutex lock scope

	// Close the output file writer so other processes can read the database.
	// Make sure we do this even if writing a record fails.
	try
	{
		for(size_t i=0; i<m_records.size(); ++i)
			database.updateRecord(m_records[i].database_key, ArrayRef<uint8>(&m_buf.buf[m_records[i].offset], m_records[i].len));
		database.closeOutputFileWriter();
	}
	catch(...)
	{
		try { database.closeOutputFileWriter(); } catch(...) {}
		throw;
	}

	//conPrint("ResourceManager::saveDirtyResourcesToDisk() done.  Saved " + toString(m_records.size()) + " resource(s). (Elapsed: " + timer.elapsedStringMSWIthNSigFigs(3) + ")");
}


#endif // GUI_CLIENT
