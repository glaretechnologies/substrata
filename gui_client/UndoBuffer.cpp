/*=====================================================================
UndoBuffer.cpp
--------------
Copyright Glare Technologies Limited 2021 -
=====================================================================*/
#include "UndoBuffer.h"


#include <ConPrint.h>
#include <StringUtils.h>
#include <Clock.h>
#include <Lock.h>
#include <BufferOutStream.h>
#include <BufferInStream.h>
#include <ContainerUtils.h>
#include <HashSet.h>


UndoBuffer::UndoBuffer()
:	index(0)
{
}


UndoBuffer::~UndoBuffer()
{
}


static void serialiseObject(const WorldObject& ob, glare::AllocatorVector<unsigned char, 16>& buf_out)
{
	BufferOutStream temp_buf;
	ob.writeToStream(temp_buf);
	buf_out = temp_buf.buf;
}


static WorldObjectRef deserialiseObject(const glare::AllocatorVector<unsigned char, 16>& buf)
{
	BufferInStream stream;
	stream.buf.resize(buf.size());
	for(size_t z=0; z<buf.size(); ++z)
		stream.buf[z] = buf[z];

	WorldObjectRef ob = new WorldObject();
	readWorldObjectFromStream(stream, *ob);
	return ob;
}


void UndoBuffer::startWorldObjectEdit(const WorldObject& ob)
{
	//conPrint("UndoBuffer::startWorldObjectEdit()");

	current_edit.obs.clear();
	current_edit.obs.resize(1);
	current_edit.obs[0].ob_uid = ob.uid;
	serialiseObject(ob, current_edit.obs[0].start);
}


void UndoBuffer::finishWorldObjectEdit(const WorldObject& ob)
{
	//conPrint("UndoBuffer::finishWorldObjectEdit()");

	if((current_edit.obs.size() != 1) || (current_edit.obs[0].ob_uid != ob.uid))
		return; // No edit was started for this object.

	serialiseObject(ob, current_edit.obs[0].end);

	pushCurrentEdit();
}


void UndoBuffer::startWorldObjectsEdit(const HashSet<WorldObjectRef, WorldObjectRefHash>& obs)
{
	current_edit.obs.clear();
	current_edit.obs.resize(obs.size());
	size_t i = 0;
	for(auto it = obs.begin(); it != obs.end(); ++it)
	{
		const WorldObject* ob = it->ptr();
		current_edit.obs[i].ob_uid = ob->uid;
		serialiseObject(*ob, current_edit.obs[i].start);
		i++;
	}
}


void UndoBuffer::finishWorldObjectsEdit(const HashSet<WorldObjectRef, WorldObjectRefHash>& obs)
{
	// Set the end state of each object that the edit was started for, and remove any that aren't in obs.
	size_t num_finished = 0;
	for(size_t i=0; i<current_edit.obs.size(); ++i)
	{
		for(auto it = obs.begin(); it != obs.end(); ++it)
		{
			const WorldObject* ob = it->ptr();
			if(ob->uid == current_edit.obs[i].ob_uid)
			{
				serialiseObject(*ob, current_edit.obs[i].end);
				if(num_finished != i)
					current_edit.obs[num_finished] = current_edit.obs[i];
				num_finished++;
				break;
			}
		}
	}
	current_edit.obs.resize(num_finished);

	if(!current_edit.obs.empty())
		pushCurrentEdit();
}


void UndoBuffer::pushCurrentEdit()
{
	// Trim any chunks >= index.
	// This is effectively trimming of a dead branch of the undo tree.
	chunks.resize(index);

	//conPrint("Pushed edit " + toString(index));
	chunks.push_back(current_edit);
	index++;

	current_edit.obs.clear();
}


void UndoBuffer::replaceFinishWorldObjectEdit(const WorldObject& ob)
{
	//conPrint("UndoBuffer::replaceFinishWorldObjectEdit()");

	const int index_to_replace = index - 1;

	if(index_to_replace < 0 || index_to_replace >= (int)chunks.size())
		return;

	//conPrint("replacing edit " + toString(index_to_replace) + " end");
	std::vector<UndoBufferObjectState>& edit_obs = chunks[index_to_replace].obs;
	for(size_t i=0; i<edit_obs.size(); ++i)
		if(edit_obs[i].ob_uid == ob.uid)
			serialiseObject(ob, edit_obs[i].end);
}


void UndoBuffer::addCreateObjectsEdit(const std::vector<WorldObjectRef>& obs)
{
	current_edit.obs.clear();
	current_edit.obs.resize(obs.size());
	for(size_t i=0; i<obs.size(); ++i)
	{
		current_edit.obs[i].change_type = UndoBufferObjectState::ChangeType_Create;
		current_edit.obs[i].pending_create_token = obs[i]->uid.value();
		serialiseObject(*obs[i], current_edit.obs[i].end);

		pending_create_tokens.insert(obs[i]->uid.value());
	}

	if(!current_edit.obs.empty())
		pushCurrentEdit();
}


void UndoBuffer::handleCreateObjectResponse(uint64 create_token, bool created, const UID& ob_uid)
{
	if(pending_create_tokens.erase(create_token) == 0)
		return; // Not a token from addCreateObjectsEdit(), or its edit has since been trimmed.

	// Search from the most recent edit, as that is where the creation is most likely to be.
	for(int c=(int)chunks.size() - 1; c >= 0; --c)
	{
		std::vector<UndoBufferObjectState>& edit_obs = chunks[c].obs;
		for(size_t i=0; i<edit_obs.size(); ++i)
			if(edit_obs[i].pending_create_token == create_token)
			{
				if(created)
				{
					edit_obs[i].ob_uid = ob_uid;
					edit_obs[i].pending_create_token = 0;
				}
				else
				{
					// The object was never created, so there is nothing to undo for it.  Remove it from the edit, and remove the edit if that leaves it empty.
					edit_obs.erase(edit_obs.begin() + i);
					if(edit_obs.empty())
					{
						chunks.erase(chunks.begin() + c);
						if(index > c)
							index--;
					}
				}
				return;
			}
	}
}


void UndoBuffer::addDeleteObjectsEdit(const HashSet<WorldObjectRef, WorldObjectRefHash>& obs)
{
	current_edit.obs.clear();
	current_edit.obs.resize(obs.size());
	size_t i = 0;
	for(auto it = obs.begin(); it != obs.end(); ++it)
	{
		const WorldObject* ob = it->ptr();
		current_edit.obs[i].change_type = UndoBufferObjectState::ChangeType_Delete;
		current_edit.obs[i].ob_uid = ob->uid;
		serialiseObject(*ob, current_edit.obs[i].start);
		i++;
	}

	if(!current_edit.obs.empty())
		pushCurrentEdit();
}


void UndoBuffer::getActions(const UndoBufferEdit& edit, bool undo, std::vector<UndoRedoObjectAction>& actions_out)
{
	actions_out.clear();

	for(size_t i=0; i<edit.obs.size(); ++i)
	{
		const UndoBufferObjectState& state = edit.obs[i];
		if(state.pending_create_token != 0)
			continue; // We don't know the UID of the created object yet, so can't do anything to it.

		UndoRedoObjectAction action;
		action.ob_uid = state.ob_uid;
		switch(state.change_type)
		{
		case UndoBufferObjectState::ChangeType_Modify:
			action.ob = deserialiseObject(undo ? state.start : state.end);
			break;
		case UndoBufferObjectState::ChangeType_Create:
			if(!undo)
				action.ob = deserialiseObject(state.end); // Undoing a creation deletes the object (leaves action.ob null), redoing it recreates the object.
			break;
		case UndoBufferObjectState::ChangeType_Delete:
			if(undo)
				action.ob = deserialiseObject(state.start); // Undoing a deletion recreates the object, redoing it deletes the object (leaves action.ob null).
			break;
		}

		if(action.ob)
			action.ob->uid = state.ob_uid; // The serialised state of a created object has its create token as its UID.

		actions_out.push_back(action);
	}
}


bool UndoBuffer::hasPendingCreations(const UndoBufferEdit& edit)
{
	for(size_t i=0; i<edit.obs.size(); ++i)
		if(edit.obs[i].pending_create_token != 0)
			return true;
	return false;
}


bool UndoBuffer::getUndoActions(std::vector<UndoRedoObjectAction>& actions_out)
{
	actions_out.clear();

	if(chunks.empty() || index == 0)
		return true; // Nothing to undo.

	if(hasPendingCreations(chunks[index - 1]))
		return false;

	index--;
	getActions(chunks[index], /*undo=*/true, actions_out);
	return true;
}


bool UndoBuffer::getRedoActions(std::vector<UndoRedoObjectAction>& actions_out)
{
	actions_out.clear();

	if(index >= (int)chunks.size())
		return true; // Nothing to redo.

	if(hasPendingCreations(chunks[index]))
		return false;

	getActions(chunks[index], /*undo=*/false, actions_out);
	index++;
	return true;
}
