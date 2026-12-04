/*=====================================================================
UndoBuffer.h
-------------
Copyright Glare Technologies Limited 2021 -
=====================================================================*/
#pragma once


#include "../shared/Avatar.h"
#include "../shared/WorldObject.h"
#include "../shared/Parcel.h"
#include <ThreadSafeRefCounted.h>
#include <Mutex.h>
#include <AllocatorVector.h>
#include <map>
#include <set>
#include <unordered_set>
#include <vector>
template <class Key, class HashFunc> class HashSet;
struct WorldObjectRefHash;


/*=====================================================================
UndoBuffer
----------


  start            end   start            end  start             end
|       edit 0          |       edit 1       |        edit 2         |
-------------------------------------------------------------------
                                             ^
                                          index (=2)

If user selects undo, then edit 1 will be undone, with the state being restored to edit 1 start (= edit 0 end in this case)
If user selects redo, then edit 2 will be reapplied, with the state being set to edit 2 end.
=====================================================================*/
class UndoBufferObjectState
{
public:
	UndoBufferObjectState() : change_type(ChangeType_Modify), pending_create_token(0) {}

	enum ChangeType
	{
		ChangeType_Modify, // The object existed before and after the edit.
		ChangeType_Create, // The object was created by the edit.  Only end is used.
		ChangeType_Delete  // The object was deleted by the edit.  Only start is used.
	};
	ChangeType change_type;

	UID ob_uid; // Invalid while pending_create_token is non-zero.
	uint64 pending_create_token; // For ChangeType_Create: the CreateObject token, until the server's CreateObjectResponse gives us the object's UID.  0 otherwise.

	// Serialised object state at start and end of edit:
	glare::AllocatorVector<unsigned char, 16> start;
	glare::AllocatorVector<unsigned char, 16> end;
};


// What undoing or redoing an edit does to one object.
struct UndoRedoObjectAction
{
	UID ob_uid;
	WorldObjectRef ob; // The state to set the object to, recreating it if it no longer exists.  Null if the object should be deleted.
};


// An edit of one or more objects, undone or redone as a single step.
class UndoBufferEdit
{
public:
	std::vector<UndoBufferObjectState> obs;
};


class UndoBuffer
{
public:
	UndoBuffer();
	~UndoBuffer();

	void startWorldObjectEdit(const WorldObject& ob);
	void finishWorldObjectEdit(const WorldObject& ob);

	// For editing several objects at once, e.g. moving a multi-object selection, as a single undo step.
	// Objects passed to finishWorldObjectsEdit() that weren't passed to startWorldObjectsEdit() are ignored, and vice versa.
	void startWorldObjectsEdit(const HashSet<WorldObjectRef, WorldObjectRefHash>& obs);
	void finishWorldObjectsEdit(const HashSet<WorldObjectRef, WorldObjectRefHash>& obs);

	void replaceFinishWorldObjectEdit(const WorldObject& ob); // Replaces ob's end state in the last edit.  Does nothing if ob isn't in the last edit.

	// Records the creation of objects as a single edit.  The UID of each object must be its CreateObject token.  Pass each CreateObjectResponse to handleCreateObjectResponse().
	void addCreateObjectsEdit(const std::vector<WorldObjectRef>& obs);
	// Sets the UID of the created object, or if the server refused to create it, removes it from its edit.  Does nothing for tokens that aren't from addCreateObjectsEdit().
	void handleCreateObjectResponse(uint64 create_token, bool created, const UID& ob_uid);

	// Records the deletion of objects as a single edit.
	void addDeleteObjectsEdit(const HashSet<WorldObjectRef, WorldObjectRefHash>& obs);

	// Gets what to do to each object to undo the last edit, and moves back one edit.  Leaves actions_out empty if there is nothing to undo.
	// Returns false, without moving, if the edit created objects that the server hasn't given UIDs to yet.
	bool getUndoActions(std::vector<UndoRedoObjectAction>& actions_out);
	// Gets what to do to each object to redo the next edit, and moves forward one edit.  Leaves actions_out empty if there is nothing to redo.
	// Returns false, without moving, if the edit created objects that the server hasn't given UIDs to yet.
	bool getRedoActions(std::vector<UndoRedoObjectAction>& actions_out);

private:
	void pushCurrentEdit();
	static bool hasPendingCreations(const UndoBufferEdit& edit);
	static void getActions(const UndoBufferEdit& edit, bool undo, std::vector<UndoRedoObjectAction>& actions_out);

	UndoBufferEdit current_edit; // Edit that has been started but not finished.

	std::vector<UndoBufferEdit> chunks;
	int index; // Chunks < index will be restored on Undo, chunks >= index will be restored on redo.

	std::set<uint64> pending_create_tokens; // Tokens of created objects in chunks that the server hasn't responded to yet.  Lets handleCreateObjectResponse() ignore other responses cheaply.
};
