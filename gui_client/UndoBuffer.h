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
	UID ob_uid;

	// Serialised object state at start and end of edit:
	glare::AllocatorVector<unsigned char, 16> start;
	glare::AllocatorVector<unsigned char, 16> end;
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

	// Gets the objects as they were at the start of the last edit, and moves back one edit.  Leaves obs_out empty if there is nothing to undo.
	void getUndoWorldObjects(std::vector<WorldObjectRef>& obs_out);
	// Gets the objects as they were at the end of the next edit, and moves forward one edit.  Leaves obs_out empty if there is nothing to redo.
	void getRedoWorldObjects(std::vector<WorldObjectRef>& obs_out);

private:
	void pushCurrentEdit();

	UndoBufferEdit current_edit; // Edit that has been started but not finished.

	std::vector<UndoBufferEdit> chunks;
	int index; // Chunks < index will be restored on Undo, chunks >= index will be restored on redo.
};
